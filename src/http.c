#include "http.h"
#include "tcp.h"
#include "timer.h"
#include <string.h>

#pragma GCC optimize ("Os")

static char tx[NET_SEND_MAX];
static uint8_t header[HTTP_HEADER_MAX];
static uint8_t chunk[256];

static bool field_safe(const char *s, bool path) {
    if (!s || !*s || (path && *s!='/')) return false;
    for (;*s;++s) {
        uint8_t c=(uint8_t)*s;
        if (c<32u || c>=127u || (path && c==' ')) return false;
    }
    return true;
}
static bool put(char **p, const char *s) {
    while (*s) { if (*p==tx+sizeof(tx)) return false; *(*p)++=*s++; }
    return true;
}
static bool put_num(char **p, uint32_t n) {
    char tmp[11]; uint32_t i=sizeof(tmp)-1u; tmp[i]=0;
    do { uint32_t q=n/10u; tmp[--i]=(char)('0'+n-10u*q); n=q; } while (n);
    return put(p,tmp+i);
}
static bool ci_equal(const uint8_t *p, uint32_t n, const char *s) {
    uint32_t i=0;
    for (;i<n && s[i];++i) {
        uint8_t c=p[i];
        if (c>='A' && c<='Z') c+=32u;
        if (c!=(uint8_t)s[i]) return false;
    }
    return i==n && !s[i];
}
static int parse_header(uint32_t n, http_response_t *r, bool *have_length, uint32_t *length) {
    if (n<14u || (memcmp(header,"HTTP/1.0 ",9u) && memcmp(header,"HTTP/1.1 ",9u))) return NET_ERR_PROTOCOL;
    for (uint32_t i=9u;i<12u;++i) if (header[i]<'0' || header[i]>'9') return NET_ERR_PROTOCOL;
    r->status_code=(uint16_t)((header[9]-'0')*100u+(header[10]-'0')*10u+header[11]-'0');
    if ((header[12]!=' ' && header[12]!='\r') || r->status_code<200u || r->status_code>599u) return NET_ERR_UNSUPPORTED;
    uint32_t i=0;
    while (i+1u<n && !(header[i]=='\r' && header[i+1]=='\n')) ++i;
    i+=2u;
    while (i+1u<n && !(header[i]=='\r' && header[i+1]=='\n')) {
        uint32_t start=i, colon=i;
        while (i+1u<n && !(header[i]=='\r' && header[i+1]=='\n')) ++i;
        while (colon<i && header[colon]!=':') ++colon;
        if (colon==i) return NET_ERR_PROTOCOL;
        uint32_t a=colon+1u,b=i;
        while (a<b && (header[a]==' ' || header[a]=='\t')) ++a;
        while (b>a && (header[b-1u]==' ' || header[b-1u]=='\t')) --b;
        if (ci_equal(header+start,colon-start,"content-length")) {
            uint32_t v=0;
            if (a==b) return NET_ERR_PROTOCOL;
            for (uint32_t k=a;k<b;++k) {
                if (header[k]<'0' || header[k]>'9' || v>(UINT32_MAX-(uint32_t)(header[k]-'0'))/10u) return NET_ERR_PROTOCOL;
                v=v*10u+(uint32_t)(header[k]-'0');
            }
            if (*have_length && v!=*length) return NET_ERR_PROTOCOL;
            *length=v; *have_length=true;
        } else if (ci_equal(header+start,colon-start,"transfer-encoding")) return NET_ERR_UNSUPPORTED;
        else if (ci_equal(header+start,colon-start,"content-encoding") && !ci_equal(header+a,b-a,"identity")) return NET_ERR_UNSUPPORTED;
        i+=2u;
    }
    if (r->status_code==204u || r->status_code==304u) { *have_length=true; *length=0; }
    return NET_OK;
}

#ifdef NET_HOST_TEST
extern uint32_t net_test_now(void);
#define now_ticks net_test_now
#else
#define now_ticks mtime_read
#endif

