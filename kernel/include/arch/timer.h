#pragma once

#include "types.h"

/* Initialize once after pic_init() with IF clear. Opens IRQ0 and leaves IF clear. */
void timer_init(void);

/* Number of delivered IRQ0 ticks since initialization. Preserves the caller's IF. */
u64 timer_get_ticks(void);

/* Whole milliseconds from delivered ticks since initialization. Preserves the caller's IF.
 * Periods missed while IRQ0 is blocked are not counted.
 */
u64 timer_get_ms(void);

/* Wait in the kernel main path for ms of timer time. Zero returns immediately and preserves IF.
 * Positive waits require timer_init(), IF set on entry, and continued IRQ0 delivery.
 */
void sleep_ms(u32 ms);
