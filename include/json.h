#ifndef YSYX_JSON_H
#define YSYX_JSON_H
#include <stdint.h>
#include <stdbool.h>
typedef struct {const char *p; uint32_t n;} json_t;
bool json_root(const char *p,uint32_t n,json_t *out);
bool json_get(json_t obj,const char *key,json_t *out);
bool json_index(json_t arr,uint32_t i,json_t *out);
bool json_fixed(json_t v,uint32_t decimals,int32_t *out);
bool json_ascii(json_t v,char *out,uint32_t cap);
bool json_eq(json_t v,const char *s);
#endif
