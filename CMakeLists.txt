cmake_minimum_required(VERSION 3.20)
project(ecos_blink LANGUAGES C)

if(NOT DEFINED ECOS_TARGET_DIR OR ECOS_TARGET_DIR STREQUAL "")
    message(FATAL_ERROR "ECOS_TARGET_DIR must point to the selected SDK Target")
endif()

include("${ECOS_TARGET_DIR}/CMakeLists.txt")

# Global optimization for all firmware source files
target_compile_options(firmware PRIVATE -O2)

target_include_directories(firmware PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
# Keep the existing firmware flags; override only the CoreMark translation units.
# RV32E ABI/ISA comes from the ECOS SDK. No M/C/F extension is enabled.
set(COREMARK_OPT_FLAGS "-Os -fno-unroll-loops -falign-loops=8 -falign-functions=8" CACHE STRING "CoreMark optimization flags")
separate_arguments(COREMARK_OPT_LIST NATIVE_COMMAND "${COREMARK_OPT_FLAGS}")
set(COREMARK_SOURCES
    coremark/core_main.c
    coremark/cancellable/core_list_join.c
    coremark/cancellable/core_matrix.c
    coremark/cancellable/core_state.c
    coremark/core_util.c
    coremark/core_portme.c
    coremark/coremark_run.c
)
list(TRANSFORM COREMARK_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
set_source_files_properties(${COREMARK_SOURCES} PROPERTIES COMPILE_OPTIONS "${COREMARK_OPT_LIST}")
set_source_files_properties(${COREMARK_SOURCES} PROPERTIES COMPILE_DEFINITIONS
    "COMPILER_FLAGS=\"-march=rv32e -mabi=ilp32e ${COREMARK_OPT_FLAGS} -ffreestanding -ffunction-sections -fdata-sections\"")
target_include_directories(firmware PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/coremark")
# ECOS supplies integer helpers; GCC runtime fills in missing 64-bit and soft-float helpers.
target_link_libraries(firmware PRIVATE gcc)

