#pragma once

#include <stdint.h>

#include "types.h"

struct trap_frame {
    u64 gpr[31];   /* x1-x31 (x0 is hardwired zero) */
    u64 sstatus;
    u64 sepc;
};

const char *trap_exception_name(u64 code);

/* Installed into stvec at boot; attribute interrupt("supervisor") at def-site. */
void trap_handler(void);
