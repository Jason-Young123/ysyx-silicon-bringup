#ifndef YSYX_HTTP_H
#define YSYX_HTTP_H
#include "net.h"

#define HTTP_HEADER_MAX 2048u

typedef struct {
    uint16_t status_code;
    uint32_t body_length;
} http_response_t;

// Plain HTTP/1.0 only, one request/connection; no TLS, redirects, chunked
// encoding, compression or authentication. Use only non-sensitive data.
// Returns NET_OK when the full response body fits and is received, including
// non-2xx HTTP responses (check status_code). No implicit NUL terminator.
int http_get(const char *host, uint16_t port, const char *path, void *body, uint32_t capacity, http_response_t *response);
int http_post(const char *host, uint16_t port, const char *path, const char *content_type, const void *request_body, uint32_t request_length, void *body, uint32_t capacity, http_response_t *response);
#endif
