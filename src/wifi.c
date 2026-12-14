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
 * Result low16=count, high16=status (0 full, 1 timeout, 2 false start,
 * 3 bad stop, 4 OK, 5 ERROR/FAIL). Stop at the first frame error; never silently lose a byte.
 * MTIME deadlines are wrap-safe (<2^31 ticks). No calls or stack accesses
 * between frames; only one buffer store per accepted byte. */
extern uint32_t wifi_rx_text(uint8_t *dst, uint32_t n, uint32_t ticks, uint32_t deadline);
__asm__(
    ".pushsection .text.wifi_rx_text,\"ax\",@progbits\n"
    ".balign 8\n"
    ".globl wifi_rx_text\n"
    ".type wifi_rx_text,@function\n"
    "wifi_rx_text:\n"
    "addi sp,sp,-12\n"
    "sw ra,8(sp)\n"
    "li ra,0\n"
    "sw s0,0(sp)\n"
    "sw s1,4(sp)\n"
    "mv s0,a0\n"                     /* original dst */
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
    /* Sample at 3/8 bit after observed edge, compensating positive
       polling/MMIO latency, and giving more margin after the stop bit. */
    "srli t0,a2,3\n"
    "add t1,t1,t0\n"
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
    "slli ra,ra,8\n"
    "or ra,ra,t2\n"              /* rolling last four bytes */
    "li t0,10\n"
    "beq t2,t0,.Lburst_line\n"
    ".Lburst_continue:\n"
    "bnez a1,.Lburst_start\n"      /* immediate next start; no C overhead */
    ".Lburst_done:\n"
    "li t2,0\n"
    "j .Lburst_ret\n"
    /* Cold terminal check only at LF; scan rows end in ')', not K/L/R. */
    ".Lburst_line:\n"
    "srli t0,ra,16\n"
    "andi t0,t0,255\n"
    "li t1,41\n"
    "beq t0,t1,.Lburst_continue\n"
    "li t0,0x4f4b0d0a\n"
    "beq ra,t0,.Lburst_okline\n"
    "li t0,0x494c0d0a\n"
    "beq ra,t0,.Lburst_failline\n"
    "li t0,0x4f520d0a\n"
    "bne ra,t0,.Lburst_continue\n"
    /* ERROR\r\n: first three letters then boundary. */
    "sub t0,a0,s0\n"
    "li t1,7\n"
    "bltu t0,t1,.Lburst_continue\n"
    "lbu t0,-7(a0)\n"
    "li t1,69\n"
    "bne t0,t1,.Lburst_continue\n"
    "lbu t0,-6(a0)\n"
    "li t1,82\n"
    "bne t0,t1,.Lburst_continue\n"
    "lbu t0,-5(a0)\n"
    "bne t0,t1,.Lburst_continue\n"
    "addi t1,a0,-7\n"
    "li t2,5\n"
    "j .Lburst_boundary\n"
    ".Lburst_failline:\n"
    "sub t0,a0,s0\n"
    "li t1,6\n"
    "bltu t0,t1,.Lburst_continue\n"
    "lbu t0,-6(a0)\n"
    "li t1,70\n"
    "bne t0,t1,.Lburst_continue\n"
    "lbu t0,-5(a0)\n"
    "li t1,65\n"
    "bne t0,t1,.Lburst_continue\n"
    "addi t1,a0,-6\n"
    "li t2,5\n"
    "j .Lburst_boundary\n"
    ".Lburst_okline:\n"
    "addi t1,a0,-4\n"
    "li t2,4\n"
    ".Lburst_boundary:\n"
    "beq t1,s0,.Lburst_ret\n"
    "bltu t1,s0,.Lburst_continue\n"
    "lbu t0,-1(t1)\n"
    "li t1,10\n"
    "beq t0,t1,.Lburst_ret\n"
    "j .Lburst_continue\n"
    ".Lburst_timeout:\n"
    "li t2,1\n"
    "j .Lburst_ret\n"
    ".Lburst_false:\n"
    "li t2,2\n"
    "j .Lburst_ret\n"
    ".Lburst_frame:\n"
    "li t2,3\n"
    ".Lburst_ret:\n"
    "sub a0,a0,s0\n"
    "slli t2,t2,16\n"
    "or a0,a0,t2\n"
    "lw s0,0(sp)\n"
    "lw s1,4(sp)\n"
    "lw ra,8(sp)\n"
    "addi sp,sp,12\n"
    "ret\n"
    ".size wifi_rx_text,.-wifi_rx_text\n"
    ".popsection\n"
);


static inline __attribute__((always_inline)) void wait_at(uint32_t deadline) {
    while ((int32_t)(mtime_read() - deadline) < 0) ;
}

/* Same GPIO waveform scheduling as the tested beacon. On the final byte
 * leave TX high at the stop bit and arm RX early; the stop bit remains high
 * throughout reception, so physically it is never truncated. */
static void soft_write(uint8_t b, bool final_byte) {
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
static void send_at(const char *s) {
    while (*s) {
        soft_write((uint8_t)*s++, false);
        timer_delay_ticks(soft_ticks * 2u);
    }
    soft_write('\r', false);
    timer_delay_ticks(soft_ticks * 2u);
    soft_write('\n', true);
}

wifi_status_t wifi_at(const char *cmd, uint32_t timeout_ms, const uint8_t **response, uint32_t *length) {
    if (response) *response = captured;
    if (length) *length = 0;
    if (!cmd || !timeout_ms || timeout_ms > MAX_WAIT_MS) return WIFI_PROTOCOL;
    // Keep command/receive handoff free from LCD, keys, printf and parsing.
    send_at(cmd);
    uint32_t r = wifi_rx_text(captured, RX_CAP, soft_ticks, mtime_read() + timeout_ms * TICKS_PER_MS);
    if (length) *length = r & 0xFFFFu;
    switch (r >> 16) {
        case 4: return WIFI_OK;
        case 5: return WIFI_AT_ERROR;
        case 1: return WIFI_TIMEOUT;
        case 2: case 3: return WIFI_FRAMING;
        default: return WIFI_OVERFLOW;
    }
}

wifi_status_t wifi_prepare(void) {
    wifi_init();
    // Echo may already be in flight during TX; discard the initial ATE0 reply only.
    send_at("ATE0");
    timer_delay_ms(300u);
    wifi_status_t status = wifi_at("AT", 1200u, 0, 0);
    if (status != WIFI_OK) {
        timer_delay_ms(100u);
        status = wifi_at("AT", 1200u, 0, 0);
    }
    if (status != WIFI_OK) return status;
    const uint8_t *p; uint32_t n;
    status = wifi_at("AT+CWMODE?", 1200u, &p, &n);
    if (status != WIFI_OK) return status;
    for (uint32_t i = 0; i + 9u <= n; ++i) {
        if (p[i] != '+' || p[i+1] != 'C' || p[i+2] != 'W' || p[i+3] != 'M' || p[i+4] != 'O' || p[i+5] != 'D' || p[i+6] != 'E' || p[i+7] != ':') continue;
        // Preserve existing Station/AP configuration; enable Station only if absent.
        if (p[i+8] == '1' || p[i+8] == '3') return WIFI_OK;
        if (p[i+8] == '2') {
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
    wifi_status_t status = wifi_at("AT+CWLAP", 15000u, &data, &length);
    wifi_parse_scan(data, length, result);
    // Keep complete rows for diagnostics; the UI labels any incomplete scan.
    if (status == WIFI_OK && result->invalid) return WIFI_PROTOCOL;
    return status;
}
#endif
