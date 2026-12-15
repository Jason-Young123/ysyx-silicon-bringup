#include "datetime.h"
#include "timer.h"
#pragma GCC optimize ("Os")
void datetime_init(datetime_clock_t *c,uint32_t now) {*c=(datetime_clock_t){.tick=now};}
void datetime_update(datetime_clock_t *c,uint32_t now) {
    uint32_t delta=now-c->tick; c->tick=now;
    uint32_t s=0;
    if(delta>=TICKS_PER_S) {s=delta/TICKS_PER_S; delta-=s*TICKS_PER_S;}
    c->frac+=delta;
    if(c->frac>=TICKS_PER_S) {c->frac-=TICKS_PER_S;++s;}
    c->elapsed+=s; if(c->synced) c->utc+=s;
}
void datetime_set(datetime_clock_t *c,uint32_t utc,uint32_t now) {datetime_update(c,now);c->utc=utc;c->synced=true;c->frac=0;}
static bool leap(uint32_t y) {return y%4u==0u&&(y%100u!=0u||y%400u==0u);}
bool datetime_local(uint32_t utc,int32_t offset,datetime_t *d) {
    if(!d||utc<1577836800u||utc>=4102444800u||offset< -64800||offset>64800) return false;
    uint32_t local=utc+(uint32_t)offset, day=local/86400u,sec=local%86400u,y=1970,m=0;
    static const uint8_t days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    while(day>=365u+leap(y)) {day-=365u+leap(y); ++y;}
    while(m<11u) {uint32_t n=days[m]+(m==1&&leap(y)); if(day<n) break; day-=n; ++m;}
    *d=(datetime_t){(uint16_t)y,(uint8_t)(m+1),(uint8_t)(day+1),(uint8_t)(sec/3600u),(uint8_t)(sec/60u%60u),(uint8_t)(sec%60u)};
    return true;
}
static void two(char *s,uint32_t n) {s[0]=(char)('0'+n/10u);s[1]=(char)('0'+n%10u);}
void datetime_date(const datetime_t *d,char s[11]) {two(s,d->year/100u);two(s+2,d->year%100u);s[4]='-';two(s+5,d->month);s[7]='-';two(s+8,d->day);s[10]=0;}
