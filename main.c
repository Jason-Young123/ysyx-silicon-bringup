#include "led.h"
#include "seg.h"
#include "timer.h"
#include "ecos/bsp/console.h"
#include "ecos/log.h"
#include "test.h"
#include "app.h"

//#define CHECK(expr) ECOS_PANIC_ON_ERROR("", expr, #expr)

//#define LOG_TAG "MYTEST"


/*static void test_seg(void)
{
    seg_init();
    seg_set_brightness(0u);
    seg_set_display(SEG_DIGIT_1, '2');
    seg_set_display(SEG_DIGIT_2, '0');
    seg_set_display(SEG_DIGIT_3, '2');
    seg_set_display(SEG_DIGIT_4, '6');
    seg_set_brightness(5u);
    (void)ECOS_LOGI(LOG_TAG, "Seven-segment test: 2026");
}*/


/*
static void test_seg_timing(void)
{
    uint32_t t[5];

    CHECK(seg_init());

    t[0] = timer_get_ticks();
    CHECK(seg_set_display(SEG_DIGIT_1, '2'));
    t[1] = timer_get_ticks();

    CHECK(seg_set_display(SEG_DIGIT_2, '0'));
    t[2] = timer_get_ticks();

    CHECK(seg_set_display(SEG_DIGIT_3, '2'));
    t[3] = timer_get_ticks();

    CHECK(seg_set_display(SEG_DIGIT_4, '6'));
    t[4] = timer_get_ticks();

    for (uint32_t i = 0; i < 4u; ++i) {
        uint32_t dt = t[i + 1u] - t[i];
        (void)ECOS_LOGI(LOG_TAG, "DIG%u: %u ticks, %u us",
            (unsigned)(i + 1u), (unsigned)dt, (unsigned)(dt / 25u));
    }
}





#define MTIME_ADDR ((uintptr_t)0x02000000u)
#define READ_N     1000u
#define STORE_N    10000u
#define LOOP_N     100000u

static volatile uint32_t s_sink;

static inline __attribute__((always_inline)) uint32_t mtime_read_direct(void)
{
    return *(volatile const uint32_t *)MTIME_ADDR;
}

static void report(const char *name, uint32_t dt, uint32_t n)
{
    (void)ECOS_LOGI(LOG_TAG, "%s: %u ticks, %u us, N=%u",
        name, (unsigned)dt, (unsigned)(dt / 25u), (unsigned)n);
}

static void test_api_read(void)
{
    uint32_t sum = 0u;
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < READ_N; ++i)
        sum += timer_get_ticks();

    uint32_t dt = timer_get_ticks() - t0;
    s_sink = sum;
    report("API READ", dt, READ_N);
}

static void test_direct_read(void)
{
    uint32_t sum = 0u;
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < READ_N; ++i)
        sum += mtime_read_direct();

    uint32_t dt = timer_get_ticks() - t0;
    s_sink = sum;
    report("DIRECT READ", dt, READ_N);
}

static void test_volatile_store(void)
{
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < STORE_N; ++i)
        s_sink = i;

    uint32_t dt = timer_get_ticks() - t0;
    report("VOLATILE STORE", dt, STORE_N);
}

static void test_loop(void)
{
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < LOOP_N; ++i)
        __asm__ volatile("" ::: "memory");

    uint32_t dt = timer_get_ticks() - t0;
    report("EMPTY LOOP", dt, LOOP_N);
}


static __attribute__((noinline)) uint32_t test_empty_call(void)
{
    __asm__ volatile("" ::: "memory");
    return 1u;
}



static void test_function_call(void) {
    uint32_t sum = 0u;
    uint32_t t0 = timer_get_ticks();
    for (uint32_t i = 0u; i < 1000u; ++i)
        sum += test_empty_call();
    uint32_t dt = timer_get_ticks() - t0;
    s_sink = sum;
    report("EMPTY FUNCTION CALL", dt, 1000u);
}*/



#include <stdint.h>
#include "ecos/driver/qspi.h"
#include "ecos/log.h"
#include "timer.h"

#define FLASH_TEST_ADDR  0x00FFF000u
#define FLASH_MAP_BASE   0x30000000u
#define FLASH_QSPI       ECOS_QSPI_DEFAULT

#define FLASH_CHECK(expr) do { \
    int ret = (expr); \
    if (ret != 0) { \
        ECOS_LOGE("FLASH", "%s failed: %d", #expr, ret); \
        return; \
    } \
} while (0)

