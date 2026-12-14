#include "wifi.h"
#include "timer.h"

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define U1_LCR REG32(0x10103000u)
#define GPIO_DIR REG32(0x10100000u)
#define GPIO_OUT REG32(0x10100008u)
#define GPIO_FUNC REG32(0x1010001Cu)
#define GPIO_MUX REG32(0x10100020u)
#define GPIO_TX (1u << 25)
#define GPIO_RX (1u << 26)
#define UART_PINS (GPIO_TX | GPIO_RX)
#define RX_CAP 16384u
#define U0_TRX (*(volatile uint8_t *)0x10000000u)
#define U0_LSR (*(volatile uint8_t *)0x10000005u)

// The receive routine returns on a short quiet window; only inspect the trailing line.
wifi_status_t wifi_text_terminal(const uint8_t *p, uint32_t n) {
    if (n < 2u || p[n-2] != '\r' || p[n-1] != '\n') return WIFI_TIMEOUT;
    // Skip empty CRLF pairs, but never treat an unfinished line as a terminal.
    while (n >= 2u && p[n-2] == '\r' && p[n-1] == '\n') n -= 2u;
    if (n >= 2u && p[n-2] == 'O' && p[n-1] == 'K' && (n == 2u || p[n-3] == '\n')) return WIFI_OK;
    if (n >= 4u && p[n-4] == 'F' && p[n-3] == 'A' && p[n-2] == 'I' && p[n-1] == 'L' && (n == 4u || p[n-5] == '\n')) return WIFI_AT_ERROR;
    if (n >= 5u && p[n-5] == 'E' && p[n-4] == 'R' && p[n-3] == 'R' && p[n-2] == 'O' && p[n-1] == 'R' && (n == 5u || p[n-6] == '\n')) return WIFI_AT_ERROR;
    return WIFI_TIMEOUT;
}

#ifndef WIFI_HOST_TEST
static uint8_t captured[RX_CAP];
static volatile uint32_t soft_ticks = (MTIME_HZ + WIFI_BAUD / 2u) / WIFI_BAUD;
void wifi_init(void) {
    U1_LCR = 0u;
    GPIO_DIR &= ~UART_PINS;
    GPIO_OUT |= GPIO_TX;
    GPIO_MUX &= ~UART_PINS;
    GPIO_FUNC &= ~UART_PINS;
    GPIO_DIR |= GPIO_TX;
    timer_delay_ms(20u);
}

/* RV32E / ILP32E: receive all bytes inside one compact assembly hot loop.
 * Result low16=remaining, high16=status (0 full, 1 idle/deadline,
 * 2 false start, 3 bad stop). No text inspection in the hot loop.
 * MTIME deadlines are wrap-safe (<2^31 ticks). No calls or stack accesses
 * between frames; only one buffer store per accepted byte. */
