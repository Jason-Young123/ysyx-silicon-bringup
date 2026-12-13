#include "test.h"
#include "timer.h"
#include "ecos/log.h"

#define LOG_TAG "TEST_ID"


void test_id(void) {
    uint32_t marchid, mvendorid;

    for (;;) {
        __asm__ volatile(".option push\n.option arch,+zicsr\ncsrr %0, marchid\n.option pop" : "=r"(marchid));
        __asm__ volatile(".option push\n.option arch,+zicsr\ncsrr %0, mvendorid\n.option pop" : "=r"(mvendorid));

        (void)ECOS_LOGI(LOG_TAG, "marchid = 0x%08x, mvendorid = 0x%08x", (unsigned int)marchid, (unsigned int)mvendorid);

        timer_delay_ms(1000u);
    }
}