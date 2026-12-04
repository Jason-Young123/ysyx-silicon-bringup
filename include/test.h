#ifndef TEST_H
#define TEST_H

#include <stdint.h>

void test_id(void);
//void test_inst_alu(void);
void test_inst_alu_icache_miss(void);
void test_inst_alu_icache_hit(uint32_t loops);


#endif