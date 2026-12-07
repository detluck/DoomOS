#pragma once

#include "defs.h"

/* Enter the VGA shell after keyboard_init(), with interrupts enabled. */
void shell_run(void) __noreturn;
