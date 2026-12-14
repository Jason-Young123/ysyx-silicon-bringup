#include "net.h"
#include "http.h"
#include "wifi.h"
#include "timer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Mock ESP serial transactions. Each script step supplies one captured burst.
// Includes split headers, binary data, terminals inside payload and close.
typedef struct { const char *cmd; const uint8_t *reply; uint32_t reply_len; const char *tx; uint32_t tx_len; } step_t;
#define STEP(c,r) {c,(const uint8_t *)(r),sizeof(r)-1u,0,0}
#define RAW(t,r) {0,(const uint8_t *)(r),sizeof(r)-1u,t,sizeof(t)-1u}
static const step_t *steps; static uint32_t count,pos,clock_ticks;
static uint8_t wire[2000]; static uint32_t wire_len;
uint32_t net_test_now(void) { return clock_ticks+=TICKS_PER_MS; }
static void script(const step_t *s, uint32_t n) { steps=s; count=n; pos=0; wire_len=0; }
wifi_status_t wifi_at(const char *cmd, uint32_t ms, const uint8_t **p, uint32_t *n) {
    (void)ms;
    assert(pos<count); const step_t *st=&steps[pos++]; assert(st->cmd && !strcmp(st->cmd,cmd));
    if (p) *p=st->reply;
    if (n) *n=st->reply_len;
    return st->reply_len>=5u && !memcmp(st->reply+st->reply_len-5u,"ROR\r\n",5u)?WIFI_AT_ERROR:WIFI_OK;
}
wifi_status_t wifi_wire_exchange(const char *cmd, const uint8_t *data, uint32_t length, uint32_t ms, const uint8_t **p, uint32_t *n) {
    (void)ms;
    assert(pos<count); const step_t *st=&steps[pos++];
    assert((!cmd && !st->cmd) || (cmd && st->cmd && !strcmp(cmd,st->cmd)));
    if (st->tx) { assert(data && length==st->tx_len && !memcmp(data,st->tx,length)); }
    if (data) { assert(length<=sizeof(wire)); memcpy(wire,data,length); wire_len=length; }
    *p=st->reply; *n=st->reply_len;
    return *n?WIFI_OK:WIFI_TIMEOUT;
}
#define SETUP STEP("AT+CIPMUX=0","OK\r\n"),STEP("AT+CIPMODE=0","OK\r\n"),STEP("AT+CIPDINFO=0","ERROR\r\n")
#define CONNECT STEP("AT+CIPSTART=\"TCP\",\"example.com\",80","CONNECT\r\n\r\nOK\r\n")

int main(void) {
    uint32_t ms=999;
    const uint8_t good[]="\r\n+42\r\n\r\nOK\r\n", modern[]="+PING:0\r\nOK\r\n", timeout[]="+timeout\r\nERROR\r\n", fail[]="ERROR\r\n", malformed[]="+42\r\nO";
    assert(net_parse_ping(good,sizeof(good)-1,&ms)==NET_OK && ms==42);
    assert(net_parse_ping(modern,sizeof(modern)-1,&ms)==NET_OK && ms==0);
    assert(net_parse_ping(timeout,sizeof(timeout)-1,&ms)==NET_ERR_TIMEOUT);
    assert(net_parse_ping(fail,sizeof(fail)-1,&ms)==NET_ERR_AT);
    assert(net_parse_ping(malformed,sizeof(malformed)-1,&ms)==NET_ERR_PROTOCOL);
    assert(!net_valid_host("example.com\"\r\nAT") && net_valid_host("1.1.1.1"));
    const step_t ping[]={STEP("AT+PING=\"bing.com\"","+17\r\nOK\r\n")};
    script(ping,1); assert(net_ping("bing.com",&ms)==NET_OK && ms==17 && pos==count);

    const step_t socket[]={
        SETUP, STEP("AT+CIPSTART=\"TCP\",\"example.com\",80","CONNECT\r\n"), STEP(0,"OK\r\n"),
        STEP("AT+CIPSEND=3","OK\r\n> "), RAW("abc","Recv 3 bytes\r\nSEND OK\r\n+IP"),
        STEP(0,"D,9:OK\r\n\0x"), STEP(0,"yz!\r\nCLOSED\r\n")
    };
    script(socket,sizeof(socket)/sizeof(*socket)); assert(net_connect("example.com",80,NET_TCP)==0);
    assert(net_send("abc",3)==3); uint8_t out[32];
    int x=net_recv(out,5,1000); assert(x==5 && !memcmp(out,"OK\r\n\0",5));
    x=net_recv(out+5,27,1000); assert(x==1);
    x=net_recv(out+6,26,1000); assert(x==3);
    assert(!memcmp(out,"OK\r\n\0xyz!",9));
    assert(net_recv(out,1,1000)==0 && net_close()==0 && pos==count);
    assert(net_connect("example.com",443,NET_SSL)==NET_ERR_UNSUPPORTED);

    static const char request[]="GET /demo HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\nAccept-Encoding: identity\r\n\r\n";
    char sendcmd[32]; snprintf(sendcmd,sizeof(sendcmd),"AT+CIPSEND=%zu",sizeof(request)-1u);
    static const char http_response[]="HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";
    char reply[128]; snprintf(reply,sizeof(reply),"SEND OK\r\n+IPD,%zu:%s\r\nCLOSED\r\n",sizeof(http_response)-1u,http_response);
    step_t http[]={SETUP,CONNECT,STEP(sendcmd,">"),{0,(const uint8_t *)reply,(uint32_t)strlen(reply),request,sizeof(request)-1u}};
    script(http,sizeof(http)/sizeof(*http)); http_response_t r;
    assert(http_get("example.com",80,"/demo",out,sizeof(out),&r)==0);
    assert(r.status_code==200 && r.body_length==5 && !memcmp(out,"hello",5) && pos==count);
    script(http,sizeof(http)/sizeof(*http));
    assert(http_get("example.com",80,"/demo",out,3,&r)==NET_ERR_OVERFLOW && pos==count);
    static const char chunked[]="HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n";
    snprintf(reply,sizeof(reply),"SEND OK\r\n+IPD,%zu:%s\r\nCLOSED\r\n",sizeof(chunked)-1u,chunked);
    http[5].reply_len=(uint32_t)strlen(reply);
    script(http,sizeof(http)/sizeof(*http));
    assert(http_get("example.com",80,"/demo",out,sizeof(out),&r)==NET_ERR_UNSUPPORTED);
    assert(http_get("example.com",80,"/\r\nX: y",out,sizeof(out),&r)==NET_ERR_ARGUMENT);
    puts("Net Ping, socket, HTTP mock tests PASS");
}
