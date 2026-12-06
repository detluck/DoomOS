#include "keyboard.h"
#include "arch/cpu.h"
#include "arch/io.h"
#include "arch/irq.h"
#include "arch/pic.h"
#include "lib/assert.h"
#include "uapi/input-event-codes.h"

#define PS2_DATA 0x60
#define PS2_STATUS 0x64
#define PS2_OUTPUT_FULL 0x01
#define PS2_INPUT_FULL 0x02
#define PS2_AUX_DATA 0x20
#define PS2_RECEIVE_ERROR 0xC0 /* timeout or parity */
#define PS2_READ_CONFIG 0x20
#define PS2_WRITE_CONFIG 0x60
#define PS2_DISABLE_FIRST_PORT 0xAD
#define PS2_ENABLE_FIRST_PORT 0xAE
#define PS2_CONFIG_IRQ1 0x01
#define PS2_CONFIG_TRANSLATE 0x40
#define PS2_STOP_SCANNING 0xF5
#define PS2_START_SCANNING 0xF4
#define PS2_SELECT_SET 0xF0
#define PS2_ACK 0xFA
#define PS2_RESEND 0xFE
#define PS2_POLL_LIMIT 100000U /* early boot, before interrupt-driven timekeeping */
#define KEYBOARD_IRQ 1
#define QUEUE_SIZE 64 /* power of two */

/* US layout, indexed by translated set 1 make codes. */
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
/* Single CPU. Both producer and consumer access the queue with IF clear. */
static u8 head, tail;
static bool extended, shift_l, shift_r, caps, caps_down;
static u8 pause_index;

static bool ps2_write(u16 port, u8 value)
{
    for (u32 poll = 0; poll < PS2_POLL_LIMIT; poll++) {
        if (!(inb(PS2_STATUS) & PS2_INPUT_FULL)) {
            outb(port, value);
            return true;
        }
    }
    return false;
}

static bool ps2_read(u8 *value)
{
    for (u32 poll = 0; poll < PS2_POLL_LIMIT; poll++) {
        u8 status = inb(PS2_STATUS);
        if (status & PS2_OUTPUT_FULL) {
            u8 data = inb(PS2_DATA);
            if (!(status & PS2_AUX_DATA)) {
                *value = data;
                return !(status & PS2_RECEIVE_ERROR);
            }
        }
    }
    return false;
}

static bool ps2_drain(void)
{
    for (u32 poll = 0; poll < PS2_POLL_LIMIT; poll++) {
        u8 status = inb(PS2_STATUS);
        if (status & PS2_OUTPUT_FULL) {
            inb(PS2_DATA);
        } else if (!(status & PS2_INPUT_FULL)) {
            /* The disable-port command has finished and its output is drained. */
            return true;
        }
    }
    return false;
}

