#include "smtp.h"
#include "tcp.h"
#include "wifi.h"
#include "net_internal.h"
#include "timer.h"
#include <string.h>

#pragma GCC optimize ("Os")

#define SMTP_REPLY_MS 15000u
#define SMTP_DATA_MS 30000u
#define MSG_CAP 1024u
// QQ uses CA slot 0, NetEase uses provisioned CA slot 1 by default.
// Gmail remains disabled. All enabled providers require verified TLS.
static const smtp_provider_t providers[SMTP_PROVIDER_COUNT] = {
    {"QQ MAIL",  "smtp.qq.com",   "qq.com",   465, 0, true},
    {"163 MAIL", "smtp.163.com",  "163.com",  465, 1, true},
    {"126 MAIL", "smtp.126.com",  "126.com",  465, 1, true},
    {"GMAIL",    "smtp.gmail.com","gmail.com",465, UINT8_MAX, false}
};
const smtp_provider_t *smtp_provider_get(smtp_provider_id_t id) {
    return (unsigned)id<SMTP_PROVIDER_COUNT?&providers[id]:0;
}

static char tx[MSG_CAP]; // reuse for message and credential encoding; wiped on exit
static struct { uint8_t buf[192]; uint32_t pos,n; } reader;

#ifdef SMTP_HOST_TEST
extern uint32_t smtp_test_now(void);
extern void smtp_test_delay(uint32_t ms);
#define now_ticks smtp_test_now
#define delay_ms smtp_test_delay
#else
#define now_ticks mtime_read
#define delay_ms timer_delay_ms
#endif

void smtp_wipe(void *data,uint32_t n) { volatile uint8_t *p=data; while(n--) *p++=0; }

static bool bounded_ascii(const char *s,uint32_t max,bool body) {
    if (!s || !*s) return false;
    for (uint32_t i=0;s[i];++i) {
        unsigned c=(uint8_t)s[i];
        if (i>=max) return false;
        if (body && c=='\n') continue;
        if (body && c=='\r' && s[i+1u]=='\n') continue;
        if (c<32u || c>126u) return false;
    }
    return true;
}
static bool address(const char *s,const char **domain) {
    if (!bounded_ascii(s,SMTP_ADDR_MAX,false)) return false;
    uint32_t n=0;
    for (;s[n] && s[n]!='@';++n) {
        char c=s[n];
        if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'||c=='+')) return false;
        if (c=='.' && (!n || s[n-1u]=='.')) return false;
    }
    if (!n || s[n-1u]=='.' || s[n]!='@') return false;
    *domain=s+n+1u; return true;
}
static bool domain_is(const char *s,const char *d) {
    while (*s && *d) {
        char c=*s++;
        if (c>='A'&&c<='Z') c=(char)(c+'a'-'A');
        if (c!=*d++) return false;
    }
    return !*s && !*d;
}
bool smtp_valid_from(smtp_provider_id_t id,const char *s) {
    const smtp_provider_t *p=smtp_provider_get(id); const char *d;
    return p && address(s,&d) && domain_is(d,p->domain);
}
bool smtp_valid_qq(const char *s) {return smtp_valid_from(SMTP_PROVIDER_QQ,s);}
bool smtp_valid_netease(const char *s) {
    const char *d;return address(s,&d)&&(domain_is(d,"163.com")||domain_is(d,"126.com")||domain_is(d,"yeah.net"));
}

