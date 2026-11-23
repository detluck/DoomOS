#include "keyboard.h"
#include "arch/io.h"
#include "arch/irq.h"
#include "arch/pic.h"
#include "lib/assert.h"
#include "uapi/input-event-codes.h"

#define PS2_DATA 0x60
#define PS2_STATUS 0x64
#define QUEUE_SIZE 64 /* power of two */

/* Scancode set 1 (the controller's default translation) equals KEY_* for 0..57. */
static const char ascii_normal[] = "\0\033"
                                   "1234567890-=\b\t"
                                   "qwertyuiop[]\n\0"
                                   "asdfghjkl;'`\0\\"
                                   "zxcvbnm,./\0*\0 ";
static const char ascii_shift[] = "\0\033"
                                  "!@#$%^&*()_+\b\t"
                                  "QWERTYUIOP{}\n\0"
                                  "ASDFGHJKL:\"~\0|"
                                  "ZXCVBNM<>?\0*\0 ";

static key_event_t queue[QUEUE_SIZE];
static volatile u8 head, tail;
static bool extended, shift_l, shift_r, caps;

static u8 extended_key(u8 code)
{
    switch (code) {
    case 0x48:
        return KEY_UP;
    case 0x50:
        return KEY_DOWN;
    case 0x4B:
        return KEY_LEFT;
    case 0x4D:
        return KEY_RIGHT;
    case 0x1D:
        return KEY_RIGHTCTRL;
    case 0x38:
        return KEY_RIGHTALT;
    case 0x1C:
        return KEY_KPENTER;
    case 0x35:
        return KEY_KPSLASH;
    case 0x47:
        return KEY_HOME;
    case 0x4F:
        return KEY_END;
    case 0x49:
        return KEY_PAGEUP;
    case 0x51:
        return KEY_PAGEDOWN;
    case 0x52:
        return KEY_INSERT;
    case 0x53:
        return KEY_DELETE;
    default:
        return 0; /* includes fake-shift prefixes */
    }
}

static void on_irq(const interrupt_context_t *context)
{
    (void) context;
    u8 sc = inb(PS2_DATA);
    if (sc == 0xE0) {
        extended = true;
        return;
    }
    bool pressed = !(sc & 0x80);
    u8 key = extended ? extended_key(sc & 0x7F) : (sc & 0x7F);
    extended = false;
    if (!key) {
        return;
    }

    if (key == KEY_LEFTSHIFT) {
        shift_l = pressed;
    } else if (key == KEY_RIGHTSHIFT) {
        shift_r = pressed;
    } else if (key == KEY_CAPSLOCK && pressed) {
        caps = !caps;
    }

    char c = 0;
    if (pressed && key < sizeof(ascii_normal) - 1) {
        bool shift = shift_l || shift_r;
        c = (shift ? ascii_shift : ascii_normal)[key];
        if (caps && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
            c ^= 0x20;
        }
    }

    u8 next = (head + 1) & (QUEUE_SIZE - 1);
    if (next == tail) {
        return; /* full: drop */
    }
    queue[head] = (key_event_t) {.key = key, .pressed = pressed, .ascii = c};
    head = next;
}

void keyboard_init(void)
{
    while (inb(PS2_STATUS) & 1) {
        inb(PS2_DATA); /* drop stale bytes */
    }
    if (!irq_register_handler(1, on_irq) || !pic_unmask_irq(1)) {
        panic("keyboard: cannot claim IRQ1");
    }
}

bool keyboard_poll(key_event_t *ev)
{
    if (tail == head) {
        return false;
    }
    *ev = queue[tail];
    tail = (tail + 1) & (QUEUE_SIZE - 1);
    return true;
}
