#include "udp.h"
#include "net_internal.h"
#include "timer.h"
#include <string.h>

#pragma GCC optimize ("Os")

enum { PROMPT=1, SENT=2, ERROR=4, CLOSED=8, SEND_FAILED=16, OK=32 };
static struct {
    uint8_t data[UDP_QUEUE_SIZE][UDP_DATAGRAM_MAX], line[128];
    uint16_t lengths[UDP_QUEUE_SIZE];
    uint32_t first, count, line_n, remaining, offset, events;
    bool active, uncertain, late_terminal, discard, desync;
} u;

#ifdef NET_HOST_TEST
extern uint32_t net_test_now(void);
#define now_ticks net_test_now
#else
#define now_ticks mtime_read
#endif

static void reset(void) {
    u.first=u.count=u.line_n=u.remaining=u.offset=u.events=0;
    u.active=u.uncertain=u.late_terminal=u.discard=u.desync=false;
}
static int complete_line(void) {
    uint32_t n=u.line_n; if (n && u.line[n-1]=='\r') --n;
    const uint8_t *p=u.line;
    if (net_equal(p,n,"SEND OK")) u.events|=SENT;
    else if (net_equal(p,n,"SEND FAIL")) u.events|=ERROR|SEND_FAILED;
    else if (net_equal(p,n,"OK")) u.events|=OK;
    else if (net_equal(p,n,"ERROR") || net_equal(p,n,"FAIL") || net_equal(p,n,"link is not valid") || (n>=4u && !memcmp(p,"busy",4u))) u.events|=ERROR;
    else if (net_equal(p,n,"CLOSED") || net_equal(p,n,"WIFI DISCONNECT")) u.events|=CLOSED;
    u.line_n=0; return NET_OK;
}