static uint32_t left_ms(uint32_t deadline) {
    int32_t d=(int32_t)(deadline-now_ticks());
    return d>0 ? ((uint32_t)d+TICKS_PER_MS-1u)/TICKS_PER_MS : 0u;
}
// Read a complete SMTP reply across arbitrary +IPD packet boundaries. Multiline
// replies must repeat the same status code; only the final "ddd " line ends it.
static int reply(uint16_t *out,uint32_t wait_ms) {
    uint32_t deadline=now_ticks()+wait_ms*TICKS_PER_MS;
    uint32_t line_n=0,lines=0; uint16_t code=0,first=0; uint8_t sep=0,previous=0;
    for (;;) {
        if (reader.pos==reader.n) {
            uint32_t ms=left_ms(deadline); if (!ms) return NET_ERR_TIMEOUT;
            int n=tcp_recv(reader.buf,sizeof(reader.buf),ms);
            if (n<=0) return n<0?n:NET_ERR_STATE;
            reader.pos=0; reader.n=(uint32_t)n;
        }
        uint8_t c=reader.buf[reader.pos++];
        if (c=='\n') {
            if (previous!='\r' || line_n<4u || code<100u || (first && first!=code)) return NET_ERR_PROTOCOL;
            if (!first) first=code;
            if (sep!='-') { if (sep!=' ' && sep!='\r') return NET_ERR_PROTOCOL; *out=code; return NET_OK; }
            if (++lines>=64u) return NET_ERR_PROTOCOL;
            line_n=0;code=0;sep=0;previous=0;
            continue;
        }
        if (previous=='\r' || ++line_n>512u) return NET_ERR_PROTOCOL;
        if (line_n<=3u) {
            if (c<'0'||c>'9') return NET_ERR_PROTOCOL;
            code=(uint16_t)(code*10u+c-'0');
        } else if (line_n==4u) sep=c;
        previous=c;
    }
}

