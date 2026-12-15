#ifndef YSYX_NET_INTERNAL_H
#define YSYX_NET_INTERNAL_H
#include "net.h"
#include "wifi.h"
typedef enum { NET_OWNER_NONE, NET_OWNER_TCP, NET_OWNER_UDP } net_owner_t;
bool net_claim(net_owner_t who);
void net_release(net_owner_t who);
int net_prepare_socket(void);
// Only call when normal AT command mode is known. Confirm closure even when
// the ESP answers ERROR to CIPCLOSE because the remote has already disconnected.
int net_recover_close(void);
int net_wifi_error(wifi_status_t s);
bool net_equal(const uint8_t *p,uint32_t n,const char *s);
bool net_uint_decimal(const uint8_t *p,uint32_t n,uint32_t *value);
char *net_append(char *p,const char *s);
char *net_append_uint(char *p,uint32_t n);
#endif
