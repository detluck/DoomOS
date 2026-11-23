#pragma once

#include "types.h"

typedef struct {
    u8 key; /* KEY_* from uapi/input-event-codes.h */
    bool pressed;
    char ascii; /* 0 if the key has no printable form */
} key_event_t;

/* IF=0, after pic_init. Registers and unmasks IRQ1. */
void keyboard_init(void);

/* Pops one event; false when empty. Safe against the IRQ handler. */
bool keyboard_poll(key_event_t *ev);
