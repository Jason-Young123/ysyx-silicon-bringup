#include "test.h"
#include "timer.h"
#include "ecos/log.h"

#define LOG_TAG "TEST_ID"


__attribute__((target("arch=+zicsr")))
void test_id(void) {
    uint32_t marchid, mvendorid;

    for (;;) {
        __asm__ volatile("csrr %0, marchid" : "=r"(marchid));
        __asm__ volatile("csrr %0, mvendorid" : "=r"(mvendorid));

        (void)ECOS_LOGI(LOG_TAG, "marchid = 0x%08x, mvendorid = 0x%08x",
            (unsigned int)marchid, (unsigned int)mvendorid);

        timer_delay_ms(1000u);
    }
}