static bool expect(smtp_result_t *r,uint16_t wanted,uint16_t alternate,uint32_t wait) {
    r->reply=0; r->transport=reply(&r->reply,wait);
    return r->transport==NET_OK && (r->reply==wanted || (alternate && r->reply==alternate));
}
static bool send_expect(smtp_result_t *r,const char *s,uint16_t wanted,uint16_t alternate,uint32_t wait) {
    uint32_t len=(uint32_t)strlen(s);
    r->reply=0;
    int rc=tcp_send(s,len);
    if (rc!=(int)len) {r->transport=rc<0?rc:NET_ERR_PROTOCOL;return false;}
    return expect(r,wanted,alternate,wait);
}
static void stage(smtp_result_t *r,smtp_stage_t s,smtp_progress_t cb) {
    r->stage=s; r->transport=NET_OK;r->reply=0;if (cb) cb(s);
}
static void encode64(const char *s) {
    static const char map[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *p=tx;
    while (*s) {
        uint32_t a=(uint8_t)*s++,b=0,c=0,n=1;
        if (*s) {b=(uint8_t)*s++;++n;}
        if (*s) {c=(uint8_t)*s++;++n;}
        *p++=map[a>>2]; *p++=map[((a&3u)<<4)|(b>>4)];
        *p++=n>1u?map[((b&15u)<<2)|(c>>6)]:'=';
        *p++=n>2u?map[c&63u]:'=';
    }
    *p++='\r';*p++='\n';*p=0;
}
static uint32_t dec2(const uint8_t *s) {
    if (s[0]<'0'||s[0]>'9'||s[1]<'0'||s[1]>'9') return 255u;
    return (s[0]-'0')*10u+s[1]-'0';
}
// Parse the UTC asctime reply (no wall-clock dependence on the RV32E).
// Produce RFC 5322 date, rejecting the startup 1970 clock and malformed data.
static bool date_from_at(const uint8_t *p,uint32_t n,char out[32]) {
    static const char tag[]="+CIPSNTPTIME:";
    static const char weekdays[]="SunMonTueWedThuFriSat";
    static const char months[]="JanFebMarAprMayJunJulAugSepOctNovDec";
    static const uint8_t mdays[]={31,28,31,30,31,30,31,31,30,31,30,31};
    for (uint32_t i=0;i+sizeof(tag)-1u+26u<=n;++i) {
        if ((i && p[i-1u]!='\n') || memcmp(p+i,tag,sizeof(tag)-1u)) continue;
        const uint8_t *s=p+i+sizeof(tag)-1u;
        if(s[3]!=' '||s[7]!=' '||s[10]!=' '||s[13]!=':'||s[16]!=':'||s[19]!=' '||s[24]!='\r'||s[25]!='\n') return false;
        uint32_t w=0,m=0;
        while(w<7u && memcmp(s,weekdays+3u*w,3u)) ++w;
        while(m<12u && memcmp(s+4,months+3u*m,3u)) ++m;
        if (w==7u||m==12u) return false;
        uint32_t century=dec2(s+20),year=dec2(s+22);
        if (century!=20u||year<24u||year>99u) return false;
        uint32_t day=s[8]==' '? (s[9]>='0'&&s[9]<='9'?(uint32_t)(s[9]-'0'):255u) : dec2(s+8);
        uint32_t max_day=mdays[m]+(m==1u && year%4u==0u);
        if (!day||day>max_day||dec2(s+11)>23u||dec2(s+14)>59u||dec2(s+17)>59u) return false;
        char *q=out;
        memcpy(q,s,3);q+=3;*q++=',';*q++=' ';*q++=(char)('0'+day/10u);*q++=(char)('0'+day%10u);*q++=' ';
        memcpy(q,s+4,3);q+=3;*q++=' ';memcpy(q,s+20,4);q+=4;*q++=' ';memcpy(q,s+11,8);q+=8;
        net_append(q," +0000");return true;
    }
    return false;
}
static int sync_clock(char date[32]) {
    int rc=net_wifi_error(wifi_at("AT+CIPSNTPCFG=1,0,\"ntp.aliyun.com\",\"ntp.tencent.com\"",2500u,0,0));
    if (rc<0) return rc;
    uint32_t deadline=now_ticks()+20000u*TICKS_PER_MS;
    do {
        const uint8_t *rx; uint32_t n;
        wifi_status_t a=wifi_at("AT+CIPSNTPTIME?",1500u,&rx,&n);
        if (a==WIFI_OK && date_from_at(rx,n,date)) return NET_OK;
        if (a!=WIFI_OK && a!=WIFI_TIMEOUT) return net_wifi_error(a);
        delay_ms(750u);
    } while(left_ms(deadline));
    return NET_ERR_TIMEOUT;
}

static void build_message(const char *from,const char *to,const char *subject,const char *body,const char *date) {
    // Bounds: 2*64 addresses + 60 subject + 240 body (worst case CRLF/dot
    // expansion <= 2*240) + headers < 1024. All fields already validated.
    char *p=net_append(tx,"From: <");p=net_append(p,from);p=net_append(p,">\r\nTo: <");p=net_append(p,to);
    p=net_append(p,">\r\nSubject: ");p=net_append(p,subject);p=net_append(p,"\r\nDate: ");p=net_append(p,date);
    p=net_append(p,"\r\nMIME-Version: 1.0\r\nContent-Type: text/plain; charset=US-ASCII\r\nContent-Transfer-Encoding: 7bit\r\n\r\n");
    bool line_start=true;
    for (;*body;++body) {
        char c=*body;
        if (c=='\r') continue; // validated CR must be followed by LF
        if (c=='\n') {*p++='\r';*p++='\n';line_start=true;continue;}
        if (line_start && c=='.') *p++='.';
        *p++=c;line_start=false;
    }
    if (!line_start) {*p++='\r';*p++='\n';}
    net_append(p,".\r\n");
}

smtp_result_t smtp_send_provider(smtp_provider_id_t id,const char *from,const char *auth,const char *to,const char *subject,const char *body,smtp_progress_t cb) {
    smtp_result_t r={.stage=SMTP_VALIDATE,.transport=NET_ERR_ARGUMENT};
    const smtp_provider_t *p=smtp_provider_get(id);
    if (!p || !p->enabled || p->ca_id>1u) {r.transport=NET_ERR_UNSUPPORTED;return r;}
    if (!smtp_valid_from(id,from)||!smtp_valid_netease(to)||!bounded_ascii(auth,SMTP_AUTH_MAX,false)||
        !bounded_ascii(subject,SMTP_SUBJECT_MAX,false)||!bounded_ascii(body,SMTP_BODY_MAX,true)) return r;
    // Auth codes are printable, non-whitespace; never put them into an AT command.
    for(const char *p=auth;*p;++p) if(*p==' ') return r;
    stage(&r,SMTP_NETWORK,cb);
    r.transport=net_recover();if(r.transport!=NET_OK) {r.close_failed=true;return r;}
    char ip[16],date[32];
    r.transport=net_wifi_error(wifi_station_ip_query(ip));
    if(r.transport!=NET_OK) return r;
    if(!ip[0]) {r.transport=NET_ERR_STATE;return r;}
    // Disable echo before any credentials are transmitted.
    r.transport=net_wifi_error(wifi_at("ATE0",1500u,0,0));if(r.transport!=NET_OK) return r;
    stage(&r,SMTP_CLOCK,cb);
    r.transport=sync_clock(date);if(r.transport!=NET_OK) return r;
    stage(&r,SMTP_TLS,cb);
    reader.pos=reader.n=0;
    r.transport=tcp_open_tls(p->host,p->port,p->ca_id);
    // 126 may serve a different chain from 163. Try the other provisioned
    // trust anchor on a rejected handshake only, before any SMTP credentials.
    // Both attempts keep auth_mode=2 and the exact 126 hostname.
    if(id==SMTP_PROVIDER_126&&r.transport==NET_ERR_AT&&!net_busy())
        r.transport=tcp_open_tls(p->host,p->port,0u);
    if(r.transport!=NET_OK) {r.close_failed=net_busy();goto done;}
    // No LCD rendering or console output between OPEN and banner capture.
    r.stage=SMTP_GREETING;
    if(!expect(&r,220,0,SMTP_REPLY_MS)) goto close;
    stage(&r,SMTP_EHLO,cb);
    if(!send_expect(&r,"EHLO ysyx.local\r\n",250,0,SMTP_REPLY_MS)) goto close;
    stage(&r,SMTP_AUTH,cb);
    if(!send_expect(&r,"AUTH LOGIN\r\n",334,0,SMTP_REPLY_MS)) goto close;
    encode64(from);
    if(!send_expect(&r,tx,334,0,SMTP_REPLY_MS)) goto close;
    smtp_wipe(tx,sizeof(tx));encode64(auth);
    if(!send_expect(&r,tx,235,0,SMTP_REPLY_MS)) goto close;
    smtp_wipe(tx,sizeof(tx));
    stage(&r,SMTP_FROM,cb);
    net_append(net_append(net_append(tx,"MAIL FROM:<"),from),">\r\n");
    if(!send_expect(&r,tx,250,0,SMTP_REPLY_MS)) goto close;
    stage(&r,SMTP_TO,cb);
    net_append(net_append(net_append(tx,"RCPT TO:<"),to),">\r\n");
    if(!send_expect(&r,tx,250,251,SMTP_REPLY_MS)) goto close;
    stage(&r,SMTP_DATA,cb);
    if(!send_expect(&r,"DATA\r\n",354,0,SMTP_REPLY_MS)) goto close;
    build_message(from,to,subject,body,date);
    r.uncertain=true; // loss of transport after the terminator must not auto-resend
    if(!send_expect(&r,tx,250,0,SMTP_DATA_MS)) {
        if(r.transport==NET_OK && r.reply>=400u && r.reply<600u) r.uncertain=false;
        goto close;
    }
    r.accepted=true;r.uncertain=false;r.stage=SMTP_ACCEPTED;
    // QUIT/cleanup errors do not invalidate the server's acceptance of mail.
    {smtp_result_t q={0};(void)send_expect(&q,"QUIT\r\n",221,0,3000u);}
close:
    if(tcp_close()!=NET_OK) r.close_failed=true;
done:
    smtp_wipe(tx,sizeof(tx));smtp_wipe(&reader,sizeof(reader));
    return r;
}

// Compatibility wrapper for existing apps and callers.
smtp_result_t smtp_send_qq(const char *from,const char *auth,const char *to,const char *subject,const char *body,smtp_progress_t cb) {
    return smtp_send_provider(SMTP_PROVIDER_QQ,from,auth,to,subject,body,cb);
}
