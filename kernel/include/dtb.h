#pragma once

#include <stdint.h>

#include "types.h"

/*
 * Minimal stand-in for std::optional<PhysicalAddress>: valid == 0 means
 * "not found", valid != 0 carries the address.
 */
struct dtb_addr {
    int valid;
    u64 addr;
};

struct dtb_addr dtb_find_uart(u64 dtb_pa);
