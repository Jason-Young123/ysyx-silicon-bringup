#ifndef YSYX_NTP_H
#define YSYX_NTP_H
#include "net.h"
int ntp_parse_reply(const uint8_t *reply,uint32_t len,const uint8_t token[8],uint32_t *unix_seconds);
int ntp_sync(const char *host,uint32_t *unix_seconds);
#endif