extern uint32_t wifi_rx_burst(uint8_t *dst, uint32_t n, uint32_t ticks, uint32_t deadline);
__asm__(
    ".pushsection .text.wifi_rx_burst,\"ax\",@progbits\n"
    ".balign 32\n"
    ".globl wifi_rx_burst\n"
    ".type wifi_rx_burst,@function\n"
    "wifi_rx_burst:\n"
    "addi sp,sp,-12\n"
    "sw ra,8(sp)\n"
    "sw s0,0(sp)\n"
    "sw s1,4(sp)\n"
    "mv s0,a3\n"                     /* absolute transaction deadline */
    "lui ra,0xc8\n"                 /* 819200 MTIME ticks = 32.768 ms */
    "lui a4,0x02000\n"               /* mtime */
    "lui a5,0x10100\n"               /* GPIO0 PADIN at +4 */
    "beqz a1,.Lburst_done\n"
    /* Require idle high once. Subsequent valid stop samples establish high. */
    ".Lburst_idle:\n"
    "lw t0,0(a4)\n"
    "sub t0,t0,a3\n"
    "bge t0,zero,.Lburst_timeout\n"
    "lw t0,4(a5)\n"
    "slli t0,t0,5\n"
    "bge t0,zero,.Lburst_idle\n"
    ".balign 8\n"
    ".Lburst_start:\n"
    "lw t0,0(a4)\n"
    "sub t0,t0,a3\n"
    "bge t0,zero,.Lburst_timeout\n"
    "lw t0,4(a5)\n"
    "slli t0,t0,5\n"
    "blt t0,zero,.Lburst_start\n"
    "lw t1,0(a4)\n"                /* timestamp detected start */
    /* Earlier 1/4-bit default compensates polling/MMIO and leaves stop-bit margin. */
#if !WIFI_RX_EARLY
    "srli t0,a2,3\n"
    "add t1,t1,t0\n"
#endif
    "srli t0,a2,2\n"
    "add t1,t1,t0\n"
    ".balign 8\n"
    ".Lburst_wait_start:\n"
    "lw t0,0(a4)\n"
    "sub t0,t0,t1\n"
    "blt t0,zero,.Lburst_wait_start\n"
    "lw t0,4(a5)\n"
    "slli t0,t0,5\n"
    "blt t0,zero,.Lburst_false\n"
    "li t2,0\n"
    "li s1,8\n"
    ".balign 8\n"
    ".Lburst_bit:\n"
    "add t1,t1,a2\n"
    ".Lburst_wait_bit:\n"
    "lw t0,0(a4)\n"
    "sub t0,t0,t1\n"
    "blt t0,zero,.Lburst_wait_bit\n"
    "lw t0,4(a5)\n"
    "srli t0,t0,19\n"
    "andi t0,t0,128\n"
    "srli t2,t2,1\n"
    "or t2,t2,t0\n"
    "addi s1,s1,-1\n"
    "bnez s1,.Lburst_bit\n"
    "add t1,t1,a2\n"
    ".balign 8\n"
    ".Lburst_wait_stop:\n"
    "lw t0,0(a4)\n"
    "sub t0,t0,t1\n"
    "blt t0,zero,.Lburst_wait_stop\n"
    "lw t0,4(a5)\n"
    "slli t0,t0,5\n"
    "bge t0,zero,.Lburst_frame\n"
    "sb t2,0(a0)\n"
    "addi a0,a0,1\n"
    "addi a1,a1,-1\n"
    "add a3,t1,ra\n"              /* rolling idle deadline */
    "sub t0,t1,s0\n"
    "bge t0,zero,.Lburst_timeout\n" /* hard deadline, checked per byte */
    "bnez a1,.Lburst_start\n"      /* immediate next start; no C overhead */
    ".Lburst_done:\n"
    "li t2,0\n"
    "j .Lburst_ret\n"
    ".Lburst_timeout:\n"
    "li t2,1\n"
    "j .Lburst_ret\n"
    ".Lburst_false:\n"
    "li t2,2\n"
    "j .Lburst_ret\n"
    ".Lburst_frame:\n"
    "li t2,3\n"
    ".Lburst_ret:\n"
    "mv a0,a1\n"
    "slli t2,t2,16\n"
    "or a0,a0,t2\n"
    "lw s0,0(sp)\n"
    "lw s1,4(sp)\n"
    "lw ra,8(sp)\n"
    "addi sp,sp,12\n"
    "ret\n"
    ".size wifi_rx_burst,.-wifi_rx_burst\n"
    ".popsection\n"
);


static inline __attribute__((always_inline)) void wait_at(uint32_t deadline) {
    while ((int32_t)(mtime_read() - deadline) < 0) ;
}

/* Same GPIO waveform scheduling as the tested beacon. On the final byte
 * leave TX high at the stop bit and arm RX early; the stop bit remains high
 * throughout reception, so physically it is never truncated. */
static __attribute__((noinline, aligned(8))) void soft_write(uint8_t b, bool final_byte) {
    uint32_t ticks = soft_ticks, pins = GPIO_OUT & ~GPIO_TX;
    uint32_t frame = ((uint32_t)b << 1) | 0x200u;
    uint32_t next = mtime_read();
    for (uint32_t i = 0; i < 9u; ++i) {
        GPIO_OUT = pins | ((frame & 1u) ? GPIO_TX : 0u);
        frame >>= 1;
        next += ticks;
        wait_at(next);
    }
    GPIO_OUT = pins | GPIO_TX;
    wait_at(next + (final_byte ? ticks / 4u : ticks));
}
static __attribute__((noinline, aligned(8))) void send_at(const char *s) {
    while (*s) {
        soft_write((uint8_t)*s++, false);
        timer_delay_ticks(soft_ticks * 2u);
    }
    soft_write('\r', false);
    timer_delay_ticks(soft_ticks * 2u);
    soft_write('\n', true);
}

