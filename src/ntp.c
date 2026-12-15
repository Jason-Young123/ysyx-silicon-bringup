#include "ntp.h"
#include "udp.h"
#include "timer.h"
#include <string.h>
#pragma GCC optimize ("Os")
static uint32_t be32(const uint8_t *p) {return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static void put32(uint8_t *p,uint32_t x) {p[0]=(uint8_t)(x>>24);p[1]=(uint8_t)(x>>16);p[2]=(uint8_t)(x>>8);p[3]=(uint8_t)x;}
int ntp_parse_reply(const uint8_t *r,uint32_t len,const uint8_t token[8],uint32_t *utc) {
    if(!r||!token||!utc||len<48) return NET_ERR_PROTOCOL;
    uint32_t vn=(r[0]>>3)&7u;
    if((r[0]>>6)==3u||(r[0]&7u)!=4u||(vn!=3u&&vn!=4u)||!r[1]||r[1]>15u||memcmp(r+24,token,8)) return NET_ERR_PROTOCOL;
    uint32_t t=be32(r+40),unix_sec=t-2208988800u;
    if((!t&&!be32(r+44))||unix_sec<1577836800u||unix_sec>=4102444800u) return NET_ERR_PROTOCOL;
    *utc=unix_sec; return NET_OK;
}
#ifdef NET_HOST_TEST
extern uint32_t net_test_now(void);
#define ntp_now net_test_now
#else
#define ntp_now mtime_read
#endif
int ntp_sync(const char *host,uint32_t *utc) {
    if(!utc) return NET_ERR_ARGUMENT;
    uint8_t q[48]={0},r[128];q[0]=0x23;
    uint32_t seed=timer_rand_init(ntp_now());
    put32(q+40,0xe0000000u|(timer_rand(&seed)&0x1fffffffu));put32(q+44,timer_rand(&seed));
    int n=udp_exchange(host,123u,q,48u,r,sizeof(r),6000u);
    return n<0?n:ntp_parse_reply(r,(uint32_t)n,q+40,utc);
}
