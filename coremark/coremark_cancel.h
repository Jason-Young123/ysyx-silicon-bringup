#ifndef YSYX_COREMARK_CANCEL_H
#define YSYX_COREMARK_CANCEL_H
#include <stdint.h>
#ifdef COREMARK_HOST_TEST
extern uint8_t coremark_host_keys(void);
static inline uint8_t coremark_keys(void) { return coremark_host_keys(); }
#else
#include "key.h"
static inline uint8_t coremark_keys(void) { return key_read_all(); }
#endif

void coremark_cancel_now(void);
static inline __attribute__((always_inline)) void coremark_cancel_poll(void) {
    if (coremark_keys()) coremark_cancel_now();
}
#endif
