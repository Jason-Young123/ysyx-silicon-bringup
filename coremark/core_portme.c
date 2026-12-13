/* YSYX bare-metal port; menu mode uses explicit cancellation checkpoints. */
#include "coremark.h"
#include "coremark_run.h"
#include "coremark_cancel.h"
#include "timer.h"
#include "ecos/bsp/console.h"
#include <stdarg.h>

volatile ee_s32 seed1_volatile, seed2_volatile, seed3_volatile;
volatile ee_s32 seed4_volatile, seed5_volatile;
ee_u32 default_num_contexts = 1;

static uint64_t start_ticks, stop_ticks;
static coremark_result_t result;

/* A benchmark can be safely discarded: all algorithm memory is static and
 * coremark_main reinitializes it on each invocation. No locks or peripherals
 * are touched inside the calculation. Restore RV32E callee-saved registers,
 * caller stack and return address; never return into a partially run kernel. */
static bool cancel_armed;
#ifdef COREMARK_HOST_TEST
#include <setjmp.h>
static jmp_buf cancel_context;
#define cancel_save() setjmp(cancel_context)
#define cancel_restore() longjmp(cancel_context, 1)
#else
static uint32_t cancel_context[4];
static __attribute__((naked, noipa, returns_twice)) int save_context(uint32_t *ctx __attribute__((unused))) {
    __asm__ volatile("sw ra,0(a0)\n sw sp,4(a0)\n sw s0,8(a0)\n sw s1,12(a0)\n li a0,0\n ret");
}
static __attribute__((naked, noipa, noreturn)) void restore_context(uint32_t *ctx __attribute__((unused))) {
    __asm__ volatile("lw ra,0(a0)\n lw sp,4(a0)\n lw s0,8(a0)\n lw s1,12(a0)\n li a0,1\n ret");
}
#define cancel_save() save_context(cancel_context)
#define cancel_restore() restore_context(cancel_context)
#endif

void coremark_cancel_now(void) {
    if (cancel_armed) cancel_restore();
}


#ifdef COREMARK_HOST_TEST
extern uint64_t coremark_host_ticks(void);
static uint64_t read_ticks(void) { return coremark_host_ticks(); }
#else
/* High-low-high avoids tearing on a 32-bit bus. Only used at timing boundaries. */
static uint64_t read_ticks(void) {
    volatile const uint32_t *mtime = (volatile const uint32_t *)MTIME_ADDR;
    uint32_t hi1, lo, hi2;
    do {
        hi1 = mtime[1];
        lo = mtime[0];
        hi2 = mtime[1];
    } while (hi1 != hi2);
    return ((uint64_t)hi2 << 32) | lo;
}
#endif

void start_time(void) { coremark_cancel_poll(); start_ticks = read_ticks(); }
void stop_time(void) { stop_ticks = read_ticks(); coremark_cancel_poll(); }

CORE_TICKS get_time(void) {
    result.raw_ticks = stop_ticks - start_ticks;
    uint64_t ms = result.raw_ticks / TICKS_PER_MS;
    return ms > UINT32_MAX ? UINT32_MAX : (CORE_TICKS)ms;
}

secs_ret time_in_secs(CORE_TICKS ticks) { return (secs_ret)ticks / 1000.0; }

void portable_init(core_portable *p, int *argc, char *argv[]) {
    (void)argc;
    (void)argv;
    p->portable_id = 1;
}

void portable_fini(core_portable *p) { p->portable_id = 0; }

/* No libc printf, malloc or floating-point formatting library required.
 * All report handling takes place outside the official timed region. */
static bool equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

typedef struct {
    char bytes[160];
    unsigned used, total;
} output_t;

static void flush(output_t *out) {
    if (out->used) {
        (void)bsp_console_write(out->bytes, out->used);
        out->used = 0;
    }
}

static void put(output_t *out, char ch) {
    if (out->used == sizeof(out->bytes)) flush(out);
    out->bytes[out->used++] = ch;
    ++out->total;
}

static void puts_out(output_t *out, const char *s) {
    while (*s) put(out, *s++);
}

static void number(output_t *out, uint32_t value, unsigned base, unsigned width, char pad) {
    char rev[32];
    unsigned n = 0;
    do {
        unsigned digit = value % base;
        rev[n++] = "0123456789abcdef"[digit];
        value /= base;
    } while (value);
    while (width > n) { put(out, pad); --width; }
    while (n) put(out, rev[--n]);
}

