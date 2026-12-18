cmake_minimum_required(VERSION 3.16)

# ── Bare-metal RISC-V cross setup (must precede project()) ───────────────
set(CMAKE_SYSTEM_NAME Generic)      # no OS: disables host (Apple) link flags
set(CMAKE_SYSTEM_PROCESSOR riscv64)

find_program(RISCV_GCC
    NAMES riscv64-elf-gcc riscv64-unknown-elf-gcc riscv64-none-elf-gcc riscv64-linux-gnu-gcc)
if(NOT RISCV_GCC)
    message(FATAL_ERROR "no RISC-V gcc cross-toolchain found in PATH")
endif()
set(CMAKE_C_COMPILER ${RISCV_GCC})

# No libc here: keep the compiler sanity check compile-only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

project(rv64vm-kernel LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_C_FLAGS_RELEASE "-O2 -g")

add_executable(kernel.elf
    src/kernel.c
    src/uart.c
    src/printf.c
    src/mem.c
    src/string.c
    src/sbi.c
    src/trap.c
    src/dtb.c
    src/panic.c
    src/mmu.c)

target_include_directories(kernel.elf PRIVATE include)

target_compile_options(kernel.elf PRIVATE
    -march=rv64ima_zicsr_zifencei
    -mabi=lp64
    -mcmodel=medany
    -msmall-data-limit=0
    -ffreestanding
    -fno-builtin
    -fno-stack-protector
    -fno-pic
    -fno-pie
    -fno-unwind-tables
    -fno-asynchronous-unwind-tables
    -Wall
    -Wextra
    -Werror)

target_link_options(kernel.elf PRIVATE
    -nostdlib
    -static
    -T ${CMAKE_CURRENT_SOURCE_DIR}/linker.ld
    -Wl,--build-id=none)
