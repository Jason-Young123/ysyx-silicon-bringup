#include "coremark_run.h"
#include "coremark.h"
#include "timer.h"
#include "ui.h"
#include "key.h"
#include "coremark_cancel.h"

/* Clock measured on the actual board; independent of SDK CONFIG_CPU_FREQ_MHZ. */
#ifndef COREMARK_CPU_MHZ
#define COREMARK_CPU_MHZ 25u
#endif

static bool screen_ok;

static void line(uint32_t y, const char *text, uint16_t fg, uint16_t bg) {
    if (screen_ok) screen_ok = ui_text(4u, y, 120u, text, fg, bg, true);
}

static void running(const char *phase) {
    if (!screen_ok) return;
    screen_ok = lcd_clear(UI_BG);
    line(4, "COREMARK 1.0", UI_TEXT, UI_BG);
    if (screen_ok) screen_ok = ui_fill(8, 26, 112, 69, UI_PANEL);
    if (screen_ok) screen_ok = ui_text(8u, 35u, 112u, phase, UI_ACCENT, UI_PANEL, true);
    if (screen_ok) screen_ok = ui_text(8u, 51u, 112u, "RUNNING", UI_TEXT, UI_PANEL, true);
    if (screen_ok) screen_ok = ui_text(8u, 70u, 112u, "AUTO ITERATIONS", UI_MUTED, UI_PANEL, true);
    line(106, "ANY KEY STOP", UI_MUTED, UI_BG);
}

static char *append(char *dst, const char *text) {
    while (*text) *dst++ = *text++;
    *dst = '\0';
    return dst;
}

static char *append_uint(char *dst, uint32_t value, unsigned min_digits) {
    char rev[10];
    unsigned n = 0;
    do { rev[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (min_digits > n) { *dst++ = '0'; --min_digits; }
    while (n) *dst++ = rev[--n];
    *dst = '\0';
    return dst;
}

static void metric(uint32_t y, const char *label, uint32_t scaled, uint32_t scale, unsigned decimals, const char *suffix) {
    char text[32];
    char *p = append(text, label);
    p = append_uint(p, scaled / scale, 1);
    if (decimals) {
        *p++ = '.';
        p = append_uint(p, scaled % scale, decimals);
    }
    append(p, suffix);
    line(y, text, UI_TEXT, UI_BG);
}

static void results_screen(const coremark_result_t *perf, const coremark_result_t *valid) {
    bool passed = perf->verified && valid->verified;
    if (screen_ok) screen_ok = lcd_clear(UI_BG);
    line(3, "COREMARK 1.0", UI_ACCENT, UI_BG);
    line(16, passed ? "SCORE POLLED" : "INVALID SCORE", passed ? UI_MUTED : UI_ALERT, UI_BG);

    if (passed) {
        /* Exact raw-tick fixed-point result; 64-bit math outside timed region. */
        uint32_t score100 = (uint32_t)((uint64_t)perf->iterations * MTIME_HZ * 100u / perf->raw_ticks);
        uint32_t per_mhz1000 = (uint32_t)((uint64_t)perf->iterations * MTIME_HZ / COREMARK_CPU_MHZ * 1000u / perf->raw_ticks);
        metric(29, "", score100, 100, 2, "");
        metric(43, "CM/MHz ", per_mhz1000, 1000, 3, "");
        ee_printf("Exact score x100: %u; CoreMark/MHz x1000: %u (CPU %u MHz)\n", score100, per_mhz1000, (unsigned)COREMARK_CPU_MHZ);
    } else {
        line(29, "CHECK UART LOG", UI_ALERT, UI_BG);
        line(43, "NOT A VALID SCORE", UI_ALERT, UI_BG);
    }

    metric(57, "ITER ", perf->iterations, 1, 0, "");
    metric(69, "PERF ", (uint32_t)(perf->raw_ticks / (MTIME_HZ / 100u)), 100, 2, " S");
    metric(81, "VALID ", (uint32_t)(valid->raw_ticks / (MTIME_HZ / 100u)), 100, 2, " S");
    line(95, perf->verified ? "PERF CRC PASS" : "PERF INVALID", perf->verified ? UI_ACCENT : UI_ALERT, UI_BG);
    line(107, valid->verified ? "VALID CRC PASS" : "VALID INVALID", valid->verified ? UI_ACCENT : UI_ALERT, UI_BG);
    line(118, "K0 REPLAY K1 MENU", UI_MUTED, UI_BG);
}

void coremark_run(void) {
#ifndef COREMARK_HOST_TEST
    key_init();
#endif
    screen_ok = lcd_init();
    ee_printf("\nYSYX Menu CoreMark (polled) - RV32E single context\nTimer: %u Hz; CPU: %u MHz; Total data: 2000 B\n", (unsigned)MTIME_HZ, (unsigned)COREMARK_CPU_MHZ);
    running("PERFORMANCE");
    coremark_result_t perf = coremark_measure(false);
    if (perf.manually_terminated || coremark_keys()) goto terminated;
    running("VALIDATION");
    coremark_result_t valid = coremark_measure(true);
    if (valid.manually_terminated || coremark_keys()) goto terminated;
    results_screen(&perf, &valid);
    ee_printf("Combined validation: %s\n", perf.verified && valid.verified ? "PASS" : "FAIL");
    return;

terminated:
    ee_printf("Manually Terminated - benchmark discarded\n");
    if (screen_ok) screen_ok = lcd_clear(UI_BG);
    if (screen_ok) screen_ok = ui_fill(4u, 37u, 120u, 51u, UI_PANEL);
    if (screen_ok) screen_ok = ui_fill(4u, 37u, 120u, 2u, UI_ALERT);
    line(43, "MANUALLY TERMINATED", UI_ALERT, UI_PANEL);
    line(57, "NO RESULT", UI_TEXT, UI_PANEL);
    line(72, "K0 REPLAY K1 MENU", UI_MUTED, UI_PANEL);
}
