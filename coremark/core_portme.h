#ifndef YSYX_CORE_PORTME_H
#define YSYX_CORE_PORTME_H

#include <stdint.h>
#include <stddef.h>

#define HAS_FLOAT 1
#define HAS_TIME_H 0
#define USE_CLOCK 0
#define HAS_STDIO 0
#define HAS_PRINTF 0
#define HAS_C99 0
#define MAIN_HAS_NOARGC 0
#define MAIN_HAS_NORETURN 0
#define MAIN_FUNC_NAME coremark_main
#define MULTITHREAD 1
#define MEM_METHOD MEM_STATIC
#define SEED_METHOD SEED_VOLATILE
#define CORE_DEBUG 0
#define STATIC_MEMBLK_ATTR __attribute__((aligned(8)))
#define COMPILER_VERSION "GCC " __VERSION__
#ifndef COMPILER_FLAGS
#define COMPILER_FLAGS "See CMakeLists.txt"
#endif
#define MEM_LOCATION "Static PSRAM; code in PSRAM"

typedef uint8_t ee_u8;
typedef int16_t ee_s16;
typedef uint16_t ee_u16;
typedef int32_t ee_s32;
typedef uint32_t ee_u32;
typedef uintptr_t ee_ptr_int;
typedef size_t ee_size_t;
typedef uint32_t CORE_TICKS;

#define align_mem(x) (void *)(((ee_ptr_int)(x) + 3u) & ~(ee_ptr_int)3u)

typedef struct CORE_PORTABLE_S { ee_u8 portable_id; } core_portable;
extern ee_u32 default_num_contexts;
void portable_init(core_portable *p, int *argc, char *argv[]);
void portable_fini(core_portable *p);
int ee_printf(const char *format, ...);

#endif
