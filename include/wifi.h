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

// Exclusive GPIO0/CPU owner during AT transactions. Text AT only, not +IPD binary.
void wifi_init(void);
wifi_status_t wifi_prepare(void);
wifi_status_t wifi_at(const char *cmd, uint32_t timeout_ms, const uint8_t **response, uint32_t *length);
wifi_status_t wifi_scan(wifi_scan_result_t *result);
// Inspect a complete terminal AT line; also usable by host tests.
wifi_status_t wifi_text_terminal(const uint8_t *data, uint32_t length);
// Parse complete CWLAP lines, strongest first; also usable by host tests.
void wifi_parse_scan(const uint8_t *data, uint32_t length, wifi_scan_result_t *result);

#endif
