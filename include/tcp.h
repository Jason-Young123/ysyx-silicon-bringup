#ifndef YSYX_TCP_H
#define YSYX_TCP_H
#include "net.h"
// Single synchronous stream socket. One exclusive plain TCP or verified TLS connection.
int tcp_open(const char *host,uint16_t port);
// ESP-AT 2.2: auth_mode=2, CA ID 0/1, matching CN/SNI. Caller syncs ESP UTC first.
int tcp_open_tls(const char *host,uint16_t port,uint8_t ca_id);
int tcp_send(const void *data,uint32_t length);
int tcp_recv(void *buffer,uint32_t capacity,uint32_t timeout_ms);
int tcp_close(void);
#endif