// Keep each complete +IPD datagram separate, even if UART bursts split it.
static int feed(const uint8_t *p,uint32_t n) {
    while (n) {
        if (u.remaining) {
            uint32_t take=u.remaining<n?u.remaining:n;
            uint32_t slot=(u.first+u.count)&(UDP_QUEUE_SIZE-1u);
            if(!u.discard) memcpy(u.data[slot]+u.offset,p,take);
            u.offset+=take; u.remaining-=take; p+=take; n-=take;
            if (!u.remaining) { if(!u.discard) {u.lengths[slot]=(uint16_t)u.offset; ++u.count;} u.offset=0; }
            continue;
        }
        uint8_t c=*p++; --n;
        if (c=='\n') { complete_line(); continue; }
        if (c=='>' && !u.line_n) { u.events|=PROMPT; continue; }
        if (c==' ' && !u.line_n) continue;
        if (c==':' && u.line_n>=5u && !memcmp(u.line,"+IPD,",5u)) {
            uint32_t len;
            if (!net_uint_decimal(u.line+5,u.line_n-5u,&len)) return NET_ERR_PROTOCOL;
            if (!u.discard&&(len>UDP_DATAGRAM_MAX || u.count==UDP_QUEUE_SIZE)) return NET_ERR_OVERFLOW;
            u.line_n=0; u.remaining=len; u.offset=0;
            if (!len&&!u.discard) { u.lengths[(u.first+u.count)&(UDP_QUEUE_SIZE-1u)]=0; ++u.count; }
            continue;
        }
        if (u.line_n==sizeof(u.line)) return NET_ERR_PROTOCOL;
        u.line[u.line_n++]=c;
    }
    return NET_OK;
}
static uint32_t left_ms(uint32_t deadline) {
    int32_t dt=(int32_t)(deadline-now_ticks());
    return dt>0?((uint32_t)dt+TICKS_PER_MS-1u)/TICKS_PER_MS:0;
}
static int capture(const char *cmd,const uint8_t *tx,uint32_t len,uint32_t ms) {
    const uint8_t *p; uint32_t n;
    wifi_status_t s=wifi_wire_exchange(cmd,tx,len,ms,&p,&n);
    if (s!=WIFI_OK) {
        if(s!=WIFI_TIMEOUT) u.desync=true;
        return net_wifi_error(s);
    }
    int rc=feed(p,n);if(rc<0) u.desync=true;return rc;
}
static int event(const char *cmd,const uint8_t *tx,uint32_t len,uint32_t ms,uint32_t expected) {
    uint32_t deadline=now_ticks()+ms*TICKS_PER_MS;
    u.events=0;
    int rc=capture(cmd,tx,len,ms);
    for (;;) {
        if (rc<0) return rc;
        if (u.events&ERROR) return NET_ERR_AT;
        if (expected==OK&&(u.events&OK)) return NET_OK;
        if (u.events&CLOSED) return NET_ERR_STATE;
        if (u.events&expected) return NET_OK;
        uint32_t left=left_ms(deadline); if (!left) return NET_ERR_TIMEOUT;
        rc=capture(0,0,0,left);
    }
}
int udp_open(const char *host,uint16_t port) {
    if (!net_valid_host(host) || !port) return NET_ERR_ARGUMENT;
    if (!net_claim(NET_OWNER_UDP)) return NET_ERR_STATE;
    reset();
    int rc=net_prepare_socket();
    if (rc<0) { net_release(NET_OWNER_UDP); return rc; }
    char cmd[NET_HOST_MAX+40u];
    char *p=net_append(cmd,"AT+CIPSTART=\"UDP\",\""); p=net_append(p,host); p=net_append(p,"\","); net_append_uint(p,port);
    // Exactly the successful RAW diagnostic path: text AT terminal OK,
    // not a mandatory TCP CONNECT event.
    wifi_status_t s=wifi_at(cmd,15000u,0,0);
    u.active=true;
    if (s!=WIFI_OK) {
        // CIPSTART can succeed on the ESP even if the MCU lost its reply.
        // Release ownership only after confirming closure.
        (void)udp_close();return net_wifi_error(s);
    }
    return NET_OK;
}
int udp_send(const void *data,uint32_t len) {
    if (!data || !len || len>UDP_DATAGRAM_MAX) return NET_ERR_ARGUMENT;
    if (!u.active || u.uncertain) return NET_ERR_STATE;
    char cmd[24]; net_append_uint(net_append(cmd,"AT+CIPSEND="),len);
    int rc=event(cmd,0,0,5000u,PROMPT);
    if (rc<0) {
        u.uncertain=!(u.events&CLOSED)&&(rc!=NET_ERR_AT||(u.events&PROMPT));u.late_terminal=false;return rc;
    }
    rc=event(0,data,len,6000u,SENT);
    if (rc<0) {
        u.uncertain=!(u.events&(SENT|SEND_FAILED|CLOSED));u.late_terminal=u.uncertain&&rc==NET_ERR_TIMEOUT&&!u.desync;return rc;
    }
    return (int)len;
}
int udp_recv(void *buffer,uint32_t capacity,uint32_t timeout_ms) {
    if (!buffer || !capacity || !timeout_ms || timeout_ms>MAX_WAIT_MS) return NET_ERR_ARGUMENT;
    if (!u.active || u.uncertain) return NET_ERR_STATE;
    uint32_t deadline=now_ticks()+timeout_ms*TICKS_PER_MS;
    while (!u.count) {
        if (u.events&CLOSED) return NET_ERR_STATE;
        uint32_t left=left_ms(deadline); if (!left) return NET_ERR_TIMEOUT;
        int rc=capture(0,0,0,left);
        if (rc<0) return rc;
        if (u.events&ERROR) return NET_ERR_AT;
    }
    uint32_t slot=u.first,n=u.lengths[slot];
    u.first=(u.first+1u)&(UDP_QUEUE_SIZE-1u); --u.count;
    if (n>capacity) return NET_ERR_OVERFLOW;
    memcpy(buffer,u.data[slot],n); return (int)n;
}
int udp_close(void) {
    if (!u.active) return NET_OK;
    u.discard=true;u.count=0;
    if (u.uncertain) {
        if(!u.late_terminal) return NET_ERR_STATE;
        u.events=0;
        int late=capture(0,0,0,1500u);
        if(late==NET_OK&&(u.events&(SENT|SEND_FAILED|CLOSED))) u.uncertain=false;
        else {
            if(late!=NET_ERR_TIMEOUT&&late!=NET_OK) u.late_terminal=false;
            return NET_ERR_STATE;
        }
    }
    // Like TCP, continue parsing length-delimited +IPD while closing.
    int rc;
    if(u.desync) rc=net_recover_close();
    else {
        rc=(u.events&CLOSED)?NET_OK:event("AT+CIPCLOSE",0,0,2000u,OK);
        if(rc<0) rc=net_recover_close();
    }
    if (rc==NET_OK) { reset(); net_release(NET_OWNER_UDP); }
    return rc;
}
int udp_exchange(const char *host,uint16_t port,const void *tx,uint32_t tx_len,void *rx,uint32_t rx_cap,uint32_t timeout_ms) {
    if (!tx || !tx_len || tx_len>UDP_DATAGRAM_MAX || !rx || !rx_cap || !timeout_ms || timeout_ms>MAX_WAIT_MS) return NET_ERR_ARGUMENT;
    int rc=udp_open(host,port);
    if (rc<0) return rc;
    rc=udp_send(tx,tx_len);
    if (rc>=0) rc=udp_recv(rx,rx_cap,timeout_ms);
    int close_rc=udp_close();
    return rc<0?rc:close_rc<0?close_rc:rc;
}
