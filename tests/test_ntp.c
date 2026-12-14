#include "test.h"
#include "net.h"
#include "wifi.h"
#include "app.h"
#include "lcd.h"
#include "timer.h"
#include "ecos/log.h"
#include "ecos/bsp/console.h"
#include <string.h>

#define LOG_TAG "NTP_TEST"
#define NTP_PORT 123u
#define NTP_SIZE 48u
#define NTP_TIMEOUT_MS 6000u
#define NTP_UNIX_DELTA 2208988800u
#define CHINA_OFFSET (8u*3600u)

// 0: use existing net_connect/net_send/net_recv APIs.
// 1: raw AT diagnostic; accepts UDP CIPSTART returning OK without CONNECT.
#define NTP_TEST_RAW 1

static const char *const servers[] = {"ntp.aliyun.com", "time.cloudflare.com"};
static uint8_t request[NTP_SIZE], response[128];

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24) | ((uint32_t)p[1]<<16) | ((uint32_t)p[2]<<8) | p[3];
}

static void put_be32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v;
}

static void init_request(void) {
    memset(request, 0, sizeof(request));
    request[0]=0x23; // LI=0, VN=4, mode=3 (client)
    // The local clock is not yet synchronized. Use a nonzero correlation
    // token in the transmit timestamp; the server echoes it in Originate.
    // MTIME-based randomness is for diagnostics, not cryptographic security.
    uint32_t rnd=timer_rand_init(mtime_read());
    put_be32(request+40, 0xE0000000u | (timer_rand(&rnd)&0x1FFFFFFFu));
    put_be32(request+44, timer_rand(&rnd));
}

static bool leap(uint32_t y) { return (y%4u==0u && y%100u!=0u) || y%400u==0u; }

static void log_time(const char *label, uint32_t unix_seconds) {
    static const uint8_t month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    uint32_t days=unix_seconds/86400u, sec=unix_seconds%86400u, y=1970u, m=0;
    while (days>=365u+leap(y)) { days-=365u+leap(y); ++y; }
    while (m<11u) {
        uint32_t d=month_days[m]+(m==1u && leap(y));
        if (days<d) break;
        days-=d; ++m;
    }
    (void)ECOS_LOGI(LOG_TAG, "%s: %04u-%02u-%02u %02u:%02u:%02u",
        label,(unsigned)y,(unsigned)(m+1u),(unsigned)(days+1u),
        (unsigned)(sec/3600u),(unsigned)((sec/60u)%60u),(unsigned)(sec%60u));
}

static void dump_hex(const uint8_t *p, uint32_t n) {
    static const char hex[]="0123456789ABCDEF";
    char line[50];
    for (uint32_t i=0;i<n;) {
        uint32_t w=0;
        while (i<n && w<48u) {
            uint8_t b=p[i++];
            line[w++]=hex[b>>4]; line[w++]=hex[b&15u]; line[w++]=' ';
        }
        line[w++]='\r'; line[w++]='\n';
        (void)bsp_console_write(line,w);
    }
}

static bool validate(uint32_t n) {
    if (n<NTP_SIZE) {
        (void)ECOS_LOGI(LOG_TAG, "INVALID: response shorter than 48 bytes");
        return false;
    }
    uint32_t li=response[0]>>6, vn=(response[0]>>3)&7u, mode=response[0]&7u, stratum=response[1];
    (void)ECOS_LOGI(LOG_TAG, "LI=%u VN=%u MODE=%u STRATUM=%u", (unsigned)li,(unsigned)vn,(unsigned)mode,(unsigned)stratum);
    if (mode!=4u || (vn!=3u && vn!=4u) || li==3u || !stratum || stratum>15u) {
        (void)ECOS_LOGI(LOG_TAG, "INVALID: not a synchronized NTP server response (stratum 0 may be KoD)");
        return false;
    }
    if (memcmp(response+24,request+40,8u)) {
        (void)ECOS_LOGI(LOG_TAG, "INVALID: originate timestamp mismatch");
        return false;
    }
    uint32_t t3=be32(response+40), frac=be32(response+44);
    if (!t3 && !frac) {
        (void)ECOS_LOGI(LOG_TAG, "INVALID: zero transmit timestamp");
        return false;
    }
    // Unsigned subtraction handles the NTP era rollover in 2036 for
    // Unix seconds representable in uint32_t. Restrict this test to 2020..2099.
    uint32_t unix_seconds=t3-NTP_UNIX_DELTA;
    if (unix_seconds<1577836800u || unix_seconds>=4102444800u) {
        (void)ECOS_LOGI(LOG_TAG, "INVALID: transmit timestamp outside supported 2020..2099 range");
        return false;
    }
    (void)ECOS_LOGI(LOG_TAG, "Origin match: PASS, Unix timestamp=%u", (unsigned)unix_seconds);
    log_time("UTC",unix_seconds);
    log_time("Beijing UTC+8",unix_seconds+CHINA_OFFSET);
    // Server transmit time only, no RTT/clock-offset compensation.
    return true;
}