// Wait until Flash BUSY = 0, with a 1s timeout.
static int flash_wait_ready(void) {
    uint32_t start = mtime_read();
    uint8_t sr;

    do {
        sr = 0xFFu;
        int ret = ecos_qspi_read(FLASH_QSPI, 0x05, 8, 0, 0, 0, &sr, 1);
        if (ret != 0) return ret;
        if (!(sr & 0x01u)) return 0;
    } while (mtime_read() - start < 25000000u);

    return -1;
}

void test_flash(void) {
    const ecos_qspi_config_t cfg = { .clock_divider = 7u };
    const uint8_t tx[8] = {0x12, 0x34, 0x56, 0x78, 0xAB, 0xCD, 0xEF, 0x90};
    const volatile uint8_t *flash = (const volatile uint8_t *)FLASH_MAP_BASE;
    uint8_t id[3] = {0xAA, 0xBB, 0xCC}, rx[32] = {0}, sr = 0;

    ECOS_LOGI("FLASH", "========== FLASH TEST ==========");

    // 1. Initialize QSPI.
    FLASH_CHECK(ecos_qspi_init(FLASH_QSPI, &cfg));

    // 2. Read JEDEC ID.
    FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x9F, 8, 0, 0, 0, id, 3));
    ECOS_LOGI("FLASH", "JEDEC ID: %02X %02X %02X", id[0], id[1], id[2]);

    if (id[0] != 0xEF || id[1] != 0x40 || id[2] != 0x18) {
        ECOS_LOGE("FLASH", "Unexpected JEDEC ID, abort.");
        return;
    }

    // 3. Compare SPI read with memory-mapped Flash.
    FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x03, 8, 0, 24, 0, rx, 32));

    for (uint32_t i = 0; i < 32; ++i) {
        if (rx[i] != flash[i]) {
            ECOS_LOGE("FLASH", "Mapped Flash mismatch at byte %u", i);
            return;
        }
    }

    ECOS_LOGI("FLASH", "Boot Flash identification PASS");

    // 4. Ensure the entire last sector is unused.
    for (uint32_t off = 0; off < 4096u; off += sizeof(rx)) {
        for (uint32_t i = 0; i < sizeof(rx); ++i) rx[i] = 0;
        FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x03, 8, FLASH_TEST_ADDR + off, 24, 0, rx, sizeof(rx)));

        for (uint32_t i = 0; i < sizeof(rx); ++i) {
            if (rx[i] != 0xFFu) {
                ECOS_LOGE("FLASH", "Test sector is not blank, abort.");
                return;
            }
        }
    }

    ECOS_LOGI("FLASH", "Blank sector check PASS");

    // 5. Write Enable and check WEL.
    FLASH_CHECK(ecos_qspi_send_cmd(FLASH_QSPI, 0x06, 8, 0, 0));
    FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x05, 8, 0, 0, 0, &sr, 1));

    ECOS_LOGI("FLASH", "Status Register: 0x%02X", sr);

    if (!(sr & 0x02u)) {
        ECOS_LOGE("FLASH", "Write Enable failed.");
        return;
    }

    ECOS_LOGI("FLASH", "Write Enable PASS");

    // 6. Page Program.
    FLASH_CHECK(ecos_qspi_write(FLASH_QSPI, 0x02, 8, FLASH_TEST_ADDR, 24, tx, sizeof(tx)));
    FLASH_CHECK(flash_wait_ready());

    // 7. Read back and verify programmed data.
    for (uint32_t i = 0; i < sizeof(rx); ++i) rx[i] = 0;

    FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x03, 8, FLASH_TEST_ADDR, 24, 0, rx, sizeof(tx)));

    for (uint32_t i = 0; i < sizeof(tx); ++i) {
        ECOS_LOGI("FLASH", "[%u] TX=%02X RX=%02X", i, tx[i], rx[i]);

        if (tx[i] != rx[i]) {
            ECOS_LOGE("FLASH", "Page Program verification FAILED");
            return;
        }
    }

    ECOS_LOGI("FLASH", "Page Program PASS");

    // 8. Erase the programmed 4KiB sector.
    FLASH_CHECK(ecos_qspi_send_cmd(FLASH_QSPI, 0x06, 8, 0, 0));

    sr = 0;
    FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x05, 8, 0, 0, 0, &sr, 1));

    if (!(sr & 0x02u)) {
        ECOS_LOGE("FLASH", "Erase Write Enable failed.");
        return;
    }

    FLASH_CHECK(ecos_qspi_send_cmd(FLASH_QSPI, 0x20, 8, FLASH_TEST_ADDR, 24));
    FLASH_CHECK(flash_wait_ready());

    // 9. Verify that all 4096 bytes have been erased.
    for (uint32_t off = 0; off < 4096u; off += sizeof(rx)) {
        for (uint32_t i = 0; i < sizeof(rx); ++i) rx[i] = 0;

        FLASH_CHECK(ecos_qspi_read(FLASH_QSPI, 0x03, 8, FLASH_TEST_ADDR + off, 24, 0, rx, sizeof(rx)));

        for (uint32_t i = 0; i < sizeof(rx); ++i) {
            if (rx[i] != 0xFFu) {
                ECOS_LOGE("FLASH", "Sector Erase FAILED at offset %u", off + i);
                return;
            }
        }
    }

    ECOS_LOGI("FLASH", "Sector Erase PASS");
    ECOS_LOGI("FLASH", "========== ALL TESTS PASSED ==========");
}



