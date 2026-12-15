#ifndef YSYX_DATETIME_H
#define YSYX_DATETIME_H
#include <stdint.h>
#include <stdbool.h>
typedef struct {uint32_t tick,frac,elapsed,utc;bool synced;} datetime_clock_t;
typedef struct {uint16_t year;uint8_t month,day,hour,minute,second;} datetime_t;
void datetime_init(datetime_clock_t *c,uint32_t now);
void datetime_update(datetime_clock_t *c,uint32_t now);
void datetime_set(datetime_clock_t *c,uint32_t utc,uint32_t now);
bool datetime_local(uint32_t utc,int32_t offset,datetime_t *d);
void datetime_date(const datetime_t *d,char s[11]);
#endif