static void debug_char(uint8_t c) {
    uint32_t start = mtime_read();
    while (!(U0_LSR & 0x20u)) if (mtime_read() - start >= TICKS_PER_MS * 50u) return;
    U0_TRX = c;
}
static void debug_text(const char *s) { while (*s) debug_char((uint8_t)*s++); }
static void debug_uint(uint32_t v) {
    char buf[10]; uint32_t n = 0;
    do { uint32_t q = v / 10u; buf[n++] = (char)('0' + v - 10u*q); v = q; } while (v);
    while (n) debug_char((uint8_t)buf[--n]);
}
static void debug_result(wifi_status_t status, uint32_t raw, uint32_t n) {
    debug_text("[WIFI] status="); debug_uint(status);
    debug_text(" rx="); debug_uint(n); debug_text(" raw="); debug_uint(raw); debug_text("\r\n");
    if (status != WIFI_OK) {
        static const char hex[] = "0123456789ABCDEF";
        debug_text("[WIFI] tail HEX: ");
        for (uint32_t i = n > 48u ? n - 48u : 0u; i < n; ++i) {
            uint8_t b = captured[i]; debug_char(hex[b >> 4]); debug_char(hex[b & 15u]); debug_char(' ');
        }
        debug_text("\r\n");
    }
}

wifi_status_t wifi_at(const char *cmd, uint32_t timeout_ms, const uint8_t **response, uint32_t *length) {
    if (response) *response = captured;
    if (length) *length = 0;
    if (!cmd || !timeout_ms || timeout_ms > MAX_WAIT_MS) return WIFI_PROTOCOL;
    uint32_t n = 0, raw = 1u, deadline;
    wifi_status_t status = WIFI_TIMEOUT;
    send_at(cmd);
    deadline = mtime_read() + timeout_ms * TICKS_PER_MS;
    do {
        uint32_t cap = RX_CAP - n;
        uint32_t r = wifi_rx_burst(captured + n, cap, soft_ticks, deadline);
        n += cap - (r & 0xFFFFu); raw = r >> 16;
        if (raw == 2u || raw == 3u) { status = WIFI_FRAMING; break; }
        status = wifi_text_terminal(captured, n);
        if (status != WIFI_TIMEOUT) break;
        if (n == RX_CAP) { status = WIFI_OVERFLOW; break; }
        // Incomplete response: re-arm immediately, with the same overall deadline.
        // No console/LCD output while any data may still be in flight.
    } while ((int32_t)(mtime_read() - deadline) < 0);
    if (length) *length = n;
    debug_result(status, raw, n);
    return status;
}

wifi_status_t wifi_prepare(void) {
    wifi_init();
    debug_text("[WIFI] boot baud="); debug_uint(WIFI_BAUD); debug_text(" phase="); debug_text(WIFI_RX_EARLY ? "1/4\r\n" : "3/8\r\n");
    // Echo may already be in flight during TX; discard the initial ATE0 reply only.
    send_at("ATE0");
    timer_delay_ms(500u);
    debug_text("[WIFI] AT handshake\r\n");
    wifi_status_t status = wifi_at("AT", 1200u, 0, 0);
    if (status != WIFI_OK) {
        timer_delay_ms(150u);
        debug_text("[WIFI] AT retry\r\n");
        status = wifi_at("AT", 1200u, 0, 0);
    }
    if (status != WIFI_OK) return status;
    const uint8_t *p; uint32_t n;
    debug_text("[WIFI] CWMODE query\r\n");
    status = wifi_at("AT+CWMODE?", 1200u, &p, &n);
    if (status != WIFI_OK) return status;
    for (uint32_t i = 0; i + 9u <= n; ++i) {
        if (p[i] != '+' || p[i+1] != 'C' || p[i+2] != 'W' || p[i+3] != 'M' || p[i+4] != 'O' || p[i+5] != 'D' || p[i+6] != 'E' || p[i+7] != ':') continue;
        // Preserve existing Station/AP configuration; enable Station only if absent.
        if (p[i+8] == '1' || p[i+8] == '3') return WIFI_OK;
        if (p[i+8] == '2') {
            debug_text("[WIFI] enable STA\r\n");
            status = wifi_at("AT+CWMODE_CUR=3", 2000u, 0, 0);
            return status == WIFI_OK ? WIFI_OK : status;
        }
    }
    return WIFI_PROTOCOL;
}
#endif

// All parsing/sorting happens only after the terminal line has arrived.
static bool take(const uint8_t **p, const uint8_t *end, uint8_t c) {
    if (*p == end || **p != c) return false;
    ++*p; return true;
}