static void decimal(output_t *out, double value) {
    if (value < 0.0) { put(out, '-'); value = -value; }
    if (value >= 4294967296.0) { puts_out(out, "overflow"); return; }
    uint32_t whole = (uint32_t)value;
    uint32_t fraction = (uint32_t)((value - (double)whole) * 1000000.0 + 0.5);
    if (fraction == 1000000u) {
        if (whole == UINT32_MAX) { puts_out(out, "overflow"); return; }
        ++whole;
        fraction = 0;
    }
    number(out, whole, 10, 0, ' ');
    put(out, '.');
    number(out, fraction, 10, 6, '0');
}

int ee_printf(const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    if (equal(format, "CoreMark 1.0 : %f / %s %s")) format = "Menu CoreMark (polled) : %f / %s %s";
    /* Capture actual official report fields without modifying core_main.c. */
    va_list report;
    va_copy(report, ap);
    if (equal(format, "Iterations       : %lu\n")) result.iterations = (uint32_t)va_arg(report, unsigned long);
    else if (equal(format, "seedcrc          : 0x%04x\n")) result.seed_crc = (uint16_t)va_arg(report, unsigned int);
    else if (equal(format, "[%d]crclist       : 0x%04x\n")) { (void)va_arg(report, int); result.list_crc = (uint16_t)va_arg(report, unsigned int); }
    else if (equal(format, "[%d]crcmatrix     : 0x%04x\n")) { (void)va_arg(report, int); result.matrix_crc = (uint16_t)va_arg(report, unsigned int); }
    else if (equal(format, "[%d]crcstate      : 0x%04x\n")) { (void)va_arg(report, int); result.state_crc = (uint16_t)va_arg(report, unsigned int); }
    else if (equal(format, "[%d]crcfinal      : 0x%04x\n")) { (void)va_arg(report, int); result.final_crc = (uint16_t)va_arg(report, unsigned int); }
    else if (equal(format, "Correct operation validated. See README.md for run and reporting rules.\n")) result.verified = true;
    va_end(report);

    output_t out = {{0}, 0, 0};
    while (*format) {
        char c = *format++;
        if (c != '%') { put(&out, c); continue; }
        char pad = ' ';
        unsigned width = 0;
        bool wide = false;
        if (*format == '0') { pad = '0'; ++format; }
        while (*format >= '0' && *format <= '9') width = width * 10u + (unsigned)(*format++ - '0');
        if (*format == 'l') { wide = true; ++format; }
        c = *format;
        if (!c) break;
        ++format;
        switch (c) {
        case 's': puts_out(&out, va_arg(ap, const char *)); break;
        case 'c': put(&out, (char)va_arg(ap, int)); break;
        case 'd': {
            int32_t v = wide ? (int32_t)va_arg(ap, long) : va_arg(ap, int);
            uint32_t mag = (uint32_t)v;
            if (v < 0) { put(&out, '-'); mag = 0u - mag; }
            number(&out, mag, 10, width, pad);
            break;
        }
        case 'u': case 'x': {
            uint32_t v = wide ? (uint32_t)va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
            number(&out, v, c == 'x' ? 16u : 10u, width, pad);
            break;
        }
        case 'f': decimal(&out, va_arg(ap, double)); break;
        case '%': put(&out, '%'); break;
        default: put(&out, '%'); put(&out, c); break;
        }
    }
    va_end(ap);
    flush(&out);
    return (int)out.total;
}

coremark_result_t coremark_measure(bool validation) {
    result = (coremark_result_t){0};
    seed1_volatile = validation ? 0x3415 : 0;
    seed2_volatile = seed1_volatile;
    seed3_volatile = 0x66;
    seed4_volatile = 0; /* official automatic iteration sizing */
    seed5_volatile = 0; /* all algorithms */

    char arg0[] = "coremark";
    char *argv[] = {arg0, NULL};
    if (cancel_save()) {
        cancel_armed = false;
        result = (coremark_result_t){0};
        result.manually_terminated = true;
        return result;
    }
    cancel_armed = true;
    coremark_cancel_poll();
    (void)coremark_main(1, argv);
    coremark_cancel_poll();
    cancel_armed = false;

    /* Fail closed if the official report or timing/seed metadata is missing. */
    result.verified = result.verified && result.iterations != 0u &&
        result.raw_ticks >= (uint64_t)MTIME_HZ * 10u &&
        result.raw_ticks / TICKS_PER_MS <= UINT32_MAX &&
        result.seed_crc == (validation ? 0x18f2u : 0xe9f5u);
    return result;
}
