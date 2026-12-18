#pragma once

#include <stdint.h>

#include "types.h"

struct sbi_ret {
    u64 error;
    u64 value;
};

struct sbi_ret sbi_call(u64 ext, u64 fid, u64 a0, u64 a1, u64 a2);
struct sbi_ret sbi_set_timer(u64 stime);
struct sbi_ret sbi_send_ipi(u64 hmask);
struct sbi_ret sbi_hart_start(u64 hartid, u64 entry, u64 priv);
