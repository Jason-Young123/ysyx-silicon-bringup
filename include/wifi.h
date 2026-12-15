#ifndef YSYX_SILICON_BRINGUP_WIFI_H
#define YSYX_SILICON_BRINGUP_WIFI_H

#include <stdint.h>
#include <stdbool.h>

#ifndef WIFI_BAUD
#define WIFI_BAUD 9600u
#endif
#ifndef WIFI_RX_EARLY
#define WIFI_RX_EARLY 1 // Earlier 1/4-bit sample; 0 restores diagnostic 3/8.
#endif
#define WIFI_SCAN_MAX 64u
#define WIFI_SSID_MAX 32u
#define WIFI_PASSWORD_MAX 64u

typedef enum {
    WIFI_OK = 0, WIFI_AT_ERROR, WIFI_TIMEOUT, WIFI_FRAMING, WIFI_OVERFLOW, WIFI_PROTOCOL
} wifi_status_t;

typedef struct {
    char ssid[WIFI_SSID_MAX + 1u];
    uint8_t bssid[6];
    int8_t rssi;
    uint8_t channel, auth;
} wifi_ap_t;

typedef struct {
    wifi_ap_t ap[WIFI_SCAN_MAX];
    uint16_t count, total, invalid;
} wifi_scan_result_t;

typedef struct {
    bool connected;
    char ssid[WIFI_SSID_MAX + 1u];
    uint8_t bssid[6];
    char ip[16];
    int8_t rssi;
    uint8_t channel;
} wifi_link_t;

// Exclusive GPIO0/CPU owner during AT transactions. Text AT only, not +IPD binary.
void wifi_init(void);
wifi_status_t wifi_prepare(void);
wifi_status_t wifi_at(const char *cmd, uint32_t timeout_ms, const uint8_t **response, uint32_t *length);
wifi_status_t wifi_scan(wifi_scan_result_t *result);
// Query the current association, and optionally the station IPv4 address.
wifi_status_t wifi_link_query(wifi_link_t *link, bool with_ip);
// Read station IPv4 independently of CWJAP metadata. WIFI_OK + empty ip
// means an explicit 0.0.0.0; other statuses mean the state is unknown.
wifi_status_t wifi_station_ip_query(char ip[16]);
// Last verified association. Menu can refresh with a bounded read-only probe.
bool wifi_link_cached(void);
bool wifi_link_poll(void);
// RAM-only join (legacy *_CUR or ESP-AT 2.x SYSSTORE=0). Optional module error code 1..4 on failure.
wifi_status_t wifi_join(const wifi_ap_t *ap, const char *password, uint8_t *reason);
wifi_status_t wifi_disconnect(void);
// Exclusive socket transport: one command, one raw send, or receive only.
// Returned bytes borrow the shared AT buffer until the next WiFi transaction.
// No parsing or console output; retains the existing timing-critical UART path.
wifi_status_t wifi_wire_exchange(const char *cmd, const uint8_t *data, uint32_t length, uint32_t timeout_ms, const uint8_t **response, uint32_t *received);
// Pure helpers for host testing.
bool wifi_join_command(char *out, uint32_t cap, const wifi_ap_t *ap, const char *password);
bool wifi_join_command_modern(char *out, uint32_t cap, const wifi_ap_t *ap, const char *password);
wifi_status_t wifi_parse_link(const uint8_t *data, uint32_t length, wifi_link_t *link);
bool wifi_parse_ip(const uint8_t *data, uint32_t length, char ip[16]);
// Inspect a complete terminal AT line; also usable by host tests.
wifi_status_t wifi_text_terminal(const uint8_t *data, uint32_t length);
// Parse complete CWLAP lines, strongest first; also usable by host tests.
void wifi_parse_scan(const uint8_t *data, uint32_t length, wifi_scan_result_t *result);

#endif
