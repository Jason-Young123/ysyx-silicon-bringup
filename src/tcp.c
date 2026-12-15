#include "tcp.h"
#include "net_internal.h"
#include "wifi.h"
#include "timer.h"
#include <string.h>

#pragma GCC optimize ("Os")

// One connection at a time. Text responses and length-delimited binary +IPD
// payloads share the wire, so never search the payload for terminal strings.
enum { EV_OK=1, EV_ERROR=2, EV_PROMPT=4, EV_SENT=8, EV_CLOSED=16, EV_CONNECT=32, EV_ALREADY=64, EV_SEND_FAIL=128 };
static struct {
    uint8_t data[NET_RX_CAP], line[128];
    uint32_t read, used, remaining, line_n, events;
    bool active, closed, poisoned, awaiting_payload, discard, late_terminal, desync;
} sock;

static void reset_parser(void) {
    sock.read=0; sock.used=0; sock.remaining=0; sock.line_n=0; sock.events=0;
    sock.active=false; sock.closed=false; sock.poisoned=false; sock.awaiting_payload=false; sock.discard=false; sock.late_terminal=false; sock.desync=false;
}
static void terminal_line(void) {
    const uint8_t *p=sock.line; uint32_t n=sock.line_n;
    if (n && p[n-1]=='\r') --n;
    if (net_equal(p,n,"OK")) sock.events|=EV_OK;
    else if (net_equal(p,n,"ALREADY CONNECTED")) sock.events|=EV_ERROR|EV_ALREADY;
    else if (net_equal(p,n,"SEND FAIL")) sock.events|=EV_ERROR|EV_SEND_FAIL;
    else if (net_equal(p,n,"ERROR") || net_equal(p,n,"FAIL") || net_equal(p,n,"link is not valid") || (n>=4u && !memcmp(p,"busy",4u))) sock.events|=EV_ERROR;
    else if (net_equal(p,n,"SEND OK")) sock.events|=EV_SENT;
    else if (net_equal(p,n,"CONNECT")) sock.events|=EV_CONNECT;
    else if (net_equal(p,n,"CLOSED") || net_equal(p,n,"WIFI DISCONNECT")) { sock.events|=EV_CLOSED; sock.closed=true; }
    sock.line_n=0;
}

static int feed(const uint8_t *p, uint32_t count) {
    while (count) {
        if (sock.remaining) {
            uint32_t take=sock.remaining<count?sock.remaining:count;
            if (!sock.discard) {
                if (take>NET_RX_CAP-sock.used) return NET_ERR_OVERFLOW;
                // Copy with at most one ring wrap; no per-byte modulo.
                uint32_t w=(sock.read+sock.used)&(NET_RX_CAP-1u);
                uint32_t first=NET_RX_CAP-w; if (first>take) first=take;
                memcpy(sock.data+w,p,first); memcpy(sock.data,p+first,take-first);
                sock.used+=take;
            }
            sock.remaining-=take; p+=take; count-=take; continue;
        }
        uint8_t c=*p++; --count;
        if (c=='\n') { terminal_line(); continue; }
        if (c=='>' && !sock.line_n) { sock.events|=EV_PROMPT; continue; }
        if (c==' ' && !sock.line_n) continue;
        if (c==':' && sock.line_n>=5u && !memcmp(sock.line,"+IPD,",5u)) {
            uint32_t num;
            if (!net_uint_decimal(sock.line+5,sock.line_n-5u,&num)) return NET_ERR_PROTOCOL;
            sock.remaining=num; sock.line_n=0; continue;
        }
        if (sock.line_n==sizeof(sock.line)) return NET_ERR_PROTOCOL;
        sock.line[sock.line_n++]=c;
    }
    return NET_OK;
}

