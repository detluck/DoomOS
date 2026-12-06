#include "arch/irq.h"
#include "arch/cpu.h"
#include "keyboard.h"
#include "uapi/input-event-codes.h"
#include <setjmp.h>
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
static bool interrupts_enabled;
static bool unmasked;
static bool output_full;
static u8 next_byte;
static u8 extra_status;
static bool expect_panic;
static jmp_buf panic_return;

/* Start with the first port inhibited, IRQ1 and translation off. Bit 5 belongs to AUX. */
static const struct {
    u16 port;
    u8 value;
    i16 reply;
} setup[] = {
    {0x64, 0xAD, -1},   {0x64, 0x20, 0x34}, {0x64, 0x60, -1},   {0x60, 0x75, -1},
    {0x64, 0x20, 0x75}, {0x64, 0xAE, -1},   {0x60, 0xF5, 0xFA}, {0x60, 0xF0, 0xFE},
    {0x60, 0xF0, 0xFA}, {0x60, 0x02, 0xFA}, {0x60, 0xF4, 0xFA},
};
static size_t step;
static size_t fault_step;
static i16 fault_reply;

u8 inb(u16 port)
{
    if (port == 0x64) {
        return extra_status | (output_full ? 1 : 0);
    }
    CHECK(port == 0x60 && output_full);
    output_full = false;
    return next_byte;
}
void outb(u16 port, u8 value)
{
    CHECK(step < sizeof(setup) / sizeof(setup[0]));
    CHECK(setup[step].port == port && setup[step].value == value);
    i16 reply = step == fault_step ? fault_reply : setup[step].reply;
    step++;
    if (reply >= 0) {
        CHECK(!output_full);
        next_byte = (u8) reply;
        output_full = true;
    }
}
bool irq_register_handler(u8 irq, irq_handler_t registered_handler)
{
    CHECK(irq == 1 && !interrupts_enabled && !output_full);
    CHECK(step == sizeof(setup) / sizeof(setup[0]));
    handler = registered_handler;
    return true;
}
bool pic_unmask_irq(u8 irq)
{
    CHECK(handler && irq == 1 && !interrupts_enabled);
    unmasked = true;
    return true;
}
void panic(const char *msg)
{
    if (expect_panic) {
        longjmp(panic_return, 1);
    }
    fprintf(stderr, "panic: %s\n", msg);
    exit(1);
}

u64 cpu_irq_save(void)
{
    u64 flags = interrupts_enabled ? RFLAGS_INTERRUPT_ENABLE : 0;
    interrupts_enabled = false;
    return flags;
}

void cpu_irq_restore(u64 flags)
{
    interrupts_enabled = (flags & RFLAGS_INTERRUPT_ENABLE) != 0;
}

void cpu_disable_interrupts(void)
{
    interrupts_enabled = false;
}

void cpu_enable_interrupts(void)
{
    interrupts_enabled = true;
}

static void feed(u8 scancode)
{
    next_byte = scancode;
    output_full = true;
    u64 flags = cpu_irq_save();
    handler(NULL);
    cpu_irq_restore(flags);
}

void cpu_enable_interrupts_and_halt(void)
{
    CHECK(!interrupts_enabled);
    interrupts_enabled = true;
    feed(0x1C); /* IRQ arriving at the transition into HLT */
}

static void check_setup_failure(size_t failing_step, i16 reply, u8 status)
{
    step = 0;
    fault_step = failing_step;
    fault_reply = reply;
    extra_status = status;
    expect_panic = true;
    if (setjmp(panic_return) == 0) {
        keyboard_init();
        CHECK(false);
    }
    expect_panic = false;
    CHECK(!handler && !unmasked);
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
    check_setup_failure(0, -1, 0x02); /* controller busy */
    check_setup_failure(1, -1, 0);    /* missing controller reply */
    check_setup_failure(4, 0x34, 0);  /* translation and IRQ setting didn't stick */
    check_setup_failure(9, 0xFC, 0);  /* keyboard rejected scan set */
    step = 0;
    fault_step = sizeof(setup) / sizeof(setup[0]);
    output_full = true; /* stale byte before setup */
    keyboard_init();
    CHECK(handler && unmasked && !interrupts_enabled);
    CHECK(!keyboard_poll(&ev) && !interrupts_enabled);
    interrupts_enabled = true;
    CHECK(!keyboard_poll(&ev) && interrupts_enabled);
    ev = keyboard_wait();
    CHECK(ev.key == KEY_ENTER && ev.pressed && ev.ascii == '\n' && interrupts_enabled);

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
    feed(0x3A); /* typematic repeat, still on */
    feed(0x1E);
    expect(KEY_CAPSLOCK, true, 0);
    expect(KEY_CAPSLOCK, true, 0);
    expect(KEY_A, true, 'A');
    feed(0xBA);
    feed(0x3A); /* caps off */
    feed(0xBA);
    feed(0x1E);
    expect(KEY_CAPSLOCK, false, 0);
    expect(KEY_CAPSLOCK, true, 0);
    expect(KEY_CAPSLOCK, false, 0);
    expect(KEY_A, true, 'a');

    feed(0xE0);
    feed(0x48);
    expect(KEY_UP, true, 0);
    feed(0xE0);
    feed(0x2A); /* unknown extended: dropped */
    CHECK(!keyboard_poll(&ev));

    const u8 keypad[] = {0xE0, 0x1C, 0xE0, 0x9C, 0xE0, 0x35, 0xE0, 0xB5};
    for (size_t i = 0; i < sizeof(keypad); i++) {
        feed(keypad[i]);
    }
    expect(KEY_KPENTER, true, '\n');
    expect(KEY_KPENTER, false, 0);
    expect(KEY_KPSLASH, true, '/');
    expect(KEY_KPSLASH, false, 0);

    const u8 pause[] = {0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5};
    for (size_t i = 0; i < sizeof(pause); i++) {
        feed(pause[i]);
    }
    feed(0xFA);          /* stale ACK */
    handler(NULL);       /* stale IRQ with an empty data port */
    extra_status = 0x80; /* parity error */
    feed(0x1E);
    extra_status = 0;
    CHECK(!keyboard_poll(&ev));
    feed(0x1E);
    expect(KEY_A, true, 'a');

    for (int i = 0; i < 200; i++) {
        feed(0x1E);
    }
    u32 count = 0;
    while (keyboard_poll(&ev)) {
        count++;
    }
    CHECK(count == 63);
    puts("keyboard ok");
    return 0;
}
