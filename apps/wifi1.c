#include <stdint.h>
#include <stdbool.h>
#include "timer.h"

/******************************* User configuration *******************************/
#define WIFI_SSID       "JY"
#define WIFI_PASSWORD   "88888888"
#define WIFI_SERVER_IP  "172.20.10.14"  // Windows WLAN IPv4, not the WSL IP.
#define WIFI_SERVER_PORT "8001"
#define WIFI_BAUD       115200u

// Same clock setting as SDK 3.0.0 UART1 HAL. Override if the actual UART clock differs.
#ifndef WIFI_UART_CLK_HZ
#define WIFI_UART_CLK_HZ (25 * 1000000u)
#endif
#define WIFI_BLOCK      1024u
#define WIFI_MAX_FILE   (256u * 1024u)
#define WIFI_TIMEOUT    (10u * TICKS_PER_S)
#define WIFI_TOTAL_TIME (80u * TICKS_PER_S)

/******************************* UART MMIO (ysyx-2512-2) *******************************/
#define REG32(a)        (*(volatile uint32_t *)(uintptr_t)(a))
#define REG8(a)         (*(volatile uint8_t *)(uintptr_t)(a))
#define WIFI_LCR       REG32(0x10103000u)
#define WIFI_DIV       REG32(0x10103004u)
#define WIFI_TRX       REG32(0x10103008u)
#define WIFI_FCR       REG32(0x1010300Cu)
#define WIFI_LSR       REG32(0x10103010u)
#define WIFI_GPIO_FUNC REG32(0x1010001Cu)
#define WIFI_GPIO_MUX  REG32(0x10100020u)
#define CONSOLE_TX     REG8(0x10000000u)
#define CONSOLE_LSR    REG8(0x10000005u)

static void wifi_uart_init(void) {
    const uint32_t mask = 3u << 25; // GPIO0_25 TX, GPIO0_26 RX, ALT0.
    WIFI_GPIO_FUNC |= mask;
    WIFI_GPIO_MUX &= ~mask;
    WIFI_LCR = 0u;
    WIFI_DIV = WIFI_UART_CLK_HZ / WIFI_BAUD - 1u;
    WIFI_FCR = 0x0Fu;
    WIFI_FCR = 0x0Cu;
    WIFI_LCR = 0x1Fu; // 8N1, SDK 3.0.0.
}

static void wifi_tx(const char *s) {
    while (*s) {
        while (WIFI_LSR & 0x100u) {}
        WIFI_TRX = (uint8_t)*s++;
    }
}

// Poll the timer only when RX FIFO is empty. Deadline uses wrap-safe subtraction.
static inline __attribute__((always_inline)) int wifi_rx(uint32_t deadline) {
    while (WIFI_LSR & 0x80u)
        if ((int32_t)(mtime_read() - deadline) >= 0) return -1;
    return (uint8_t)WIFI_TRX;
}

// Raw UART0 output: no printf, LF conversion or logging prefix.
static void console_write(const uint8_t *p, uint32_t n) {
    while (n--) {
        while (!(CONSOLE_LSR & 0x20u)) {}
        CONSOLE_TX = *p++;
    }
}

static void console_text(const char *s) {
    const char *p = s;
    while (*p) ++p;
    console_write((const uint8_t *)s, (uint32_t)(p - s));
}

// Decimal formatting, shared by AT commands and statistics.
static char *decimal(char buf[11], uint32_t v) {
    char *p = buf + 10;
    *p = '\0';
    do {
        uint32_t q = v / 10u;
        *--p = (char)('0' + v - ((q << 3) + (q << 1)));
        v = q;
    } while (v);
    return p;
}

/******************************* ESP8266 AT protocol *******************************/
// Match a response token, rejecting complete ERROR/FAIL lines.
// Unsolicited +IPD notifications are harmless in passive mode.
static bool wifi_expect(const char *token, uint32_t deadline) {
    const char *p = token, *err = "ERROR\r\n", *fail = "FAIL\r\n";
    uint32_t e = 0u, f = 0u;
    while ((int32_t)(mtime_read() - deadline) < 0) {
        int c = wifi_rx(deadline);
        if (c < 0) return false;
        if (c == *p) { if (!*++p) return true; }
        else p = token + (c == *token);
        e = c == err[e] ? e + 1u : (uint32_t)(c == err[0]);
        f = c == fail[f] ? f + 1u : (uint32_t)(c == fail[0]);
        if (!err[e] || !fail[f]) return false;
    }
    return false;
}

static bool wifi_cmd(const char *cmd, uint32_t timeout) {
    wifi_tx(cmd);
    wifi_tx("\r\n");
    return wifi_expect("OK\r\n", mtime_read() + timeout);
}

// Parse an unsigned decimal number and consume its terminating character.
static int wifi_number(uint32_t *out, uint32_t deadline) {
    uint32_t v = 0u, n = 0u;
    int c;
    while ((c = wifi_rx(deadline)) >= '0' && c <= '9') {
        if (++n > 6u) return -1; // ESP8266 socket buffer is only a few KiB.
        v = (v << 3) + (v << 1) + (uint32_t)(c - '0');
    }
    *out = v;
    return n ? c : -1;
}

