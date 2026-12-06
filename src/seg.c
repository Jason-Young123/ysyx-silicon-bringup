#include "seg.h"

#define SEG_DIR             (*(volatile uint32_t *)0x10101000u)
#define SEG_OUT             (*(volatile uint32_t *)0x10101008u)
#define SEG_FUNC            (*(volatile uint32_t *)0x1010101Cu)
#define SEG_PIN_MASK        0x600u
#define SEG_CMD_SYSTEM      0x48u
#define SEG_ADDR_FIRST      0x68u //最高位数码管地址
#define SEG_ADDR_LAST       0x6Eu //最低位数码管地址
#define SEG_DEFAULT_BRIGHTNESS 5u

/* At 25 MHz, measured ~4 ticks per addi/bnez iteration.
 * 20 iterations = ~80 ticks = ~3.2 us, plus entry/cache-miss overhead.
 * Verify actual bus timing on silicon before reducing this count.
 */
#ifndef SEG_HALF_PERIOD_LOOPS
#define SEG_HALF_PERIOD_LOOPS 20
#endif
#define SEG_STR_(x) #x
#define SEG_STR(x) SEG_STR_(x)
#define SEG_WAIT_ASM                        \
    "li t2, " SEG_STR(SEG_HALF_PERIOD_LOOPS) "\n\t" \
    ".balign 8\n\t"                        \
    "1: addi t2, t2, -1\n\t"               \
    "bnez t2, 1b\n\t"




static const uint8_t seg_font[16] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
    0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71
};

/* Send count independent START/address/data/STOP transactions.
 * Packed data is little-endian in display order; count is 1 or 4.
 * GPIO1 pins 9/10 are open-drain: DIR=1 drives low, DIR=0 releases.
 * Preserve all other DIR bits from the initial snapshot.
 * ACK clock is generated, but ACK status is intentionally not checked.
 * RV32E: use only a0..a5 and t0..t2, no nested calls.
 */
static __attribute__((noinline, noclone, optimize("O2")))
void seg_tx(uint32_t address, uint32_t packed, uint32_t count) {
    register uint32_t addr __asm__("a0") = address;
    register uint32_t data __asm__("a1") = packed;
    register uint32_t left __asm__("a2") = count;

    __asm__ volatile(
        "lui a3, 0x10101\n\t"
        "lw a4, 0(a3)\n\t"
        "andi a4, a4, -1537\n\t"     // Clear SDA/SCL bits.

        "2:\n\t"                     // Each digit/system transaction.
        SEG_WAIT_ASM
        "ori t0, a4, 512\n\t"       // START: SDA low, SCL high.
        "sw t0, 0(a3)\n\t"
        SEG_WAIT_ASM
        "ori t0, t0, 1024\n\t"
        "sw t0, 0(a3)\n\t"          // SCL low.
        SEG_WAIT_ASM

        "slli a5, %[addr], 8\n\t"
        "andi t0, %[data], 255\n\t"
        "or a5, a5, t0\n\t"
        "not a5, a5\n\t"            // Invert logical bits for DIR.
        "li t1, 16\n\t"

        "3:\n\t"                     // Address and data, MSB first.
        "srli t0, a5, 6\n\t"        // Current bit15 -> GPIO bit9.
        "andi t0, t0, 512\n\t"
        "or t0, t0, a4\n\t"
        "ori t0, t0, 1024\n\t"
        "sw t0, 0(a3)\n\t"          // Set SDA while SCL is low.
        SEG_WAIT_ASM
        "xori t0, t0, 1024\n\t"
        "sw t0, 0(a3)\n\t"          // Release SCL (rising edge).
        SEG_WAIT_ASM
        "xori t0, t0, 1024\n\t"
        "sw t0, 0(a3)\n\t"          // Lower SCL, preserve SDA.
        "slli a5, a5, 1\n\t"
        "addi t1, t1, -1\n\t"
        "andi t2, t1, 7\n\t"
        "bnez t2, 3b\n\t"

        "ori t0, a4, 1024\n\t"      // ACK: release SDA.
        "sw t0, 0(a3)\n\t"
        SEG_WAIT_ASM
        "sw a4, 0(a3)\n\t"          // Ninth clock high.
        SEG_WAIT_ASM
        "sw t0, 0(a3)\n\t"          // Ninth clock low.
        "bnez t1, 3b\n\t"

        "ori t0, a4, 1536\n\t"      // STOP: both low.
        "sw t0, 0(a3)\n\t"
        SEG_WAIT_ASM
        "ori t0, a4, 512\n\t"
        "sw t0, 0(a3)\n\t"          // Release SCL.
        SEG_WAIT_ASM
        "sw a4, 0(a3)\n\t"          // Release SDA.
        SEG_WAIT_ASM

        "srli %[data], %[data], 8\n\t"
        "addi %[addr], %[addr], 2\n\t"
        "addi %[left], %[left], -1\n\t"
        "bnez %[left], 2b\n\t"
        : [addr] "+r"(addr), [data] "+r"(data), [left] "+r"(left)
        :
        : "a3", "a4", "a5", "t0", "t1", "t2", "memory"
    );
}

