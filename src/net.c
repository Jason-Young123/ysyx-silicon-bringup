#include "net.h"
#include "wifi.h"
#include "timer.h"
#include <string.h>

#pragma GCC optimize ("Os")

bool net_valid_host(const char *host) {
    if (!host || !*host) return false;
    uint32_t n=0;
    for (; host[n]; ++n) {
        char c=host[n];
        if (n>=NET_HOST_MAX || !((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='.' || c=='-')) return false;
    }
    return true;
}

static int wifi_error(wifi_status_t s) {
    switch (s) {
        case WIFI_OK: return NET_OK;
        case WIFI_AT_ERROR: return NET_ERR_AT;
        case WIFI_TIMEOUT: return NET_ERR_TIMEOUT;
        case WIFI_FRAMING: return NET_ERR_UART;
        case WIFI_OVERFLOW: return NET_ERR_OVERFLOW;
        default: return NET_ERR_PROTOCOL;
    }
}

static bool equal(const uint8_t *p, uint32_t n, const char *s) {
    uint32_t i=0;
    while (i<n && s[i] && p[i]==(uint8_t)s[i]) ++i;
    return i==n && !s[i];
}

static bool uint_decimal(const uint8_t *p, uint32_t n, uint32_t *value) {
    uint32_t v=0;
    if (!n || n>9u) return false;
    while (n--) {
        if (*p<'0' || *p>'9') return false;
        v=v*10u+(uint32_t)(*p++-'0');
    }
    *value=v; return true;
}

// Legacy firmware: +<time> (ms). Also accept +PING:<time> on newer AT.
int net_parse_ping(const uint8_t *data, uint32_t length, uint32_t *rtt_ms) {
    if (!data || !rtt_ms) return NET_ERR_ARGUMENT;
    bool ok=false, found=false, timeout=false, failed=false;
    uint32_t value=0;
    for (uint32_t i=0;i<length;) {
        uint32_t start=i;
        while (i<length && data[i]!='\n') ++i;
        if (i==length) break;
        uint32_t end=i++;
        if (end>start && data[end-1]=='\r') --end;
        const uint8_t *p=data+start; uint32_t n=end-start;
        if (equal(p,n,"OK")) ok=true;
        else if (equal(p,n,"ERROR") || equal(p,n,"FAIL")) failed=true;
        else if (n && *p=='+') {
            ++p; --n;
            if (n>=5u && !memcmp(p,"PING:",5u)) { p+=5; n-=5; }
            if (equal(p,n,"timeout") || equal(p,n,"TIMEOUT")) timeout=true;
            else if (uint_decimal(p,n,&value)) found=true;
        }
    }
    if (timeout) return NET_ERR_TIMEOUT;
    if (failed) return NET_ERR_AT;
    if (!ok || !found) return NET_ERR_PROTOCOL;
    *rtt_ms=value; return NET_OK;
}

static char *append(char *p, const char *s) { while (*s) *p++=*s++; *p=0; return p; }
static char *append_uint(char *p, uint32_t n) {
    char tmp[10]; uint32_t i=0;
    do { uint32_t q=n/10u; tmp[i++]=(char)('0'+n-q*10u); n=q; } while (n);
    while (i) *p++=tmp[--i];
    *p=0; return p;
}

// One connection at a time. Text responses and length-delimited binary +IPD
// payloads share the wire, so never search the payload for terminal strings.
enum { EV_OK=1, EV_ERROR=2, EV_PROMPT=4, EV_SENT=8, EV_CLOSED=16, EV_CONNECT=32 };
static struct {
    uint8_t data[NET_RX_CAP], line[128];
    uint32_t read, used, remaining, line_n, events;
    bool active, closed, poisoned;
} sock;

int net_ping(const char *host, uint32_t *rtt_ms) {
    if (!rtt_ms || !net_valid_host(host)) return NET_ERR_ARGUMENT;
    if (sock.active || sock.poisoned) return NET_ERR_STATE;
    char cmd[NET_HOST_MAX+12u];
    char *p=append(cmd,"AT+PING=\""); p=append(p,host); append(p,"\"");
    const uint8_t *rx; uint32_t n;
    wifi_status_t s=wifi_at(cmd,8000u,&rx,&n);
    if (s==WIFI_OK || s==WIFI_AT_ERROR) {
        int result=net_parse_ping(rx,n,rtt_ms);
        return result==NET_OK && s!=WIFI_OK ? NET_ERR_AT : result;
    }
    return wifi_error(s);
}

static void reset_parser(void) {
    sock.read=0; sock.used=0; sock.remaining=0; sock.line_n=0; sock.events=0;
    sock.active=false; sock.closed=false; sock.poisoned=false;
}
static void terminal_line(void) {
    const uint8_t *p=sock.line; uint32_t n=sock.line_n;
    if (n && p[n-1]=='\r') --n;
    if (equal(p,n,"OK")) sock.events|=EV_OK;
    else if (equal(p,n,"ERROR") || equal(p,n,"FAIL") || equal(p,n,"SEND FAIL") || equal(p,n,"ALREADY CONNECTED") || equal(p,n,"link is not valid") || (n>=4u && !memcmp(p,"busy",4u))) sock.events|=EV_ERROR;
    else if (equal(p,n,"SEND OK")) sock.events|=EV_SENT;
    else if (equal(p,n,"CONNECT")) sock.events|=EV_CONNECT;
    else if (equal(p,n,"CLOSED") || equal(p,n,"WIFI DISCONNECT")) { sock.events|=EV_CLOSED; sock.closed=true; }
    sock.line_n=0;
}

static int feed(const uint8_t *p, uint32_t count) {
    while (count) {
        if (sock.remaining) {
            uint32_t take=sock.remaining<count?sock.remaining:count;
            if (take>NET_RX_CAP-sock.used) return NET_ERR_OVERFLOW;
            // Copy with at most one ring wrap; no per-byte modulo.
            uint32_t w=(sock.read+sock.used)&(NET_RX_CAP-1u);
            uint32_t first=NET_RX_CAP-w; if (first>take) first=take;
            memcpy(sock.data+w,p,first); memcpy(sock.data,p+first,take-first);
            sock.used+=take; sock.remaining-=take; p+=take; count-=take; continue;
        }
        uint8_t c=*p++; --count;
        if (c=='\n') { terminal_line(); continue; }
        if (c=='>' && !sock.line_n) { sock.events|=EV_PROMPT; continue; }
        if (c==' ' && !sock.line_n) continue;
        if (c==':' && sock.line_n>=5u && !memcmp(sock.line,"+IPD,",5u)) {
            uint32_t num;
            if (!uint_decimal(sock.line+5,sock.line_n-5u,&num)) return NET_ERR_PROTOCOL;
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
    if (s!=WIFI_OK) return wifi_error(s);
    return feed(p,n);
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

int net_connect(const char *host, uint16_t port, net_protocol_t protocol) {
    if (!net_valid_host(host) || !port) return NET_ERR_ARGUMENT;
    if (protocol==NET_SSL) return NET_ERR_UNSUPPORTED; // no authenticated TLS on this firmware
    if (protocol!=NET_TCP && protocol!=NET_UDP) return NET_ERR_ARGUMENT;
    if (sock.active || sock.poisoned) return NET_ERR_STATE;
    reset_parser();
    // Single link, normal send. Legacy firmware defaults to +IPD,<len>: format.
    int rc=wifi_error(wifi_at("AT+CIPMUX=0",1500u,0,0)); if (rc<0) return rc;
    rc=wifi_error(wifi_at("AT+CIPMODE=0",1500u,0,0)); if (rc<0) return rc;
    // On releases without CIPDINFO the legacy length-only format is the default.
    wifi_status_t mode=wifi_at("AT+CIPDINFO=0",1500u,0,0);
    if (mode!=WIFI_OK && mode!=WIFI_AT_ERROR) return wifi_error(mode);
    char cmd[NET_HOST_MAX+40u];
    char *p=append(cmd,"AT+CIPSTART=\""); p=append(p,protocol==NET_TCP?"TCP":"UDP"); p=append(p,"\",\""); p=append(p,host); p=append(p,"\","); append_uint(p,port);
    sock.active=true;
    rc=wait_event(cmd,0,0,15000u,EV_OK|EV_CONNECT);
    if (rc<0) return poison(rc);
    if (!(sock.events&EV_CONNECT) || sock.closed) return poison(NET_ERR_STATE);
    return NET_OK;
}

int net_send(const void *data, uint32_t length) {
    if (!data || !length || length>NET_SEND_MAX) return NET_ERR_ARGUMENT;
    if (!sock.active || sock.closed || sock.poisoned) return NET_ERR_STATE;
    char cmd[24]; append_uint(append(cmd,"AT+CIPSEND="),length);
    int rc=wait_event(cmd,0,0,5000u,EV_PROMPT);
    if (rc<0) return poison(rc);
    rc=wait_event(0,data,length,5000u,EV_SENT);
    return rc<0 ? poison(rc) : (int)length;
}

int net_recv(void *buffer, uint32_t capacity, uint32_t timeout_ms) {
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

int net_close(void) {
    if (!sock.active && !sock.poisoned) return NET_OK;
    // A failed CIPSEND may have left the ESP awaiting raw data; do not claim
    // synchronization on failure. Caller may need to reset the module.
    int rc=NET_OK;
    if (!sock.closed || sock.poisoned) {
        sock.used=0; sock.read=0; sock.line_n=0; sock.remaining=0;
        rc=wait_event("AT+CIPCLOSE",0,0,2000u,EV_OK);
    }
    if (rc==NET_OK) reset_parser();
    else sock.poisoned=true;
    return rc;
}