static int request(bool post, const char *host, uint16_t port, const char *path, const char *type, const void *payload, uint32_t size, void *body, uint32_t cap, http_response_t *r) {
    if (!r || (!body && cap) || !net_valid_host(host) || !port || !field_safe(path,true) ||
        (post && (!field_safe(type,false) || (!payload && size)))) return NET_ERR_ARGUMENT;
    if (net_busy()) return NET_ERR_STATE;
    *r=(http_response_t){0};
    char *p=tx;
    if (!put(&p,post?"POST ":"GET ") || !put(&p,path) || !put(&p," HTTP/1.0\r\nHost: ") || !put(&p,host)) return NET_ERR_OVERFLOW;
    if (port!=80u && (!put(&p,":") || !put_num(&p,port))) return NET_ERR_OVERFLOW;
    if (!put(&p,"\r\nConnection: close\r\nAccept-Encoding: identity\r\n")) return NET_ERR_OVERFLOW;
    if (post && (!put(&p,"Content-Type: ") || !put(&p,type) || !put(&p,"\r\nContent-Length: ") || !put_num(&p,size) || !put(&p,"\r\n"))) return NET_ERR_OVERFLOW;
    if (!put(&p,"\r\n") || size>(uint32_t)(tx+sizeof(tx)-p)) return NET_ERR_OVERFLOW;
    if (size) memcpy(p,payload,size);
    uint32_t tx_len=(uint32_t)(p-tx)+size;
    int rc=tcp_open(host,port);
    if (rc<0) { (void)tcp_close(); return rc; }
    rc=tcp_send(tx,tx_len);
    if (rc<0) goto done;
    uint32_t hn=0, length=0, deadline=now_ticks()+20000u*TICKS_PER_MS;
    bool have_length=false, header_done=false;
    rc=NET_OK;
    for (;;) {
        if (header_done && have_length && r->body_length==length) break;
        int32_t ticks=(int32_t)(deadline-now_ticks());
        if (ticks<=0) { rc=NET_ERR_TIMEOUT; break; }
        int n=tcp_recv(chunk,sizeof(chunk),((uint32_t)ticks+TICKS_PER_MS-1u)/TICKS_PER_MS);
        if (n<0) { rc=n; break; }
        if (!n) {
            if (!header_done || (have_length && r->body_length!=length)) rc=NET_ERR_PROTOCOL;
            break;
        }
        uint32_t i=0;
        while (!header_done && i<(uint32_t)n) {
            if (hn==sizeof(header)) { rc=NET_ERR_OVERFLOW; goto done; }
            header[hn++]=chunk[i++];
            if (hn>=4u && !memcmp(header+hn-4u,"\r\n\r\n",4u)) {
                rc=parse_header(hn,r,&have_length,&length);
                if (rc<0) goto done;
                if (have_length && length>cap) { rc=NET_ERR_OVERFLOW; goto done; }
                header_done=true;
            }
        }
        if (header_done && i<(uint32_t)n) {
            uint32_t count=(uint32_t)n-i;
            if (have_length && count>length-r->body_length) { rc=NET_ERR_PROTOCOL; goto done; }
            if (count>cap-r->body_length) { rc=NET_ERR_OVERFLOW; goto done; }
            memcpy((uint8_t *)body+r->body_length,chunk+i,count); r->body_length+=count;
        }
    }
done:
    { int close_rc=tcp_close(); return rc<0 ? rc : close_rc; }
}

int http_get(const char *host, uint16_t port, const char *path, void *body, uint32_t capacity, http_response_t *response) {
    return request(false,host,port,path,0,0,0,body,capacity,response);
}
int http_post(const char *host, uint16_t port, const char *path, const char *content_type, const void *request_body, uint32_t request_length, void *body, uint32_t capacity, http_response_t *response) {
    return request(true,host,port,path,content_type,request_body,request_length,body,capacity,response);
}