#if NTP_TEST_RAW
// Diagnostic only: bypass net_connect's CONNECT+OK expectation for UDP.
// Capture short AT traffic before printing; never log during reception.
static uint8_t wire[512];

static int capture(const char *cmd, const uint8_t *tx, uint32_t len, uint32_t timeout, uint32_t *used) {
    const uint8_t *p; uint32_t n;
    wifi_status_t s=wifi_wire_exchange(cmd,tx,len,timeout,&p,&n);
    if (n>sizeof(wire)-*used) return NET_ERR_OVERFLOW;
    memcpy(wire+*used,p,n); *used+=n;
    if (s==WIFI_OK) return NET_OK;
    if (s==WIFI_TIMEOUT) return NET_ERR_TIMEOUT;
    if (s==WIFI_FRAMING) return NET_ERR_UART;
    if (s==WIFI_OVERFLOW) return NET_ERR_OVERFLOW;
    return NET_ERR_AT;
}

static int extract_ipd(uint32_t used) {
    for (uint32_t i=0;i+5u<=used;++i) {
        if (memcmp(wire+i,"+IPD,",5u)) continue;
        uint32_t j=i+5u,n=0,digits=0;
        while (j<used && wire[j]>='0' && wire[j]<='9') {
            if (++digits>4u) return NET_ERR_PROTOCOL;
            n=n*10u+(uint32_t)(wire[j++]-'0');
        }
        if (j==used) return 0;
        if (!digits || wire[j++]!=':') return NET_ERR_PROTOCOL;
        if (n>sizeof(response)) return NET_ERR_OVERFLOW;
        if (used-j<n) return 0;
        memcpy(response,wire+j,n);
        return (int)n;
    }
    return 0;
}

