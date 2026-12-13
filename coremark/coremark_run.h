#ifndef YSYX_COREMARK_RUN_H
#define YSYX_COREMARK_RUN_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint64_t raw_ticks;
    uint32_t iterations;
    uint16_t seed_crc;
    uint16_t list_crc, matrix_crc, state_crc, final_crc;
    bool verified, manually_terminated;
} coremark_result_t;

void coremark_run(void);
coremark_result_t coremark_measure(bool validation);
int coremark_main(int argc, char *argv[]);

#endif
