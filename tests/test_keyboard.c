#include "arch/irq.h"
#include "keyboard.h"
#include "uapi/input-event-codes.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) \
    do { \
        if (!(c)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
            exit(1); \
        } \
    } while (0)

static irq_handler_t handler;
static u8 next_byte;

u8 inb(u16 port)
{
    return port == 0x60 ? next_byte : 0;
}
void outb(u16 port, u8 value)
{
    (void) port;
    (void) value;
}
bool irq_register_handler(u8 irq, irq_handler_t h)
{
    CHECK(irq == 1);
    handler = h;
    return true;
}
bool pic_unmask_irq(u8 irq)
{
    return irq == 1;
}
void panic(const char *msg)
{
    fprintf(stderr, "panic: %s\n", msg);
    exit(1);
}

static void feed(u8 b)
{
    next_byte = b;
    handler(NULL);
}

static void expect(u8 key, bool pressed, char ascii)
{
    key_event_t ev;
    CHECK(keyboard_poll(&ev));
    CHECK(ev.key == key && ev.pressed == pressed && ev.ascii == ascii);
}

int main(void)
{
    key_event_t ev;
    keyboard_init();

    feed(0x1E); /* a down */
    feed(0x9E); /* a up */
    expect(KEY_A, true, 'a');
    expect(KEY_A, false, 0);

    feed(0x2A); /* lshift */
    feed(0x02); /* 1 */
    feed(0xAA);
    expect(KEY_LEFTSHIFT, true, 0);
    expect(KEY_1, true, '!');
    expect(KEY_LEFTSHIFT, false, 0);

    feed(0x3A); /* caps on */
    feed(0x1E);
    expect(KEY_CAPSLOCK, true, 0);
    expect(KEY_A, true, 'A');
    feed(0x3A); /* caps off */
    CHECK(keyboard_poll(&ev));

    feed(0xE0);
    feed(0x48);
    expect(KEY_UP, true, 0);
    feed(0xE0);
    feed(0x2A); /* unknown extended: dropped */
    CHECK(!keyboard_poll(&ev));

    for (int i = 0; i < 200; i++) {
        feed(0x1E);
    }
    int n = 0;
    while (keyboard_poll(&ev)) {
        n++;
    }
    CHECK(n == 63);
    puts("keyboard ok");
    return 0;
}