static bool number(const uint8_t **p, const uint8_t *end, int32_t *v) {
    bool neg = take(p, end, '-');
    uint32_t n = 0, digits = 0;
    while (*p < end && **p >= '0' && **p <= '9') {
        if (++digits > 5u) return false;
        n = (n << 3) + (n << 1) + (uint32_t)(*(*p)++ - '0');
    }
    if (!digits) return false;
    *v = neg ? -(int32_t)n : (int32_t)n;
    return true;
}

// AT quoted fields escape backslash, quote and comma. Preserve raw UTF-8 bytes.
static bool quoted(const uint8_t **p, const uint8_t *end, char *s, uint32_t cap) {
    if (!take(p, end, '"')) return false;
    uint32_t n = 0;
    while (*p < end) {
        uint8_t c = *(*p)++;
        if (c == '"') { s[n] = 0; return true; }
        if (c == '\\') {
            if (*p == end) return false;
            c = *(*p)++;
        }
        if (!c || n + 1u >= cap) return false;
        s[n++] = (char)c;
    }
    return false;
}

static int32_t hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_ap(const uint8_t *p, const uint8_t *end, wifi_ap_t *ap) {
    int32_t auth, rssi, ch, unused;
    char mac[18];
    if (!number(&p, end, &auth) || auth < 0 || auth > 255 ||
        !take(&p, end, ',') || !quoted(&p, end, ap->ssid, sizeof(ap->ssid)) ||
        !take(&p, end, ',') || !number(&p, end, &rssi) || rssi < -127 || rssi > 0 ||
        !take(&p, end, ',') || !quoted(&p, end, mac, sizeof(mac)) ||
        !take(&p, end, ',') || !number(&p, end, &ch) || ch < 1 || ch > 14) return false;
    // Old ESP AT returns two optional RF calibration fields.
    if (take(&p, end, ',')) {
        if (!number(&p, end, &unused) || !take(&p, end, ',') || !number(&p, end, &unused)) return false;
    }
    if (!take(&p, end, ')') || p != end) return false;
    for (uint32_t i = 0; i < 6u; ++i) {
        uint32_t j = (i << 1) + i;
        if (!mac[j] || !mac[j+1]) return false;
        int32_t a = hex_digit(mac[j]), b = hex_digit(mac[j+1]);
        if (a < 0 || b < 0 || mac[j+2] != (i == 5u ? '\0' : ':')) return false;
        ap->bssid[i] = (uint8_t)((a << 4) | b);
    }
    ap->auth = (uint8_t)auth; ap->rssi = (int8_t)rssi; ap->channel = (uint8_t)ch;
    return true;
}

void wifi_parse_scan(const uint8_t *data, uint32_t length, wifi_scan_result_t *result) {
    static const uint8_t prefix[] = "+CWLAP:(";
    result->count = result->total = result->invalid = 0;
    uint32_t i = 0;
    while (i < length) {
        uint32_t first = i;
        while (i < length && data[i] != '\n') ++i;
        if (i == length) break; // Truncated final line is not a result.
        uint32_t end = i++;
        if (end > first && data[end-1] == '\r') --end;
        if (end - first < sizeof(prefix) - 1u) continue;
        uint32_t j = 0;
        while (j < sizeof(prefix) - 1u && data[first+j] == prefix[j]) ++j;
        if (j != sizeof(prefix) - 1u) continue;
        wifi_ap_t ap = {0};
        if (!parse_ap(data + first + j, data + end, &ap)) { ++result->invalid; continue; }
        ++result->total;
        // Stable strongest-first insertion; retain only the strongest 64 APs.
        uint32_t pos = result->count;
        if (pos == WIFI_SCAN_MAX) {
            if (ap.rssi <= result->ap[pos-1].rssi) continue;
            --pos;
        } else ++result->count;
        while (pos && ap.rssi > result->ap[pos-1].rssi) {
            result->ap[pos] = result->ap[pos-1]; --pos;
        }
        result->ap[pos] = ap;
    }
}

#ifndef WIFI_HOST_TEST
wifi_status_t wifi_scan(wifi_scan_result_t *result) {
    if (!result) return WIFI_PROTOCOL;
    const uint8_t *data; uint32_t length;
    debug_text("[WIFI] CWLAP scan\r\n");
    wifi_status_t status = wifi_at("AT+CWLAP", 15000u, &data, &length);
    wifi_parse_scan(data, length, result);
    // Keep complete rows for diagnostics; the UI labels any incomplete scan.
    if (status == WIFI_OK && result->invalid) return WIFI_PROTOCOL;
    return status;
}
#endif
