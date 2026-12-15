#ifndef YSYX_UDP_H
#define YSYX_UDP_H
#include "net.h"
#define UDP_DATAGRAM_MAX 2048u
#define UDP_QUEUE_SIZE 4u
// UDP peer registration, not a remote TCP handshake. Single socket owner.
int udp_open(const char *host,uint16_t port);
int udp_send(const void *data,uint32_t length);
// One complete datagram; zero means empty datagram, not EOF.
// If capacity is too small, discard that datagram and return overflow.
int udp_recv(void *buffer,uint32_t capacity,uint32_t timeout_ms);
int udp_close(void);
// Synchronous one request/response. Do not call from an active socket.
int udp_exchange(const char *host,uint16_t port,const void *tx,uint32_t tx_len,void *rx,uint32_t rx_cap,uint32_t timeout_ms);
#endif
