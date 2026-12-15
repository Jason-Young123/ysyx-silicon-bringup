#include "app.h"
#include "lcd.h"
#include "ui.h"
#include "key.h"
#include "timer.h"

// 2-second sampling is bandwidth-insensitive; prioritize firmware size.
#pragma GCC optimize ("Os")

/******************************* AHT20 / GPIO0 I2C *******************************/
#define SENSOR_DIR     (*(volatile uint32_t *)0x10100000u)
#define SENSOR_IN      (*(volatile const uint32_t *)0x10100004u)
#define SENSOR_OUT     (*(volatile uint32_t *)0x10100008u)
#define SENSOR_FUNC    (*(volatile uint32_t *)0x1010001Cu)
#define SENSOR_SCL     (1u << 27)
#define SENSOR_SDA     (1u << 28)
#define SENSOR_MASK    (SENSOR_SCL | SENSOR_SDA)
#define AHT20_ADDR     0x38u
#define SENSOR_MS      2000u

static bool exit_requested;

static bool sensor_exit(void) {
    if (key_read_all()) exit_requested = true;
    return exit_requested;
}

// Poll keys throughout conversion and the refresh interval, not just every 2s.
static bool sensor_wait_until(uint32_t deadline) {
    do {
        if (sensor_exit()) return false;
        if ((int32_t)(mtime_read() - deadline) >= 0) return true;
        timer_delay_ms(5u);
    } while (1);
}

static bool sensor_wait(uint32_t ms) {
    return sensor_wait_until(mtime_read() + ms * TICKS_PER_MS);
}

static void sensor_bus_init(void) {
    SENSOR_DIR &= ~SENSOR_MASK;  // Release before selecting GPIO.
    SENSOR_OUT &= ~SENSOR_MASK;  // Output latch always low (open drain).
    SENSOR_FUNC &= ~SENSOR_MASK; // Leave LCD and other pins unchanged.
}

// DIR=1 drives LOW; DIR=0 releases to the board pull-up.
// Bound clock stretching; never drive a shared I2C line high.
static bool i2c_level(uint32_t low) {
    SENSOR_DIR = (SENSOR_DIR & ~SENSOR_MASK) | low;
    if (!(low & SENSOR_SCL)) {
        uint32_t start = mtime_read();
        while (!(SENSOR_IN & SENSOR_SCL)) {
            if (mtime_read() - start >= TICKS_PER_MS) return false;
        }
    }
    timer_delay_us(5u);
    return true;
}

static bool i2c_start(void) {
    return i2c_level(0u) && (SENSOR_IN & SENSOR_SDA) &&
           i2c_level(SENSOR_SDA) && i2c_level(SENSOR_MASK);
}

static bool i2c_stop(void) {
    bool ok = i2c_level(SENSOR_MASK) && i2c_level(SENSOR_SDA) && i2c_level(0u);
    SENSOR_DIR &= ~SENSOR_MASK; // Release even on timeout.
    return ok;
}

static bool i2c_tx(uint8_t data) {
    for (uint32_t bit = 0x80u; bit; bit >>= 1) {
        uint32_t low = (data & bit) ? 0u : SENSOR_SDA;
        if (!i2c_level(SENSOR_SCL | low) || !i2c_level(low) || !i2c_level(SENSOR_SCL | low)) return false;
    }
    if (!i2c_level(SENSOR_SCL) || !i2c_level(0u)) return false;
    bool ack = !(SENSOR_IN & SENSOR_SDA);
    return i2c_level(SENSOR_SCL) && ack;
}

static bool i2c_rx(uint8_t *data, bool ack) {
    uint8_t v = 0u;
    for (uint32_t i = 0; i < 8u; ++i) {
        if (!i2c_level(SENSOR_SCL) || !i2c_level(0u)) return false;
        v = (uint8_t)((v << 1) | ((SENSOR_IN & SENSOR_SDA) != 0u));
        if (!i2c_level(SENSOR_SCL)) return false;
    }
    uint32_t low = ack ? SENSOR_SDA : 0u;
    if (!i2c_level(SENSOR_SCL | low) || !i2c_level(low) || !i2c_level(SENSOR_SCL | low)) return false;
    *data = v;
    return true;
}

static bool aht_write(const uint8_t *data, uint32_t n) {
    bool ok = i2c_start() && i2c_tx(AHT20_ADDR << 1);
    while (ok && n--) ok = i2c_tx(*data++);
    return i2c_stop() && ok;
}

static bool aht_read(uint8_t *data, uint32_t n) {
    bool ok = i2c_start() && i2c_tx((AHT20_ADDR << 1) | 1u);
    while (ok && n) { --n; ok = i2c_rx(data++, n != 0u); }
    return i2c_stop() && ok;
}