#ifdef NET_HOST_TEST
extern uint32_t net_test_now(void);
#define now_ticks net_test_now
#else
#define now_ticks mtime_read
#endif
static uint32_t ms_left(uint32_t deadline) {
    int32_t dt=(int32_t)(deadline-now_ticks());
    return dt>0 ? ((uint32_t)dt+TICKS_PER_MS-1u)/TICKS_PER_MS : 0u;
}
static int exchange(const char *cmd, const uint8_t *data, uint32_t length, uint32_t ms) {
    const uint8_t *p; uint32_t n;
    wifi_status_t s=wifi_wire_exchange(cmd,data,length,ms,&p,&n);
    if (s!=WIFI_OK) {
        if(s!=WIFI_TIMEOUT) sock.desync=true;
        return net_wifi_error(s);
    }
    int rc=feed(p,n);if(rc<0) sock.desync=true;return rc;
}
static int wait_event(const char *cmd, const uint8_t *data, uint32_t length, uint32_t ms, uint32_t expected) {
    uint32_t deadline=now_ticks()+ms*TICKS_PER_MS;
    sock.events=0;
    int rc=exchange(cmd,data,length,ms);
    for (;;) {
        if (rc<0) return rc;
        if (sock.events&EV_ERROR) return NET_ERR_AT;
        if ((sock.events&expected)==expected) return NET_OK;
        if (sock.closed && expected!=EV_OK) return NET_ERR_STATE;
        uint32_t left=ms_left(deadline);
        if (!left) return NET_ERR_TIMEOUT;
        rc=exchange(0,0,0,left);
    }
}
static int poison(int rc) { if (rc<0) sock.poisoned=true; return rc; }

// ESP-AT 2.2 TLS configuration: no plaintext fallback, no persistent writes.
static int tls_at(const char *cmd) { return net_wifi_error(wifi_at(cmd,2000u,0,0)); }

static bool response_line(const uint8_t *p,uint32_t n,const char *a,const char *b) {
    for (uint32_t i=0;i<n;) {
        uint32_t start=i;
        while (i<n && p[i]!='\n') ++i;
        if (i==n) break;
        uint32_t end=i++;
        if (end>start && p[end-1u]=='\r') --end;
        if (net_equal(p+start,end-start,a) || (b && net_equal(p+start,end-start,b))) return true;
    }
    return false;
}
static int tls_config(const char *host,uint8_t ca_id) {
    int rc=tls_at("AT+SYSSTORE=0"); if (rc<0) return rc;
    rc=tls_at("AT+CIPRECVMODE=0"); if (rc<0) return rc;
    rc=tls_at("AT+CIPDINFO=0"); if (rc<0) return rc;
    char cmd[NET_HOST_MAX+32u], expect[NET_HOST_MAX+32u];
    net_append_uint(net_append(cmd,"AT+CIPSSLCCONF=2,0,"),ca_id);
    rc=tls_at(cmd); if (rc<0) return rc;
    const uint8_t *rx; uint32_t n;
    rc=net_wifi_error(wifi_at("AT+CIPSSLCCONF?",2000u,&rx,&n));
    if (rc<0) return rc;
    net_append_uint(net_append(expect,"+CIPSSLCCONF:0,2,0,"),ca_id);
    if (!response_line(rx,n,expect,0)) return NET_ERR_PROTOCOL;
    static const char *const set[]={"AT+CIPSSLCSNI=\"","AT+CIPSSLCCN=\""};
    static const char *const query[]={"AT+CIPSSLCSNI?","AT+CIPSSLCCN?"};
    static const char *const prefix[] = {"+CIPSSLCSNI:0,","+CIPSSLCCN:0,"};
    for (uint32_t i=0;i<2u;++i) {
        net_append(net_append(net_append(cmd,set[i]),host),"\"");
        rc=tls_at(cmd); if (rc<0) return rc;
        rc=net_wifi_error(wifi_at(query[i],2000u,&rx,&n)); if (rc<0) return rc;
        net_append(net_append(expect,prefix[i]),host);
        // Some ESP-AT versions quote the returned host, others do not.
        net_append(net_append(net_append(net_append(cmd,prefix[i]),"\""),host),"\"");
        if (!response_line(rx,n,expect,cmd)) return NET_ERR_PROTOCOL;
    }
    return NET_OK;
}

static int open_stream(const char *host,uint16_t port,bool tls,uint8_t ca_id) {
    if (!net_valid_host(host) || !port) return NET_ERR_ARGUMENT;
    if (sock.active || sock.poisoned || !net_claim(NET_OWNER_TCP)) return NET_ERR_STATE;
    reset_parser();
    int rc=NET_OK;
    if (tls) rc=net_recover_close();
    if (rc>=0) rc=net_prepare_socket();
    if (rc>=0 && tls) rc=tls_config(host,ca_id);
    if (rc<0) { net_release(NET_OWNER_TCP); return rc; }
    char cmd[NET_HOST_MAX+40u];
    char *p=net_append(cmd,"AT+CIPSTART=\""); p=net_append(p,tls?"SSL":"TCP"); p=net_append(p,"\",\""); p=net_append(p,host); p=net_append(p,"\","); net_append_uint(p,port);
    sock.active=true;
    rc=wait_event(cmd,0,0,tls?30000u:15000u,EV_OK|EV_CONNECT);
    if (rc<0 || !(sock.events&EV_CONNECT) || sock.closed) {
        if (rc>=0) rc=NET_ERR_STATE;
        (void)poison(rc); (void)tcp_close(); return rc;
    }
    return NET_OK;
}

