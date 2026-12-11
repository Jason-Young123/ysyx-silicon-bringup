#include <stdint.h>
#include <stdbool.h>
#include "timer.h"

/* UART1: SDK 3.0.0, ysyx-2512-2. UART0: existing debug console. */
#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define REG8(a)  (*(volatile uint8_t *)(uintptr_t)(a))
#define WIFI_LCR REG32(0x10103000u)
#define WIFI_DIV REG32(0x10103004u)
#define WIFI_TRX REG32(0x10103008u)
#define WIFI_FCR REG32(0x1010300Cu)
#define WIFI_LSR REG32(0x10103010u)
#define WIFI_GPIO_FUNC REG32(0x1010001Cu)
#define WIFI_GPIO_MUX  REG32(0x10100020u)
#define CONSOLE_TX REG8(0x10000000u)
#define CONSOLE_LSR REG8(0x10000005u)

#define RX_EMPTY 0x80u
#define TX_FULL  0x100u
#define RX_CAP   2048u

static uint8_t rx_buf[RX_CAP];

static void putc0(uint8_t c) {
    while (!(CONSOLE_LSR & 0x20u)) {}
    CONSOLE_TX = c;
}

static void puts0(const char *s) {
    while (*s) putc0((uint8_t)*s++);
}

static void print_dec(uint32_t v) {
    char buf[10];
    uint32_t n = 0;
    do { buf[n++] = '0' + v % 10u; v /= 10u; } while (v);
    while (n) putc0((uint8_t)buf[--n]);
}

static void print_hex(uint8_t c) {
    static const char hex[] = "0123456789ABCDEF";
    putc0(hex[c >> 4]);
    putc0(hex[c & 15u]);
}

static void uart_config(uint32_t div) {
    WIFI_GPIO_FUNC |= 3u << 25;
    WIFI_GPIO_MUX &= ~(3u << 25);
    WIFI_LCR = 0u;
    WIFI_DIV = div;
    WIFI_FCR = 0x0Fu;
    WIFI_FCR = 0x0Cu;
    WIFI_LCR = 0x1Fu;
}

static bool send_at(const char *s) {
    uint32_t deadline = mtime_read() + TICKS_PER_S;
    while (*s) {
        while (WIFI_LSR & TX_FULL)
            if ((int32_t)(mtime_read() - deadline) >= 0) return false;
        WIFI_TRX = (uint8_t)*s++;
    }
    return true;
}

static void dump_rx(uint32_t n) {
    if (!n) return;
    puts0("HEX: ");
    for (uint32_t i = 0; i < n; ++i) { print_hex(rx_buf[i]); putc0(' '); }
    puts0("\r\nASCII: ");
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t c = rx_buf[i];
        if (c == '\r') puts0("\\r");
        else if (c == '\n') puts0("\\n");
        else if (c == '\\') puts0("\\\\");
        else if (c >= 32u && c <= 126u) putc0(c);
        else { puts0("\\x"); print_hex(c); }
    }
    puts0("\r\n");
}

/* Capture first, print later to avoid slowing UART1 polling.
 * On a full buffer, flush every captured byte rather than discard it. */
static bool capture(uint32_t ms) {
    uint32_t n = 0, total = 0, match = 0;
    bool ok = false;
    const char token[] = "OK\r\n";
    uint32_t deadline = mtime_read() + ms * TICKS_PER_MS;
    while ((int32_t)(mtime_read() - deadline) < 0) {
        if (WIFI_LSR & RX_EMPTY) continue;
        uint8_t c = (uint8_t)WIFI_TRX;
        rx_buf[n++] = c;
        ++total;
        if (c == (uint8_t)token[match]) {
            if (++match == sizeof(token) - 1u) { ok = true; match = 0; }
        } else match = (c == 'O');
        if (n == RX_CAP) {
            dump_rx(n);
            puts0("WARNING: RX buffer full; UART FIFO may overrun during console output\r\n");
            n = 0;
        }
    }
    dump_rx(n);
    puts0("RX bytes="); print_dec(total); puts0("\r\n");
    if (!total) puts0("(no data)\r\n");
    return ok;
}

void wifi_receive(void) {
    static const uint32_t clocks[] = {25000000u, 50000000u};
    static const uint32_t bauds[] = {115200u, 9600u, 57600u, 38400u, 19200u, 74880u, 230400u, 460800u};
    uint32_t successes = 0;
    puts0("\r\n[WIFI] UART1 diagnostic; no Wi-Fi or TCP required\r\n");
    for (uint32_t i = 0; i < sizeof(clocks)/sizeof(clocks[0]); ++i) {
        for (uint32_t j = 0; j < sizeof(bauds)/sizeof(bauds[0]); ++j) {
            uint32_t div = (clocks[i] + bauds[j]/2u) / bauds[j] - 1u;
            puts0("\r\nCLK="); print_dec(clocks[i]); puts0(" BAUD="); print_dec(bauds[j]);
            puts0(" DIV="); print_dec(div); puts0("\r\n");
            uart_config(div);
            puts0("Before AT:\r\n"); (void)capture(150u);
            bool ok = false;
            for (uint32_t retry = 0; retry < 3u; ++retry) {
                puts0("Attempt "); print_dec(retry + 1u); puts0(": AT\\r\\n\r\n");
                bool tx = send_at("AT\r\n");
                bool got = capture(1000u);
                puts0(!tx ? "RESULT: TX TIMEOUT\r\n" : got ? "RESULT: OK\r\n" : "RESULT: NO OK\r\n");
                if (tx && got) ok = true;
            }
            puts0(ok ? "COMBINATION: PASS\r\n" : "COMBINATION: FAIL\r\n");
            if (ok) {
                ++successes;
                puts0("AT+GMR:\r\n");
                bool tx = send_at("AT+GMR\r\n");
                bool got = capture(2000u);
                puts0(tx && got ? "GMR: OK\r\n" : "GMR: FAIL\r\n");
            }
        }
    }
    puts0("\r\n[WIFI] Scan complete; successful combinations=");
    print_dec(successes); puts0("\r\n");
}
