/* Host integration test: real smtp.c + tcp.c + net_common.c, mock ESP wire.
 * Run via tests/host/run_email_tests.sh. No network or real credentials. */
#include "smtp.h"
#include "wifi.h"
#include "tcp.h"
#include "timer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

enum scenario { GOOD, BAD_AUTH, BAD_TLS, BAD_CONFIG, BAD_CLOCK, LOST_DATA, REJECT_DATA, BAD_MULTILINE, LOST_QUIT };
static enum scenario mode;
static uint32_t ticks, pending_len, expected_tx, phase, data_count, opened, clock_queries;
static char packet[1400], tail[1400];
static const char from[]="12345@qq.com", to[]="demo@163.com";
static const char auth[]="FakeAuth12345678";
static const char subject[]="Test", body[]=".hello\n.\r\nbye";
uint32_t smtp_test_now(void) {return ticks+=TICKS_PER_MS;}
uint32_t net_test_now(void) {return ticks+=TICKS_PER_MS;}
void smtp_test_delay(uint32_t ms) {ticks+=ms*TICKS_PER_MS;}
int udp_close(void) {assert(0);return 0;}
wifi_status_t wifi_station_ip_query(char ip[16]) {strcpy(ip,"172.20.10.2");return WIFI_OK;}
static wifi_status_t response(const char *s,const uint8_t **p,uint32_t *n) {
    if(p) *p=(const uint8_t *)s;
    if(n) *n=(uint32_t)strlen(s);
    return strlen(s)?WIFI_OK:WIFI_TIMEOUT;
}
wifi_status_t wifi_at(const char *cmd,uint32_t ms,const uint8_t **p,uint32_t *n) {
    (void)ms;
    if(!strcmp(cmd,"AT+CIPSNTPCFG=1,0,\"ntp.aliyun.com\",\"ntp.tencent.com\"")) return response("OK\r\n",p,n);
    if(!strcmp(cmd,"AT+CIPSNTPTIME?")) {
        ++clock_queries;
        return response(mode==BAD_CLOCK?"+CIPSNTPTIME:Thu Jan  1 00:00:45 1970\r\nOK\r\n":
            "+CIPSNTPTIME:Tue Dec 15 08:33:16 2026\r\nOK\r\n",p,n);
    }
    if(!strcmp(cmd,"AT+CIPSTATUS")) return response("STATUS:4\r\nOK\r\n",p,n);
    if(!strcmp(cmd,"AT+CIPSSLCCONF?")) return response(mode==BAD_CONFIG?
       "+CIPSSLCCONF:0,0,0,0\r\nOK\r\n":"+CIPSSLCCONF:0,2,0,0\r\nOK\r\n",p,n);
    if(!strcmp(cmd,"AT+CIPSSLCSNI?")) return response("+CIPSSLCSNI:0,smtp.qq.com\r\nOK\r\n",p,n);
    if(!strcmp(cmd,"AT+CIPSSLCCN?")) return response("+CIPSSLCCN:0,\"smtp.qq.com\"\r\nOK\r\n",p,n);
    assert(!strcmp(cmd,"ATE0")||!strcmp(cmd,"AT+CIPMUX=0")||!strcmp(cmd,"AT+CIPMODE=0")||
           !strcmp(cmd,"AT+CIPDINFO=0")||!strcmp(cmd,"AT+SYSSTORE=0")||!strcmp(cmd,"AT+CIPRECVMODE=0")||
           !strcmp(cmd,"AT+CIPSSLCCONF=2,0,0")||!strcmp(cmd,"AT+CIPSSLCSNI=\"smtp.qq.com\"")||
           !strcmp(cmd,"AT+CIPSSLCCN=\"smtp.qq.com\""));
    return response("OK\r\n",p,n);
}
static wifi_status_t fragmented(const char *prefix,const char *s,const uint8_t **p,uint32_t *n) {
    // +IPD payload is split across capture windows (including SMTP line code).
    uint32_t len=(uint32_t)strlen(s),take=len>3u?3u:len;
    snprintf(packet,sizeof(packet),"%s+IPD,%u:%.*s",prefix,len,(int)take,s);
    strcpy(tail,s+take);pending_len=len-take;
    return response(packet,p,n);
}
wifi_status_t wifi_wire_exchange(const char *cmd,const uint8_t *data,uint32_t length,uint32_t ms,const uint8_t **p,uint32_t *n) {
    if(cmd) {
        assert(!pending_len);
        if(!strcmp(cmd,"AT+CIPSTART=\"SSL\",\"smtp.qq.com\",465")) {
            ++opened;
            if(mode==BAD_TLS) return response("ERROR\r\n",p,n);
            return fragmented("CONNECT\r\nOK\r\n","220 QQ SMTP\r\n",p,n);
        }
        if(!strcmp(cmd,"AT+CIPCLOSE")) return response("CLOSED\r\nOK\r\n",p,n);
        assert(!strncmp(cmd,"AT+CIPSEND=",11));expected_tx=(uint32_t)atoi(cmd+11);
        return response("OK\r\n> ",p,n);
    }
    if(data) {
        assert(!pending_len && length==expected_tx && length<sizeof(packet));
        char actual[1100];memcpy(actual,data,length);actual[length]=0;
        const char *r=NULL;
        switch(phase++) {
            case 0:assert(!strcmp(actual,"EHLO ysyx.local\r\n"));r=mode==BAD_MULTILINE?"250-hello\r\n550 wrong\r\n":"250-hello\r\n250-AUTH LOGIN PLAIN\r\n250 SIZE 1024\r\n";break;
            case 1:assert(!strcmp(actual,"AUTH LOGIN\r\n"));r="334 VXNlcm5hbWU6\r\n";break;
            case 2:assert(!strcmp(actual,"MTIzNDVAcXEuY29t\r\n"));r="334 UGFzc3dvcmQ6\r\n";break;
            case 3:assert(!strcmp(actual,"RmFrZUF1dGgxMjM0NTY3OA==\r\n"));r=mode==BAD_AUTH?"535 Authentication failed\r\n":"235 Authentication OK\r\n";break;
            case 4:assert(!strcmp(actual,"MAIL FROM:<12345@qq.com>\r\n"));r="250 OK\r\n";break;
            case 5:assert(!strcmp(actual,"RCPT TO:<demo@163.com>\r\n"));r="251 forwarding\r\n";break;
            case 6:assert(!strcmp(actual,"DATA\r\n"));r="354 send data\r\n";break;
            case 7:
                ++data_count;
                assert(strstr(actual,"From: <12345@qq.com>\r\nTo: <demo@163.com>\r\nSubject: Test\r\n"));
                assert(strstr(actual,"Date: Tue, 15 Dec 2026 08:33:16 +0000\r\n"));
                assert(strstr(actual,"\r\n\r\n..hello\r\n..\r\nbye\r\n.\r\n"));
                assert(!strstr(actual,auth));
                if(mode==LOST_DATA) return response("SEND OK\r\n",p,n);
                r=mode==REJECT_DATA?"550 blocked\r\n":"250 Accepted\r\n";break;
            case 8:
                assert(!strcmp(actual,"QUIT\r\n"));
                if(mode==LOST_QUIT) return response("SEND OK\r\n",p,n);
                return response("SEND OK\r\n+IPD,9:221 Bye\r\nCLOSED\r\n",p,n);
            default:assert(0);
        }
        return fragmented("SEND OK\r\n",r,p,n);
    }
    if(pending_len) {pending_len=0;return response(tail,p,n);}
    ticks+=ms*TICKS_PER_MS;return response("",p,n);
}
static smtp_result_t run(enum scenario s) {
    mode=s;ticks=0;pending_len=0;expected_tx=0;phase=0;data_count=0;opened=0;clock_queries=0;
    smtp_result_t r=smtp_send_qq(from,auth,to,subject,body,NULL);
    assert(!net_busy());return r;
}
int main(void) {
    const smtp_provider_t *qq=smtp_provider_get(SMTP_PROVIDER_QQ);
    assert(qq&&qq->enabled&&qq->port==465u&&qq->ca_id==0u&&!strcmp(qq->host,"smtp.qq.com"));
    assert(!smtp_provider_get(SMTP_PROVIDER_COUNT));
    assert(smtp_valid_from(SMTP_PROVIDER_163,"test@163.com")&&!smtp_valid_from(SMTP_PROVIDER_163,from));
    for(unsigned i=SMTP_PROVIDER_163;i<SMTP_PROVIDER_COUNT;++i) {
        assert(!smtp_provider_get((smtp_provider_id_t)i)->enabled);
        smtp_result_t disabled=smtp_send_provider((smtp_provider_id_t)i,from,auth,to,subject,body,NULL);
        assert(disabled.transport==NET_ERR_UNSUPPORTED&&!disabled.accepted&&!net_busy()&&!opened);
    }
    assert(smtp_valid_qq(from)&&smtp_valid_netease("abc@126.com")&&smtp_valid_netease("z@yeah.net"));
    assert(!smtp_valid_qq("a@qq.com\r\n")&&!smtp_valid_netease("a@163.com.evil")&&!smtp_valid_qq(".a@qq.com"));
    smtp_result_t r=smtp_send_qq(from,auth,to,"bad\r\nBcc: x",body,NULL);assert(r.transport==NET_ERR_ARGUMENT&&!r.accepted);
    r=run(GOOD);assert(r.accepted&&r.reply==250&&phase==9&&data_count==1&&!r.uncertain&&!r.close_failed);
    r=run(BAD_AUTH);assert(!r.accepted&&r.stage==SMTP_AUTH&&r.reply==535&&data_count==0&&phase==4);
    r=run(BAD_TLS);assert(!r.accepted&&r.stage==SMTP_TLS&&r.transport==NET_ERR_AT&&phase==0);
    r=run(BAD_CONFIG);assert(!r.accepted&&r.stage==SMTP_TLS&&r.transport==NET_ERR_PROTOCOL&&opened==0);
    r=run(BAD_CLOCK);assert(!r.accepted&&r.stage==SMTP_CLOCK&&opened==0&&clock_queries>1);
    r=run(LOST_DATA);assert(!r.accepted&&r.uncertain&&data_count==1&&phase==8&&r.transport==NET_ERR_TIMEOUT);
    r=run(REJECT_DATA);assert(!r.accepted&&!r.uncertain&&r.reply==550&&data_count==1);
    r=run(BAD_MULTILINE);assert(!r.accepted&&r.transport==NET_ERR_PROTOCOL&&phase==1);
    r=run(LOST_QUIT);assert(r.accepted&&!r.uncertain&&data_count==1&&phase==9);
    puts("SMTP: TLS config, fragmented replies, AUTH, DATA, dot stuffing, rejected/uncertain delivery, cleanup PASS");
}
