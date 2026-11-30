#pragma once

#include "types.h"

#define PIT_INPUT_HZ 1193182U

/* Split ticks before scaling so only the final result needs to fit in u64. */
static inline u64 pit_ticks_to_ms(u64 ticks, u16 divisor)
{
    u64 scale = (u64) divisor * 1000;
    u64 whole = ticks / PIT_INPUT_HZ;
    u64 rest = ticks % PIT_INPUT_HZ;
    return whole * scale + rest * scale / PIT_INPUT_HZ;
}