static bool aht_init(void) {
    static const uint8_t status_cmd[] = {0x71u}, init_cmd[] = {0xBEu, 0x08u, 0x00u};
    uint8_t status;
    if (!aht_write(status_cmd, 1u) || !aht_read(&status, 1u)) return false;
    if (status & 0x08u) return true;
    if (!aht_write(init_cmd, 3u) || !sensor_wait(10u)) return false;
    return aht_write(status_cmd, 1u) && aht_read(&status, 1u) && (status & 0x08u);
}

static uint8_t aht_crc(const uint8_t *data) {
    uint8_t crc = 0xFFu;
    for (uint32_t i = 0; i < 6u; ++i) {
        crc ^= data[i];
        for (uint32_t j = 0; j < 8u; ++j) crc = (uint8_t)((crc << 1) ^ ((crc & 0x80u) ? 0x31u : 0u));
    }
    return crc;
}

// Return signed temperature in 0.1 C, unsigned relative humidity in 0.1%.
// Integer-only conversion; all intermediate values fit 32 bits.
static bool aht_decode(const uint8_t *d, int32_t *temp, uint32_t *hum) {
    if ((d[0] & 0x88u) != 0x08u || aht_crc(d) != d[6]) return false;
    uint32_t h = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | (d[3] >> 4);
    uint32_t t = ((uint32_t)(d[3] & 15u) << 16) | ((uint32_t)d[4] << 8) | d[5];
    *hum = ((h << 10) - (h << 4) - (h << 3) + (1u << 19)) >> 20; // h * 1000 / 2^20
    *temp = (int32_t)(((t << 11) - (t << 5) - (t << 4) + (1u << 19)) >> 20) - 500;
    return true;
}

static bool aht_measure(int32_t *temp, uint32_t *hum) {
    static const uint8_t cmd[] = {0xACu, 0x33u, 0x00u};
    uint8_t d[7];
    if (!aht_write(cmd, 3u) || !sensor_wait(80u)) return false;
    for (uint32_t i = 0; i < 8u; ++i) {
        if (sensor_exit() || !aht_read(d, 7u)) return false;
        if (!(d[0] & 0x80u)) return aht_decode(d, temp, hum);
        if (!sensor_wait(10u)) return false;
    }
    return false; // Sensor busy beyond the bounded conversion window.
}

/******************************* Temperature / humidity UI *******************************/
#define SENSOR_BG     LCD_RGB565(23, 29, 43)
#define SENSOR_TITLE  LCD_RGB565(171, 196, 240)
#define SENSOR_LABEL  LCD_RGB565(205, 211, 221)
#define SENSOR_LINE   LCD_RGB565(64, 76, 92)
#define SENSOR_MUTED  LCD_RGB565(157, 174, 195)
#define SENSOR_TEMP   LCD_RGB565(240, 154, 72)
#define SENSOR_HUM    LCD_RGB565(109, 190, 238)

// 5x7 column glyphs (bit0 = top), enlarged 2x for readings only.
// 0..9, minus, decimal point, degree, C, percent, blank.
static const uint8_t value_font[16][5] = {
    {0x3E,0x41,0x41,0x41,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x62,0x51,0x49,0x49,0x46}, {0x22,0x41,0x49,0x49,0x36},
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3E,0x49,0x49,0x49,0x32}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x26,0x49,0x49,0x49,0x3E},
    {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00},
    {0x00,0x06,0x09,0x06,0x00}, {0x3E,0x41,0x41,0x41,0x22},
    {0x63,0x13,0x08,0x64,0x63}, {0,0,0,0,0}
};

static const uint16_t icons[2][12] = {
    {0x0000,0x3800,0x4400,0x83FE,0xA001,0xB701,0xB701,0xA001,0x83FE,0x4400,0x3800,0x0000},
    {0x0000,0x0F80,0x3060,0x4018,0x9C06,0xA001,0x8001,0x8006,0x4018,0x3060,0x0F80,0x0000}
};

// 84x14 reading band (2352 B RAM); shared with icons, no framebuffer.
static uint32_t sensor_pixels[84u * 14u / 2u];

static bool sensor_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t color) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, color);
}

static bool sensor_icon(uint32_t y, uint32_t id, uint16_t fg) {
    uint32_t *p = sensor_pixels;
    for (uint32_t x = 12u; x; --x) {
        uint32_t bits = icons[id][x - 1u];
        for (uint32_t b = 0; b < 16u; b += 2u)
            *p++ = LCD_PACK((bits & (1u << b)) ? fg : SENSOR_BG, (bits & (2u << b)) ? fg : SENSOR_BG);
    }
    return lcd_draw_rect(y, LCD_HEIGHT - 9u - 12u, 16u, 12u, sensor_pixels);
}

static uint8_t sensor_digit(uint32_t *v, uint32_t place) {
    uint8_t d = 0u;
    while (*v >= place) { *v -= place; ++d; }
    return d;
}