int tcp_open(const char *host,uint16_t port) { return open_stream(host,port,false,0); }
int tcp_open_tls(const char *host,uint16_t port,uint8_t ca_id) {
    if (ca_id>1u || !net_valid_host(host) || strlen(host)>64u) return NET_ERR_ARGUMENT;
    return open_stream(host,port,true,ca_id);
}

int tcp_send(const void *data, uint32_t length) {
    if (!data || !length || length>NET_SEND_MAX) return NET_ERR_ARGUMENT;
    if (!sock.active || sock.closed || sock.poisoned) return NET_ERR_STATE;
    char cmd[24]; net_append_uint(net_append(cmd,"AT+CIPSEND="),length);
    int rc=wait_event(cmd,0,0,5000u,EV_PROMPT);
    if (rc<0) {
        sock.awaiting_payload=!sock.closed&&(rc!=NET_ERR_AT||(sock.events&EV_PROMPT));
        // A missed prompt is NOT safe to recover by sending more AT commands.
        sock.late_terminal=false;return poison(rc);
    }
    sock.awaiting_payload=true;
    rc=wait_event(0,data,length,5000u,EV_SENT);
    if (rc==NET_OK || (sock.events&(EV_SENT|EV_SEND_FAIL)) || sock.closed) sock.awaiting_payload=false;
    // The intended data was sent; a late terminal may still resolve a timeout.
    // Framing/protocol failures do not establish a trustworthy parser boundary.
    sock.late_terminal=sock.awaiting_payload&&rc==NET_ERR_TIMEOUT&&!sock.desync;
    return rc<0 ? poison(rc) : (int)length;
}

int tcp_recv(void *buffer, uint32_t capacity, uint32_t timeout_ms) {
    if (!buffer || !capacity || !timeout_ms || timeout_ms>MAX_WAIT_MS) return NET_ERR_ARGUMENT;
    if (!sock.active || sock.poisoned) return NET_ERR_STATE;
    uint32_t deadline=now_ticks()+timeout_ms*TICKS_PER_MS;
    while (!sock.used) {
        if (sock.closed) return sock.remaining ? poison(NET_ERR_PROTOCOL) : 0;
        uint32_t left=ms_left(deadline);
        if (!left) return NET_ERR_TIMEOUT;
        sock.events=0;
        int rc=exchange(0,0,0,left);
        if (rc<0) return rc==NET_ERR_TIMEOUT ? rc : poison(rc);
        if (sock.events&EV_ERROR) return poison(NET_ERR_AT);
    }
    uint32_t n=capacity<sock.used?capacity:sock.used, first=NET_RX_CAP-sock.read;
    if (first>n) first=n;
    memcpy(buffer,sock.data+sock.read,first);
    memcpy((uint8_t *)buffer+first,sock.data,n-first);
    sock.read=(sock.read+n)&(NET_RX_CAP-1u); sock.used-=n;
    return (int)n;
}

int tcp_close(void) {
    if (!sock.active && !sock.poisoned) return NET_OK;
    sock.discard=true;sock.used=sock.read=0;
    if (sock.awaiting_payload) {
        if(!sock.late_terminal) return NET_ERR_STATE;
        // Receive only. Do not write an AT command while ESP might be receiving raw bytes.
        sock.events=0;
        int late=exchange(0,0,0,1500u);
        if(late==NET_OK&&(sock.events&(EV_SENT|EV_SEND_FAIL)||sock.closed)) sock.awaiting_payload=false;
        else {
            if(late!=NET_ERR_TIMEOUT&&late!=NET_OK) sock.late_terminal=false;
            return NET_ERR_STATE;
        }
    }
    int rc=NET_OK;
    if(sock.desync) rc=net_recover_close();
    else if (!sock.closed) {
        // Keep the existing +IPD length/parser across CLOSE. Discard any unwanted
        // response bytes without accidentally reading payload as terminal lines.
        rc=wait_event("AT+CIPCLOSE",0,0,2000u,EV_OK);
        if(rc<0) rc=net_recover_close();
    }
    if (rc==NET_OK) { reset_parser(); net_release(NET_OWNER_TCP); }
    else sock.poisoned=true;
    return rc;
}