// Request only data already buffered by ESP8266, then read its exact byte count.
// This prevents UART1 RX overruns while UART0 is busy printing the preceding block.
static int wifi_block(uint8_t *dst, uint32_t limit) {
    uint32_t available = 0u, deadline = mtime_read() + WIFI_TIMEOUT;
    do {
        wifi_tx("AT+CIPRECVLEN?\r\n");
        if (!wifi_expect("+CIPRECVLEN:", deadline)) return -1;
        int sep = wifi_number(&available, deadline);
        if ((sep != ',' && sep != '\r' && sep != '\n') ||
            !wifi_expect("OK\r\n", deadline)) return -1;
        if (available) break;
        timer_delay_ms(10u);
    } while ((int32_t)(mtime_read() - deadline) < 0);
    if (!available) return -1;

    uint32_t requested = available < limit ? available : limit, actual;
    char number[11];
    wifi_tx("AT+CIPRECVDATA=");
    wifi_tx(decimal(number, requested));
    wifi_tx("\r\n");

    deadline = mtime_read() + WIFI_TIMEOUT;
    if (!wifi_expect("+CIPRECVDATA:", deadline) ||
        wifi_number(&actual, deadline) != ',' || !actual || actual > requested) return -1;
    for (uint32_t i = 0; i < actual; ++i) {
        int c = wifi_rx(deadline);
        if (c < 0) return -1;
        dst[i] = (uint8_t)c;
    }
    return wifi_expect("OK\r\n", deadline) ? (int)actual : -1;
}

/******************************* TCP file receiver *******************************/
// Server sends: 4-byte unsigned big-endian file size, then exactly that many bytes.
// Call once after bsp_console_init(); no LCD, menu, heap, or PSRAM file buffer.
void wifi_receive(void) {
    static uint8_t buf[WIFI_BLOCK];
    const char *error = "AT handshake";
    uint32_t total = 0u, received = 0u;
    char num[11];

    console_text("\r\n[WIFI] Initializing UART1...\r\n");
    wifi_uart_init();
    timer_delay_ms(1000u);
    uint32_t drain = mtime_read() + 100u * TICKS_PER_MS;
    while ((int32_t)(mtime_read() - drain) < 0)
        if (!(WIFI_LSR & 0x80u)) (void)WIFI_TRX;

    if (!wifi_cmd("AT", 2u * TICKS_PER_S) || !wifi_cmd("ATE0", 2u * TICKS_PER_S)) goto fail;
    error = "Wi-Fi join";
    console_text("[WIFI] Joining Wi-Fi...\r\n");
    if (!wifi_cmd("AT+CWMODE=1", 2u * TICKS_PER_S) ||
        !wifi_cmd("AT+CWJAP=\"" WIFI_SSID "\",\"" WIFI_PASSWORD "\"", 30u * TICKS_PER_S)) goto fail;
    console_text("[WIFI] Wi-Fi connected.\r\n");

    error = "passive TCP configuration";
    if (!wifi_cmd("AT+CIPMODE=0", 2u * TICKS_PER_S) ||
        !wifi_cmd("AT+CIPMUX=0", 2u * TICKS_PER_S) ||
        !wifi_cmd("AT+CIPDINFO=0", 2u * TICKS_PER_S) ||
        !wifi_cmd("AT+CIPRECVMODE=1", 2u * TICKS_PER_S)) goto fail;
    console_text("[WIFI] Connecting to " WIFI_SERVER_IP ":" WIFI_SERVER_PORT "...\r\n");

    error = "TCP connect";
    uint32_t start = mtime_read();
    if (!wifi_cmd("AT+CIPSTART=\"TCP\",\"" WIFI_SERVER_IP "\"," WIFI_SERVER_PORT, WIFI_TIMEOUT)) goto fail;

    error = "file header";
    for (uint32_t i = 0; i < 4u;) {
        int n = wifi_block(buf + i, 4u - i);
        if (n < 0) goto close_fail;
        i += (uint32_t)n;
    }
    total = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) | ((uint32_t)buf[2] << 8) | buf[3];
    if (total > WIFI_MAX_FILE) { error = "file too large (>256 KiB)"; goto close_fail; }

    error = "file transfer timeout/protocol";
    while (received < total) {
        if (mtime_read() - start >= WIFI_TOTAL_TIME) goto close_fail;
        uint32_t left = total - received;
        int n = wifi_block(buf, left < WIFI_BLOCK ? left : WIFI_BLOCK);
        if (n < 0) goto close_fail;
        console_write(buf, (uint32_t)n);
        received += (uint32_t)n;
    }
    // Wait until the last UART0 byte has physically left the transmitter.
    uint32_t tx_deadline = mtime_read() + 2u * TICKS_PER_MS;
    while (!(CONSOLE_LSR & 0x40u) && (int32_t)(mtime_read() - tx_deadline) < 0) {}
    uint32_t elapsed = mtime_read() - start;
    uint32_t ms = (elapsed + TICKS_PER_MS - 1u) / TICKS_PER_MS;
    if (!ms) ms = 1u;
    uint32_t rate = (total * 1000u) / ms; // 256 KiB bound keeps this in uint32_t.

    console_text("\r\n[WIFI] Received ");
    console_text(decimal(num, received));
    console_text(" B in ");
    console_text(decimal(num, ms));
    console_text(" ms, ");
    console_text(decimal(num, rate));
    console_text(" B/s\r\n");
    (void)wifi_cmd("AT+CIPCLOSE", 2u * TICKS_PER_S);
    return;

close_fail:
    (void)wifi_cmd("AT+CIPCLOSE", 2u * TICKS_PER_S);
fail:
    console_text("\r\n[WIFI] ERROR: ");
    console_text(error);
    console_text("\r\n");
}