static int exchange_raw(const char *host, bool *can_retry) {
    *can_retry=false;
    if (wifi_at("AT+CIPMUX=0",1500u,0,0)!=WIFI_OK || wifi_at("AT+CIPMODE=0",1500u,0,0)!=WIFI_OK) return NET_ERR_AT;
    wifi_status_t info=wifi_at("AT+CIPDINFO=0",1500u,0,0);
    if (info!=WIFI_OK && info!=WIFI_AT_ERROR) return NET_ERR_AT;
    char cmd[96]="AT+CIPSTART=\"UDP\",\"";
    size_t offset=strlen(cmd), n=strlen(host);
    if (offset+n+sizeof("\",123")>sizeof(cmd)) return NET_ERR_ARGUMENT;
    memcpy(cmd+offset,host,n); memcpy(cmd+offset+n,"\",123",sizeof("\",123"));
    // wifi_at prints status after each command, never within UART reception.
    wifi_status_t ws=wifi_at(cmd,15000u,0,0);
    if (ws!=WIFI_OK) { (void)wifi_at("AT+CIPCLOSE",2000u,0,0); return NET_ERR_AT; }
    uint32_t used=0;
    int rc=capture("AT+CIPSEND=48",0,0,5000u,&used);
    bool prompt=false;
    for (uint32_t i=0;i<used;++i) if (wire[i]=='>') { prompt=true; break; }
    if (rc!=NET_OK || !prompt) {
        (void)ECOS_LOGI(LOG_TAG,"Raw CIPSEND prompt failed, rc=%d",rc);
        dump_hex(wire,used);
        // If ESP might be awaiting payload, do not inject any further AT command.
        return rc<0?rc:NET_ERR_PROTOCOL;
    }
    used=0;
    uint32_t deadline=mtime_read()+NTP_TIMEOUT_MS*TICKS_PER_MS;
    rc=capture(0,request,NTP_SIZE,NTP_TIMEOUT_MS,&used);
    int received=0, parsed=0;
    while (rc==NET_OK) {
        parsed=extract_ipd(used);
        if (parsed!=0) { if (parsed<0) rc=parsed; else received=parsed; break; }
        int32_t ticks=(int32_t)(deadline-mtime_read());
        if (ticks<=0) { rc=NET_ERR_TIMEOUT; break; }
        rc=capture(0,0,0,((uint32_t)ticks+TICKS_PER_MS-1u)/TICKS_PER_MS,&used);
    }
    // Only close after observing SEND OK (before +IPD binary payload).
    bool sent=false;
    for (uint32_t i=0;i+7u<=used;++i) {
        if (i+5u<=used && !memcmp(wire+i,"+IPD,",5u)) break;
        if (!memcmp(wire+i,"SEND OK",7u)) { sent=true; break; }
    }
    wifi_status_t close_status=sent?wifi_at("AT+CIPCLOSE",2000u,0,0):WIFI_PROTOCOL;
    (void)ECOS_LOGI(LOG_TAG,"RAW rx=%u, SEND OK=%u, close=%d, rc=%d",(unsigned)used,(unsigned)sent,(int)close_status,rc);
    dump_hex(wire,used);
    *can_retry=close_status==WIFI_OK;
    if (rc<0) return rc;
    if (!received) return NET_ERR_PROTOCOL;
    return close_status==WIFI_OK?received:NET_ERR_STATE;
}
#else
static int exchange_net(const char *host, bool *can_retry) {
    *can_retry=false;
    int conn=net_connect(host,NTP_PORT,NET_UDP);
    if (conn!=NET_OK) {
        int close_rc=net_close();
        (void)ECOS_LOGI(LOG_TAG,"UDP connect rc=%d, close_rc=%d. Try NTP_TEST_RAW=1.",conn,close_rc);
        return conn;
    }
    // Do not print between a successful send and receive: no UART FIFO.
    uint32_t start=mtime_read(), received=0;
    int sent=net_send(request,NTP_SIZE), rc=sent==NTP_SIZE?NET_OK:(sent<0?sent:NET_ERR_PROTOCOL);
    if (rc==NET_OK) {
        uint32_t deadline=mtime_read()+NTP_TIMEOUT_MS*TICKS_PER_MS;
        while (received<NTP_SIZE) {
            int32_t ticks=(int32_t)(deadline-mtime_read());
            if (ticks<=0) { rc=NET_ERR_TIMEOUT; break; }
            int n=net_recv(response+received,sizeof(response)-received,((uint32_t)ticks+TICKS_PER_MS-1u)/TICKS_PER_MS);
            if (n<=0) { rc=n?n:NET_ERR_PROTOCOL; break; }
            received+=(uint32_t)n;
        }
    }
    uint32_t elapsed=(mtime_read()-start)/TICKS_PER_MS;
    int close_rc=net_close();
    (void)ECOS_LOGI(LOG_TAG,"UDP connect=%d TX=%d RX=%u close=%d rc=%d elapsed=%u ms",
        conn,sent,(unsigned)received,close_rc,rc,(unsigned)elapsed);
    dump_hex(response,received);
    *can_retry=close_rc==NET_OK;
    if (rc<0) return rc;
    return close_rc==NET_OK?(int)received:close_rc;
}
#endif

void test_ntp(void) {
    (void)ECOS_LOGI(LOG_TAG,"Connect WiFi in Manager; return to AP list, hold BOTH 2s to start NTP.");
    if (!lcd_init()) { (void)ECOS_LOGI(LOG_TAG,"LCD init failed"); return; }
    wifi_manager();
    wifi_link_t link;
    wifi_status_t ws=wifi_link_query(&link,true);
    if (ws!=WIFI_OK || !link.connected || !link.ip[0]) {
        (void)ECOS_LOGI(LOG_TAG,"WiFi not ready, status=%d",(int)ws); return;
    }
    (void)ECOS_LOGI(LOG_TAG,"STA IP=%s",link.ip);
    for (uint32_t i=0;i<sizeof(servers)/sizeof(servers[0]);++i) {
        const char *host=servers[i];
        (void)ECOS_LOGI(LOG_TAG,"NTP %s:%u UDP",host,(unsigned)NTP_PORT);
        init_request();
        bool can_retry=false;
#if NTP_TEST_RAW
        int rc=exchange_raw(host,&can_retry);
#else
        int rc=exchange_net(host,&can_retry);
#endif
        if (rc>=0 && validate((uint32_t)rc)) {
            (void)ECOS_LOGI(LOG_TAG,"NTP PASS");
            return;
        }
        (void)ECOS_LOGI(LOG_TAG,"NTP FAIL, rc=%d",rc);
        if (!can_retry) break;
        // Only try the alternate server if the previous socket closed cleanly.
        timer_delay_ms(1000u);
    }
    (void)ECOS_LOGI(LOG_TAG,"NTP test finished without valid time; reset ESP/board before raw retry.");
}
