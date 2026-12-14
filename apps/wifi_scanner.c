#include "app.h"
#include "wifi.h"
#include "lcd.h"
#include "ui.h"
#include "key.h"
#include "timer.h"
#include "seg.h"

#pragma GCC optimize ("Os")

#define ROWS 3u
#define ROW_H 26u
#define WIFI_GOOD UI_ACCENT
#define WIFI_FAIR LCD_RGB565(255, 192, 92)

static wifi_scan_result_t scan;

static uint8_t stable_keys(void) {
    uint8_t k = key_read_all(), count = 1u;
    while (count < 3u) {
        timer_delay_ms(5u);
        uint8_t next = key_read_all();
        if (next != k) { k = next; count = 1u; }
        else ++count;
    }
    return k;
}

static void release_keys(void) { while (stable_keys()) {} }

static uint8_t gesture(void) {
    uint8_t k;
    do { k = stable_keys(); } while (!k);
    uint8_t action = k;
    while ((k = stable_keys()) != 0u) if (k == 3u) action = 3u;
    return action;
}

static const char *error_name(wifi_status_t s) {
    switch (s) {
        case WIFI_AT_ERROR: return "ESP AT ERROR";
        case WIFI_TIMEOUT: return "NO AT RESPONSE";
        case WIFI_FRAMING: return "UART FRAME ERROR";
        case WIFI_OVERFLOW: return "RX BUFFER FULL";
        case WIFI_PROTOCOL: return "PARSE ERROR";
        default: return "";
    }
}

static const char *auth_name(uint8_t auth) {
    switch (auth) {
        case 0: return "OPEN";
        case 1: return "WEP";
        case 2: return "WPA";
        case 3: return "WPA2";
        case 4: return "MIXED";
        default: return "SEC";
    }
}

// Existing 5x7 font cannot render CJK. One '?' per unsupported character.
static void display_ssid(char out[17], const char *name) {
    uint32_t i = 0, n = 0;
    if (!name[0]) name = "HIDDEN";
    while (name[i] && n < 16u) {
        uint8_t c = (uint8_t)name[i++];
        if (c >= 0x80u) {
            while (((uint8_t)name[i] & 0xC0u) == 0x80u) ++i;
            out[n++] = '?';
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                   c == ' ' || c == '-' || c == '_' || c == '.' || c == '/' || c == ':') out[n++] = (char)c;
        else out[n++] = '?';
    }
    if (name[i] && n) out[n-1] = '>';
    out[n] = 0;
}

static void two_digits(char *s, uint32_t n) {
    uint32_t t = 0;
    while (n >= 10u) { n -= 10u; ++t; }
    s[0] = (char)('0' + t); s[1] = (char)('0' + n);
}

static bool bars(uint32_t y, int32_t rssi) {
    uint32_t level = rssi >= -50 ? 4u : rssi >= -65 ? 3u : rssi >= -78 ? 2u : 1u;
    uint16_t fg = level >= 3u ? WIFI_GOOD : level == 2u ? WIFI_FAIR : UI_ALERT;
    for (uint32_t i = 0; i < 4u; ++i) {
        uint32_t h = 3u + (i << 1);
        if (!ui_fill(104u + (i << 2), y + 10u - h, 3u, h, i < level ? fg : UI_LINE)) return false;
    }
    return true;
}

static bool ap_row(uint32_t y, const wifi_ap_t *ap) {
    char ssid[17], info[] = "-000 dBm CH00      ";
    display_ssid(ssid, ap->ssid);
    uint32_t magnitude = (uint32_t)(-(int32_t)ap->rssi);
    if (magnitude < 100u) {
        info[0] = ' '; info[1] = '-'; two_digits(info+2, magnitude);
    } else { info[1] = '1'; two_digits(info+2, magnitude-100u); }
    two_digits(info+11, ap->channel);
    const char *auth = auth_name(ap->auth);
    for (uint32_t i = 0; auth[i] && i < 5u; ++i) info[14+i] = auth[i];
    return ui_fill(4u, y, 120u, 24u, UI_PANEL) &&
           ui_fill(4u, y, 2u, 24u, UI_LINE) &&
           ui_text(8u, y+1u, 96u, ssid, UI_TEXT, UI_PANEL, false) &&
           bars(y+1u, ap->rssi) &&
           ui_text(8u, y+12u, 114u, info, UI_MUTED, UI_PANEL, false);
}

static bool result_page(uint32_t page, wifi_status_t status) {
    uint32_t pages = (scan.count + ROWS - 1u) / ROWS;
    char page_label[] = "AP000 P00/00";
    uint32_t total = scan.total > 999u ? 999u : scan.total, hundreds = 0;
    while (total >= 100u) { total -= 100u; ++hundreds; }
    page_label[2] = (char)('0' + hundreds);
    two_digits(page_label+3, total);
    two_digits(page_label+7, page+1u); two_digits(page_label+10, pages ? pages : 1u);
    if (!ui_fill(0u, 12u, 128u, 92u, UI_BG) ||
        !app_centered_text(12u, page_label, UI_MUTED, UI_BG)) return false;
    for (uint32_t i = 0; i < ROWS; ++i) {
        uint32_t index = page * ROWS + i;
        if (index >= scan.count) break;
        if (!ap_row(24u+i*ROW_H, &scan.ap[index])) return false;
    }
    if (!scan.count && !app_centered_text(48u, status == WIFI_OK ? "NO NETWORKS" : error_name(status), status == WIFI_OK ? UI_MUTED : UI_ALERT, UI_BG)) return false;
    return app_centered_text(104u, "K0 PAGE K1 SCAN", UI_MUTED, UI_BG) &&
           app_centered_text(116u, "BOTH MENU", UI_ACCENT, UI_BG);
}

static bool start_frame(const char *detail) {
    return lcd_clear(UI_BG) &&
           app_centered_text(1u, "WiFi Scanner", UI_TEXT, UI_BG) &&
           ui_message_card("SCANNING", detail, "PLEASE WAIT", UI_ACCENT);
}

void wifi_scanner(void) {
    key_init(); seg_init(); release_keys();
    bool ready = false;
    for (;;) {
        if (!start_frame(ready ? "SEARCHING 2.4G" : "ESP-01S 9600")) return;
        wifi_status_t status = ready ? WIFI_OK : wifi_prepare();
        scan.count = scan.total = scan.invalid = 0;
        if (status == WIFI_OK) {
            ready = true;
            status = wifi_scan(&scan);
        }
        if (status != WIFI_OK) ready = false;
        // Capture is complete before LCD/SEG output; no key gesture leaks through.
        if (!lcd_clear(UI_BG) || !app_centered_text(1u, status != WIFI_OK && scan.count ? "WiFi / Partial" : scan.total > scan.count ? "WiFi / Top 64" : "WiFi Scanner", status != WIFI_OK && scan.count ? UI_ALERT : UI_TEXT, UI_BG)) return;
        seg_display_deci(scan.total);
        uint32_t page = 0;
        if (!result_page(page, status)) return;
        release_keys();
        for (;;) {
            uint8_t k = gesture();
            if (k == 3u) return; // Already released, launcher returns immediately.
            if (k == 2u) break;
            if (scan.count > ROWS) {
                if ((++page)*ROWS >= scan.count) page = 0;
                if (!result_page(page, status)) return;
            }
        }
    }
}
