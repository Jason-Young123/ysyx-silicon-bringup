cmake_minimum_required(VERSION 3.20)
project(ecos_blink LANGUAGES C)

if(NOT DEFINED ECOS_TARGET_DIR OR ECOS_TARGET_DIR STREQUAL "")
    message(FATAL_ERROR "ECOS_TARGET_DIR must point to the selected SDK Target")
endif()

include("${ECOS_TARGET_DIR}/CMakeLists.txt")

# Global optimization for all firmware source files
target_compile_options(firmware PRIVATE -O2)

target_include_directories(firmware PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")