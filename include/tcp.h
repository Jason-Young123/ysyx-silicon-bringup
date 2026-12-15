#ifndef YSYX_TCP_H
#define YSYX_TCP_H
#include "net.h"
// Single synchronous stream socket. Plain TCP; no authenticated TLS.
int tcp_open(const char *host,uint16_t port);
int tcp_send(const void *data,uint32_t length);
int tcp_recv(void *buffer,uint32_t capacity,uint32_t timeout_ms);
int tcp_close(void);
#endif
