#ifndef YSYX_NET_H
#define YSYX_NET_H
#include <stdint.h>
#include <stdbool.h>

typedef enum { NET_TCP, NET_UDP, NET_SSL } net_protocol_t;
typedef enum {
    NET_OK=0, NET_ERR_ARGUMENT=-1, NET_ERR_TIMEOUT=-2, NET_ERR_AT=-3,
    NET_ERR_UART=-4, NET_ERR_OVERFLOW=-5, NET_ERR_PROTOCOL=-6,
    NET_ERR_STATE=-7, NET_ERR_UNSUPPORTED=-8
} net_status_t;

#define NET_HOST_MAX 127u
#define NET_SEND_MAX 2048u
#define NET_RX_CAP 8192u

// Single synchronous socket; initialize WiFi and associate before use.
// Ping: one ICMP echo, returns ESP's RTT in milliseconds only on success.
int net_ping(const char *host, uint32_t *rtt_ms);
int net_parse_ping(const uint8_t *data, uint32_t length, uint32_t *rtt_ms);
bool net_valid_host(const char *host);
int net_connect(const char *host, uint16_t port, net_protocol_t protocol);
int net_send(const void *data, uint32_t length); // bytes sent or negative error
int net_recv(void *buffer, uint32_t capacity, uint32_t timeout_ms); // bytes, 0 EOF, or negative error
int net_close(void);
#endif