void seg_init(void) {
    SEG_DIR &= ~SEG_PIN_MASK;   // Release both pins before enabling GPIO.
    SEG_OUT &= ~SEG_PIN_MASK;   // Output latch permanently low.
    SEG_FUNC &= ~SEG_PIN_MASK;  // Select GPIO function.

    seg_tx(SEG_CMD_SYSTEM, 0u, 1u);
    seg_tx(SEG_ADDR_FIRST, 0u, 4u);
    seg_tx(SEG_CMD_SYSTEM, ((SEG_DEFAULT_BRIGHTNESS - 1u) << 4) | 1u, 1u);
}

void seg_set_brightness(uint32_t brightness) {
    if (brightness > 8u) return;
    uint32_t cmd = brightness ? ((brightness - 1u) << 4) | 1u : 0u;
    seg_tx(SEG_CMD_SYSTEM, cmd, 1u);
}

void seg_write_byte(uint32_t id, uint8_t raw) {
    if (id >= SEG_DIGIT_COUNT) return;
    seg_tx(SEG_ADDR_LAST - (id << 1), raw, 1u);
    //seg_tx(SEG_ADDR_FIRST + (id << 1), raw, 1u);
}

void seg_write_char(uint32_t id, char ch) {
    if (id >= SEG_DIGIT_COUNT) return;
    uint32_t digit = (uint32_t)(unsigned char)ch - '0';
    if (digit >= 10u) {
        digit = (uint32_t)(unsigned char)ch - 'A';
        digit = digit < 6u ? digit + 10u : 16u;
    }
    uint32_t raw = digit < 16u ? seg_font[digit] : 0u;
    seg_tx(SEG_ADDR_LAST - (id << 1), raw, 1u);
    //seg_tx(SEG_ADDR_FIRST + (id << 1), raw, 1u);
}

/* Decimal extraction: no division, multiplication, or libgcc calls.
 * Every taken loop iteration has only sub/addi/bgeu (12 bytes).
 */
static inline __attribute__((always_inline)) uint32_t seg_dec_digit(uint32_t *value, uint32_t place) {
    uint32_t v = *value, digit;
    __asm__ volatile(
        "li %[digit], 0\n\t"
        "bltu %[v], %[place], 2f\n\t"
        ".balign 8\n\t"
        "1: sub %[v], %[v], %[place]\n\t"
        "addi %[digit], %[digit], 1\n\t"
        "bgeu %[v], %[place], 1b\n\t"
        "2:\n\t"
        : [v] "+&r"(v), [digit] "=&r"(digit)
        : [place] "r"(place)
    );
    *value = v;
    return digit;
}


void seg_display_deci(uint16_t value) {
    uint32_t packed = 0u;
    if (value < 10000u) {
        uint32_t v = value;
        uint32_t d0 = seg_dec_digit(&v, 1000u);
        uint32_t d1 = seg_dec_digit(&v, 100u);
        uint32_t d2 = seg_dec_digit(&v, 10u);
        packed = (uint32_t)seg_font[d0]
               | ((uint32_t)seg_font[d1] << 8)
               | ((uint32_t)seg_font[d2] << 16)
               | ((uint32_t)seg_font[v] << 24);
    }
    seg_tx(SEG_ADDR_FIRST, packed, 4u);
}

void seg_display_hex(uint32_t value) {
    uint32_t packed = 0u;
    if (value <= 0xFFFFu) {
        packed = (uint32_t)seg_font[(value >> 12) & 15u]
               | ((uint32_t)seg_font[(value >> 8) & 15u] << 8)
               | ((uint32_t)seg_font[(value >> 4) & 15u] << 16)
               | ((uint32_t)seg_font[value & 15u] << 24);
    }
    seg_tx(SEG_ADDR_FIRST, packed, 4u);
}
