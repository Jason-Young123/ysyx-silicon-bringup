#include "net_internal.h"
#include "wifi.h"
#include "tcp.h"
#include "udp.h"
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

int net_wifi_error(wifi_status_t s) {
    switch (s) {
        case WIFI_OK: return NET_OK;
        case WIFI_AT_ERROR: return NET_ERR_AT;
        case WIFI_TIMEOUT: return NET_ERR_TIMEOUT;
        case WIFI_FRAMING: return NET_ERR_UART;
        case WIFI_OVERFLOW: return NET_ERR_OVERFLOW;
        default: return NET_ERR_PROTOCOL;
    }
}

bool net_equal(const uint8_t *p, uint32_t n, const char *s) {
    uint32_t i=0;
    while (i<n && s[i] && p[i]==(uint8_t)s[i]) ++i;
    return i==n && !s[i];
}

bool net_uint_decimal(const uint8_t *p, uint32_t n, uint32_t *value) {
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
        if (net_equal(p,n,"OK")) ok=true;
        else if (net_equal(p,n,"ERROR") || net_equal(p,n,"FAIL")) failed=true;
        else if (n && *p=='+') {
            ++p; --n;
            if (n>=5u && !memcmp(p,"PING:",5u)) { p+=5; n-=5; }
            if (net_equal(p,n,"timeout") || net_equal(p,n,"TIMEOUT")) timeout=true;
            else if (net_uint_decimal(p,n,&value)) found=true;
        }
    }
    if (timeout) return NET_ERR_TIMEOUT;
    if (failed) return NET_ERR_AT;
    if (!ok || !found) return NET_ERR_PROTOCOL;
    *rtt_ms=value; return NET_OK;
}

char *net_append(char *p, const char *s) { while (*s) *p++=*s++; *p=0; return p; }
char *net_append_uint(char *p, uint32_t n) {
    char tmp[10]; uint32_t i=0;
    do { uint32_t q=n/10u; tmp[i++]=(char)('0'+n-q*10u); n=q; } while (n);
    while (i) *p++=tmp[--i];
    *p=0; return p;
}

int net_ping(const char *host, uint32_t *rtt_ms) {
    if (!rtt_ms || !net_valid_host(host)) return NET_ERR_ARGUMENT;
    if (net_busy()) return NET_ERR_STATE;
    char cmd[NET_HOST_MAX+12u];
    char *p=net_append(cmd,"AT+PING=\""); p=net_append(p,host); net_append(p,"\"");
    const uint8_t *rx; uint32_t n;
    wifi_status_t s=wifi_at(cmd,8000u,&rx,&n);
    if (s==WIFI_OK || s==WIFI_AT_ERROR) {
        int result=net_parse_ping(rx,n,rtt_ms);
        return result==NET_OK && s!=WIFI_OK ? NET_ERR_AT : result;
    }
    return net_wifi_error(s);
}


// The ESP accepts one normal-mode connection at a time.
static net_owner_t owner;
bool net_busy(void) { return owner!=NET_OWNER_NONE; }
bool net_claim(net_owner_t who) {
    if (net_busy() || who==NET_OWNER_NONE) return false;
    owner=who; return true;
}
void net_release(net_owner_t who) { if (owner==who) owner=NET_OWNER_NONE; }
int net_prepare_socket(void) {
    int rc=net_wifi_error(wifi_at("AT+CIPMUX=0",1500u,0,0)); if (rc<0) return rc;
    rc=net_wifi_error(wifi_at("AT+CIPMODE=0",1500u,0,0)); if (rc<0) return rc;
    wifi_status_t mode=wifi_at("AT+CIPDINFO=0",1500u,0,0);
    return mode==WIFI_AT_ERROR?NET_OK:net_wifi_error(mode);
}

// Strict line validation. Do not mistake binary +IPD data or an isolated OK
// for evidence that CIPSTATUS has confirmed the socket is gone.
static bool no_live_socket(const uint8_t *p,uint32_t n) {
    bool status=false,ok=false;
    for(uint32_t i=0;i<n;) {
        uint32_t start=i;
        while(i<n&&p[i]!='\n') ++i;
        if(i==n) return false;
        uint32_t end=i++;
        if(end>start&&p[end-1u]=='\r') --end;
        uint32_t len=end-start;const uint8_t *line=p+start;
        if(!len) continue;
        if(net_equal(line,len,"AT+CIPSTATUS")) continue;
        if(net_equal(line,len,"OK")) {if(!status) return false;ok=true;continue;}
        if(net_equal(line,len,"WIFI DISCONNECT")||net_equal(line,len,"WIFI CONNECTED")||net_equal(line,len,"WIFI GOT IP")||net_equal(line,len,"CLOSED")) continue;
        if(len==8u&&!memcmp(line,"STATUS:",7u)&&!status&&!ok&&(line[7]=='2'||line[7]=='4'||line[7]=='5')) {status=true;continue;}
        // A present +CIPSTATUS record, STATUS:3, malformed or unrecognized data
        // cannot prove closure.
        return false;
    }
    return status&&ok;
}
static bool verify_closed(void) {
    const uint8_t *p;uint32_t n;
    return wifi_at("AT+CIPSTATUS",2000u,&p,&n)==WIFI_OK&&no_live_socket(p,n);
}
static bool close_ack(const uint8_t *p,uint32_t n) {
    bool ok=false;
    for(uint32_t i=0;i<n;) {
        uint32_t start=i;
        while(i<n&&p[i]!='\n') ++i;
        if(i==n) return false;
        uint32_t end=i++;
        if(end>start&&p[end-1u]=='\r') --end;
        uint32_t len=end-start;const uint8_t *line=p+start;
        if(!len) continue;
        if(net_equal(line,len,"OK")) {ok=true;continue;}
        if(net_equal(line,len,"AT+CIPCLOSE")||net_equal(line,len,"CLOSED")||net_equal(line,len,"WIFI DISCONNECT")) continue;
        return false;
    }
    return ok;
}
int net_recover_close(void) {
    // A bare ERROR on CIPCLOSE may mean already closed; verify independently.
    if(verify_closed()) return NET_OK;
    // Retry once in normal command mode. A clean close acknowledgement is
    // sufficient; on ERROR or any ambiguous data, verify the socket state again.
    const uint8_t *p;uint32_t n;
    if(wifi_at("AT+CIPCLOSE",2000u,&p,&n)==WIFI_OK&&close_ack(p,n)) return NET_OK;
    return verify_closed()?NET_OK:NET_ERR_STATE;
}
int net_recover(void) {
    if(owner==NET_OWNER_TCP) return tcp_close();
    if(owner==NET_OWNER_UDP) return udp_close();
    return NET_OK;
}
