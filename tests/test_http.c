#include "test.h"
#include "http.h"
#include "tcp.h"
#include "wifi.h"
#include "app.h"
#include "lcd.h"
#include "timer.h"
#include "ecos/bsp/console.h"
#include "ecos/log.h"
#include <string.h>

#define LOG_TAG "HTTP_TEST"
#define TEST_CAP 4096u

// 0: test the existing http_get() API. 1: dump raw HTTP headers/body via tcp_*.
// Use RAW mode to inspect redirects (Location), encoding and parser failures.
#define HTTP_TEST_RAW 0

static uint8_t buffer[TEST_CAP];

static const struct {
    const char *host;
    const char *path;
} targets[] = {
    {"example.com", "/"},
    {"ip-api.com", "/json/?fields=status,country,countryCode,city,lat,lon,timezone"},
    {"api.open-meteo.com", "/v1/forecast?latitude=39.90&longitude=116.41&current=temperature_2m,relative_humidity_2m,weather_code&timezone=auto"},
    {"air-quality-api.open-meteo.com", "/v1/air-quality?latitude=39.90&longitude=116.41&current=us_aqi,pm2_5,pm10"}
};

static const char *error_name(int rc) {
    switch (rc) {
        case NET_OK: return "OK";
        case NET_ERR_ARGUMENT: return "ARGUMENT";
        case NET_ERR_TIMEOUT: return "TIMEOUT";
        case NET_ERR_AT: return "ESP AT ERROR";
        case NET_ERR_UART: return "UART FRAME ERROR";
        case NET_ERR_OVERFLOW: return "BUFFER OVERFLOW";
        case NET_ERR_PROTOCOL: return "PROTOCOL ERROR";
        case NET_ERR_STATE: return "SOCKET STATE";
        case NET_ERR_UNSUPPORTED: return "UNSUPPORTED HTTP FEATURE";
        default: return "UNKNOWN ERROR";
    }
}

static void dump(const uint8_t *p, uint32_t n) {
    // No console output until the socket transaction has ended.
    (void)bsp_console_write("----- RESPONSE BEGIN -----\r\n", sizeof("----- RESPONSE BEGIN -----\r\n")-1u);
    if (n) (void)bsp_console_write((const char *)p, n);
    (void)bsp_console_write("\r\n----- RESPONSE END -----\r\n", sizeof("\r\n----- RESPONSE END -----\r\n")-1u);
}

#if HTTP_TEST_RAW
static int raw_get(const char *host, const char *path) {
    // All hosts/paths here are fixed literals and the request fits this buffer.
    char request[512];
    uint32_t len = 0;
    const char *const parts[] = {"GET ", path, " HTTP/1.0\r\nHost: ", host, "\r\nConnection: close\r\nAccept-Encoding: identity\r\n\r\n"};
    for (uint32_t i = 0; i < sizeof(parts)/sizeof(parts[0]); ++i) {
        uint32_t n = (uint32_t)strlen(parts[i]);
        if (n > sizeof(request)-len) return NET_ERR_OVERFLOW;
        memcpy(request+len, parts[i], n);
        len += n;
    }

    uint32_t received = 0;
    int rc = tcp_open(host, 80u);
    if (rc == NET_OK) {
        rc = tcp_send(request, len);
        if (rc >= 0) {
            rc = NET_OK;
            uint32_t deadline = mtime_read()+20000u*TICKS_PER_MS;
            while (received < TEST_CAP) {
                int32_t ticks = (int32_t)(deadline-mtime_read());
                if (ticks <= 0) { rc = NET_ERR_TIMEOUT; break; }
                int n = tcp_recv(buffer+received, TEST_CAP-received, ((uint32_t)ticks+TICKS_PER_MS-1u)/TICKS_PER_MS);
                if (n < 0) { rc = n; break; }
                if (!n) break;
                received += (uint32_t)n;
            }
            if (received == TEST_CAP) rc = NET_ERR_OVERFLOW;
        }
    }
    int close_rc = tcp_close();
    if (rc == NET_OK) rc = close_rc;
    (void)ECOS_LOGI(LOG_TAG, "Raw bytes=%u close_rc=%d", (unsigned)received, close_rc);
    dump(buffer, received);
    return rc;
}
#endif

void test_http(void) {
    (void)ECOS_LOGI(LOG_TAG, "Connect WiFi in Manager; return to AP list, hold BOTH 2s to start test.");
    // Use existing Manager to connect without embedding a password in firmware.
    // app_menu normally initializes LCD before calling Manager; do it here instead.
    if (!lcd_init()) {
        (void)ECOS_LOGI(LOG_TAG, "LCD init failed");
        return;
    }
    wifi_manager();

    wifi_link_t link;
    wifi_status_t ws = wifi_link_query(&link, true);
    if (ws != WIFI_OK || !link.connected || !link.ip[0]) {
        (void)ECOS_LOGI(LOG_TAG, "WiFi not ready (status=%d); connect and run again", (int)ws);
        return;
    }
    (void)ECOS_LOGI(LOG_TAG, "STA IP=%s", link.ip);

    for (uint32_t i = 0; i < sizeof(targets)/sizeof(targets[0]); ++i) {
        (void)ECOS_LOGI(LOG_TAG, "GET http://%s%s", targets[i].host, targets[i].path);
        uint32_t start = mtime_read();
#if HTTP_TEST_RAW
        int rc = raw_get(targets[i].host, targets[i].path);
        (void)ECOS_LOGI(LOG_TAG, "raw rc=%d (%s)", rc, error_name(rc));
#else
        http_response_t response = {0};
        int rc = http_get(targets[i].host, 80u, targets[i].path, buffer, sizeof(buffer), &response);
        uint32_t elapsed = (mtime_read()-start)/TICKS_PER_MS;
        (void)ECOS_LOGI(LOG_TAG, "rc=%d (%s), HTTP=%u, body=%u bytes, elapsed=%u ms",
                        rc, error_name(rc), (unsigned)response.status_code, (unsigned)response.body_length, (unsigned)elapsed);
        dump(buffer, response.body_length);
#endif
        if (rc == NET_ERR_STATE) {
            (void)ECOS_LOGI(LOG_TAG, "Socket not synchronized; stop and reset ESP/board before retry");
            break;
        }
#if HTTP_TEST_RAW
        (void)start;
#endif
        timer_delay_ms(500u);
    }
    (void)ECOS_LOGI(LOG_TAG, "HTTP test finished");
}
