#pragma once

#include "types.h"

typedef struct {
    u8 key; /* KEY_* from uapi/input-event-codes.h */
    bool pressed;
    char ascii; /* US ASCII, including control characters. Zero on release or unmapped keys. */
} key_event_t;

/* Initialize once with IF=0 after pic_init(). Opens IRQ1 after successful setup. */
void keyboard_init(void);

/* Pops one event, preserves IF. False when empty. A full queue drops new events. */
bool keyboard_poll(key_event_t *event);

/* Wait for the next event in the kernel main path. Requires and preserves IF=1. */
key_event_t keyboard_wait(void);
