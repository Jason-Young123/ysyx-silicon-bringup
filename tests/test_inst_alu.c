#include "test.h"
#include "ecos/log.h"

#include <stdint.h>

#define LOG_TAG_MISS "TEST_INST_ALU_ICACHE_MISS"
#define LOG_TAG_HIT "TEST_INST_ALU_ICACHE_HIT"

void test_inst_alu_icache_miss(void){
    const uint32_t lhs = 0x87654321u;
    const uint32_t rhs = 0x12345678u;
    const uint32_t total_inst = 100u * 21u;
    uint32_t start, end, elapsed;

    // Read mtime before testing.
    __asm__ volatile(
        "lui t0, 0x2000\n\t"
        "lw %0, 0(t0)\n\t"
        : "=r"(start)
        :
        : "t0", "memory"
    );

    __asm__ volatile(
            ".rept 100\n\t"

            // R-type: 10 instructions
            "add  t0, %[lhs], %[rhs]\n\t"
            "sub  t0, %[lhs], %[rhs]\n\t"
            "and  t0, %[lhs], %[rhs]\n\t"
            "or   t0, %[lhs], %[rhs]\n\t"
            "xor  t0, %[lhs], %[rhs]\n\t"
            "slt  t0, %[lhs], %[rhs]\n\t"
            "sltu t0, %[lhs], %[rhs]\n\t"
            "sll  t0, %[lhs], %[rhs]\n\t"
            "srl  t0, %[lhs], %[rhs]\n\t"
            "sra  t0, %[lhs], %[rhs]\n\t"

            // I-type: 9 instructions
            "addi  t0, %[lhs], 123\n\t"
            "andi  t0, %[lhs], 0x5a5\n\t"
            "ori   t0, %[lhs], 0x5a5\n\t"
            "xori  t0, %[lhs], 0x5a5\n\t"
            "slti  t0, %[lhs], 0x123\n\t"
            "sltiu t0, %[lhs], 0x123\n\t"
            "slli  t0, %[lhs], 7\n\t"
            "srli  t0, %[lhs], 7\n\t"
            "srai  t0, %[lhs], 7\n\t"

            // U-type: 2 instructions
            "lui   t0, 0x12345\n\t"
            "auipc t0, 0x12345\n\t"

            ".endr\n\t"
            :
            : [lhs] "r"(lhs), [rhs] "r"(rhs)
            : "t0", "memory"
        );

    // Read mtime after testing.
    __asm__ volatile(
        "lui t0, 0x2000\n\t"
        "lw %0, 0(t0)\n\t"
        : "=r"(end)
        :
        : "t0", "memory"
    );

    elapsed = end - start;

    uint32_t whole = elapsed / total_inst;
    uint32_t frac = ((elapsed % total_inst) * 1000u) / total_inst;

    (void)ECOS_LOGI(LOG_TAG_MISS, "ALU instructions: %u", (unsigned)total_inst);
    (void)ECOS_LOGI(LOG_TAG_MISS, "Total ticks: %u", (unsigned)elapsed);
    (void)ECOS_LOGI(LOG_TAG_MISS, "Average: %u.%03u cycles/inst", (unsigned)whole, (unsigned)frac);
}




void test_inst_alu_icache_hit(uint32_t loops) {
    uint32_t elapsed;
    uint32_t loop_size = 7;
    uint32_t total_inst = loops * (loop_size + 2);//loop control部分额外两条指令

    __asm__ volatile(
        // Initialize operands and loop counter.
        "li a0, 0x87654321\n\t"
        "li a1, 0x12345678\n\t"
        "mv t1, %[loops]\n\t"

        // Initialize mtime address and read start time.
        "lui a4, 0x2000\n\t"
        "lw a2, 0(a4)\n\t"

        // ALU instructions.
        "1:\n\t"
        "add  t0, a0, a1\n\t"
        "sub  t0, a0, a1\n\t"
        "and  t0, a0, a1\n\t"
        "or   t0, a0, a1\n\t"
        "xor  t0, a0, a1\n\t"
        "slt  t0, a0, a1\n\t"
        "sltu t0, a0, a1\n\t"
        //"sll  t0, a0, a1\n\t"

        // Loop control.
        "addi t1, t1, -1\n\t"
        "bnez t1, 1b\n\t"

        // Read end time and calculate elapsed ticks.
        "lw a3, 0(a4)\n\t"
        "sub %0, a3, a2\n\t"

        : "=r"(elapsed)
        : [loops] "r"(loops)
        : "a0", "a1", "a2", "a3", "a4",
          "t0", "t1", "memory"
    );

    uint32_t whole = elapsed / total_inst;
    uint32_t frac = ((elapsed % total_inst) * 1000u) / total_inst;

    (void)ECOS_LOGI(LOG_TAG_HIT, "ALU instructions: %u", (unsigned)total_inst);
    (void)ECOS_LOGI(LOG_TAG_HIT, "Total ticks: %u", (unsigned)elapsed);
    (void)ECOS_LOGI(LOG_TAG_HIT, "Average: %u.%03u cycles/inst", (unsigned)whole, (unsigned)frac);
}