void test_flash1(void) {
    volatile const uint32_t *flash = (volatile const uint32_t *)0x30000000u;

    ECOS_LOGI("FLASH", "===== MEMORY MAPPED FLASH TEST V2 =====");

    for (uint32_t i = 0; i < 16; ++i) {
        ECOS_LOGI("FLASH", "0x%08X: 0x%08X", 0x30000000u + i * 4u, flash[i]);
    }

    ECOS_LOGI("FLASH", "===== READ COMPLETE =====");
}




int main(void) {
    bsp_console_init();

    test_flash1();

    for (;;) __asm__ volatile("nop");
}




/*int main(void) {
    bsp_console_init();

    //test_api_read();
    //test_direct_read();
    //test_volatile_store();
    //test_loop();
    //test_function_call();
    
    //test_timer();
    //test_timer_rand();

    //test_led();
    //test_seg();

    //test_key_with_seg();

    //test_buzzer_notes();

    //test_lcd_fill_screen();

    //snake();
    //tetris();

    //app_menu();
    //ant();

    //wifi_receive();

    //ECOS_LOGI("ok", "All tests completed");

    for (;;) __asm__ volatile("nop");
}*/


/*#include "ecos/bsp/console.h"
#include "ecos/device/esp01s_at.h"
#include "ecos/log.h"

#include <stddef.h>

#define LOG_TAG "uart-esp01s"

#define WIFI_SSID ""
#define WIFI_PASSWORD ""

static void halt(void)
{
    for (;;)
        __asm__ volatile("nop");
}

static size_t text_length(const char *text)
{
    size_t length = 0u;

    while (text[length] != '\0')
        ++length;
    return length;
}

static void console_write_line(const char *text)
{
    (void)bsp_console_write(text, text_length(text));
    (void)bsp_console_write("\n", 1u);
}

int main(void)
{
    const ecos_esp01s_config_t module_config = ECOS_ESP01S_CONFIG_DEFAULT;
    ecos_esp01s_t module;
    char version[128];

    ECOS_PANIC_ON_ERROR(
        LOG_TAG, bsp_console_init(), "initialize console"
    );
    ECOS_PANIC_ON_ERROR(
        LOG_TAG,
        ecos_esp01s_init(&module, &module_config),
        "initialize ESP01S (AT handshake)"
    );
    (void)ECOS_LOGI(LOG_TAG, "AT handshake OK");

    ECOS_PANIC_ON_ERROR(
        LOG_TAG,
        ecos_esp01s_get_version(&module, version, sizeof(version)),
        "query AT firmware version"
    );
    (void)ECOS_LOGI(LOG_TAG, "firmware version:");
    console_write_line(version);

    ECOS_PANIC_ON_ERROR(
        LOG_TAG,
        ecos_esp01s_set_mode(&module, ECOS_ESP01S_MODE_STA),
        "select station mode"
    );
    ECOS_PANIC_ON_ERROR(
        LOG_TAG,
        ecos_esp01s_set_connection_mode(
            &module, ECOS_ESP01S_CONNECTION_SINGLE
        ),
        "select single connection mode"
    );
    (void)ECOS_LOGI(LOG_TAG, "station mode, single connection");

    if (text_length(WIFI_SSID) == 0u) {
        (void)ECOS_LOGI(
            LOG_TAG,
            "WIFI_SSID is empty, skipping wifi_join; "
            "edit main.c to join an access point"
        );
    } else {
        ECOS_PANIC_ON_ERROR(
            LOG_TAG,
            ecos_esp01s_wifi_join(&module, WIFI_SSID, WIFI_PASSWORD),
            "join access point"
        );
        (void)ECOS_LOGI(LOG_TAG, "joined access point %s", WIFI_SSID);
    }

    ECOS_PANIC_ON_ERROR(
        LOG_TAG, ecos_esp01s_deinit(&module), "deinitialize ESP01S"
    );
    (void)ECOS_LOGI(LOG_TAG, "done");
    halt();
}*/