static void sensor_format(uint8_t *g, int32_t value, bool temp, bool valid) {
    uint32_t n = 0u;
    if (!valid) { g[n++] = 10u; g[n++] = 10u; g[n++] = 11u; g[n++] = 10u; }
    else {
        if (value < 0) { g[n++] = 10u; value = -value; }
        uint32_t v = (uint32_t)value;
        if (v >= 1000u) g[n++] = sensor_digit(&v, 1000u);
        if (v >= 100u || value >= 1000) g[n++] = sensor_digit(&v, 100u);
        g[n++] = sensor_digit(&v, 10u);
        g[n++] = 11u; g[n++] = (uint8_t)v;
    }
    if (temp) { g[n++] = 12u; g[n++] = 13u; }
    else g[n++] = 14u;
    while (n < 7u) g[n++] = 15u;
}

// Logical X increases opposite the physical row index; pack rotated pixels
// exactly as app_menu.c does. One SPI window for each changed reading.
static bool sensor_value(uint32_t y, int32_t value, bool temp, bool valid) {
    uint8_t g[7];
    sensor_format(g, value, temp, valid);
    uint16_t fg = temp ? SENSOR_TEMP : SENSOR_HUM;
    uint32_t *p = sensor_pixels;
    for (uint32_t i = 7u; i; --i) {
        for (uint32_t c = 6u; c; --c) {
            uint32_t bits = c == 6u ? 0u : value_font[g[i - 1u]][c - 1u];
            for (uint32_t rep = 0; rep < 2u; ++rep) {
                for (uint32_t b = 0; b < 7u; ++b) {
                    uint16_t color = (bits & (1u << b)) ? fg : SENSOR_BG;
                    *p++ = LCD_PACK(color, color);
                }
            }
        }
    }
    return lcd_draw_rect(y, LCD_HEIGHT - 30u - 84u, 14u, 84u, sensor_pixels);
}

static bool sensor_frame(void) {
    // Short LCD bands let key presses interrupt even the initial drawing.
    for (uint32_t y = 0; y < LCD_HEIGHT; y += 8u)
        if (sensor_exit() || !sensor_fill(0u, y, LCD_WIDTH, 8u, SENSOR_BG)) return false;
    return !sensor_exit() && app_centered_text(6u, "TEMP & HUMIDITY", SENSOR_TITLE, SENSOR_BG) &&
           !sensor_exit() && sensor_fill(8u, 22u, 112u, 1u, SENSOR_LINE) &&
           !sensor_exit() && app_centered_text(28u, "TEMPERATURE", SENSOR_LABEL, SENSOR_BG) &&
           !sensor_exit() && sensor_icon(39u, 0u, SENSOR_TEMP) &&
           !sensor_exit() && sensor_value(40u, 0, true, false) &&
           !sensor_exit() && app_centered_text(64u, "HUMIDITY   ", SENSOR_LABEL, SENSOR_BG) &&
           !sensor_exit() && sensor_icon(75u, 1u, SENSOR_HUM) &&
           !sensor_exit() && sensor_value(76u, 0, false, false) &&
           !sensor_exit() && sensor_fill(8u, 106u, 112u, 1u, SENSOR_LINE) &&
           !sensor_exit() && app_centered_text(115u, "ANY KEY EXIT", UI_MUTED, SENSOR_BG);
}

/******************************* Public application *******************************/
void sensor(void) {
    key_init();
    exit_requested = false;
    sensor_bus_init();
    if (!sensor_frame() || !sensor_wait(100u)) goto done;

    bool initialized = false, prev_valid = false, first = true;
    int32_t prev_t = 0;
    uint32_t prev_h = 0u;
    while (!sensor_exit()) {
        uint32_t deadline = mtime_read() + SENSOR_MS * TICKS_PER_MS;
        int32_t t = 0;
        uint32_t h = 0u;
        if (!initialized) initialized = aht_init();
        bool valid = initialized && !sensor_exit() && aht_measure(&t, &h);
        if (sensor_exit()) break;

        if (valid != prev_valid || (valid && t != prev_t))
            if (!sensor_value(40u, t, true, valid)) break;
        if (sensor_exit()) break;
        if (valid != prev_valid || (valid && h != prev_h))
            if (!sensor_value(76u, (int32_t)h, false, valid)) break;
        if (sensor_exit()) break;
        if (first || valid != prev_valid)
            if (!app_centered_text(94u, valid ? "" : "AHT20 ERROR", SENSOR_MUTED, SENSOR_BG)) break;

        first = false; prev_valid = valid; prev_t = t; prev_h = h;
        if (!valid) initialized = false; // Retry after communication/CRC failures.
        if (!sensor_wait_until(deadline)) break;
    }
done:
    SENSOR_DIR &= ~SENSOR_MASK; // Leave shared I2C bus idle for the next app.
}
