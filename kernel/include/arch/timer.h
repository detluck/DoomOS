#pragma once

#include "types.h"

/* Initialize once after pic_init() with IF clear. Opens IRQ0 and leaves IF clear. */
void timer_init(void);

/* Number of delivered IRQ0 ticks since initialization. Preserves the caller's IF. */
u64 timer_get_ticks(void);