static bool keyboard_command(u8 command)
{
    for (u8 attempt = 0; attempt < 3; attempt++) {
        if (!ps2_write(PS2_DATA, command)) {
            return false;
        }
        /* A key already in flight can precede the first stop-scanning ACK. */
        for (u8 pending = 0; pending < 16; pending++) {
            u8 reply;
            if (!ps2_read(&reply)) {
                return false;
            }
            if (reply == PS2_ACK) {
                return true;
            }
            if (reply == PS2_RESEND) {
                break;
            }
            if (command != PS2_STOP_SCANNING) {
                return false;
            }
        }
    }
    return false;
}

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
    u8 status = inb(PS2_STATUS);
    if (!(status & PS2_OUTPUT_FULL) || (status & PS2_AUX_DATA)) {
        return;
    }
    u8 scancode = inb(PS2_DATA);
    if (status & PS2_RECEIVE_ERROR) {
        extended = false;
        pause_index = 0;
        return;
    }
    /* Pause has no separate release. Consume the sequence as a unit. */
    static const u8 pause_sequence[] = {0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5};
    if (pause_index && scancode == pause_sequence[pause_index]) {
        if (++pause_index == sizeof(pause_sequence)) {
            pause_index = 0;
        }
        return;
    }
    pause_index = 0;
    if (scancode == 0xE1) {
        extended = false;
        pause_index = 1;
        return;
    }
    if (scancode == 0xE0) {
        extended = true;
        return;
    }
    bool pressed = !(scancode & 0x80);
    u8 code = scancode & 0x7F;
    u8 key = extended ? extended_key(code) : code;
    extended = false;
    if (!key || code > KEY_F12) {
        return;
    }

    if (key == KEY_LEFTSHIFT) {
        shift_l = pressed;
    } else if (key == KEY_RIGHTSHIFT) {
        shift_r = pressed;
    } else if (key == KEY_CAPSLOCK) {
        if (pressed && !caps_down) {
            caps = !caps;
        }
        caps_down = pressed;
    }

    char ascii = 0;
    if (pressed && key == KEY_KPENTER) {
        ascii = '\n';
    } else if (pressed && key == KEY_KPSLASH) {
        ascii = '/';
    } else if (pressed && key < sizeof(ascii_normal) - 1) {
        bool shift = shift_l || shift_r;
        ascii = (shift ? ascii_shift : ascii_normal)[key];
        if (caps && ((ascii >= 'a' && ascii <= 'z') || (ascii >= 'A' && ascii <= 'Z'))) {
            ascii ^= 0x20;
        }
    }

    u8 next = (head + 1) & (QUEUE_SIZE - 1);
    if (next == tail) {
        return; /* full: drop */
    }
    queue[head] = (key_event_t) {.key = key, .pressed = pressed, .ascii = ascii};
    head = next;
}

void keyboard_init(void)
{
    /* Inhibit the first port while reading the controller's own replies.
     * Preserve its other configuration bits, including the second port. */
    u8 config;
    if (!ps2_write(PS2_STATUS, PS2_DISABLE_FIRST_PORT) || !ps2_drain() ||
        !ps2_write(PS2_STATUS, PS2_READ_CONFIG) || !ps2_read(&config)) {
        panic("keyboard: cannot read PS/2 controller configuration");
    }
    const u8 required = PS2_CONFIG_IRQ1 | PS2_CONFIG_TRANSLATE;
    if (!ps2_write(PS2_STATUS, PS2_WRITE_CONFIG) || !ps2_write(PS2_DATA, config | required) ||
        !ps2_write(PS2_STATUS, PS2_READ_CONFIG) || !ps2_read(&config) ||
        (config & required) != required || !ps2_write(PS2_STATUS, PS2_ENABLE_FIRST_PORT)) {
        panic("keyboard: cannot enable PS/2 translation and IRQ1");
    }
    if (!keyboard_command(PS2_STOP_SCANNING) || !keyboard_command(PS2_SELECT_SET) ||
        !keyboard_command(2) || !keyboard_command(PS2_START_SCANNING)) {
        panic("keyboard: cannot enable set 2 scanning");
    }
    if (!irq_register_handler(KEYBOARD_IRQ, on_irq) || !pic_unmask_irq(KEYBOARD_IRQ)) {
        panic("keyboard: cannot claim IRQ1");
    }
}

static bool dequeue(key_event_t *event)
{
    if (tail == head) {
        return false;
    }
    *event = queue[tail];
    tail = (tail + 1) & (QUEUE_SIZE - 1);
    return true;
}

bool keyboard_poll(key_event_t *event)
{
    u64 flags = cpu_irq_save();
    bool available = dequeue(event);
    cpu_irq_restore(flags);
    return available;
}

key_event_t keyboard_wait(void)
{
    if (!(cpu_irq_save() & RFLAGS_INTERRUPT_ENABLE)) {
        panic("keyboard_wait: interrupts disabled");
    }
    key_event_t event;
    while (!dequeue(&event)) {
        cpu_enable_interrupts_and_halt();
        cpu_disable_interrupts();
    }
    cpu_enable_interrupts();
    return event;
}
