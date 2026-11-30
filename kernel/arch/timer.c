#include "arch/timer.h"
#include "pit_time.h"
#include "arch/cpu.h"
#include "arch/io.h"
#include "arch/irq.h"
#include "arch/pic.h"
#include "lib/assert.h"

#define PIT_IRQ 0
#define PIT_CHANNEL0_PORT 0x40
#define PIT_COMMAND_PORT 0x43
#define PIT_CHANNEL0_RATE_LOHI 0x34
#define PIT_TARGET_HZ 1000U
#define PIT_DIVISOR ((PIT_INPUT_HZ + PIT_TARGET_HZ / 2) / PIT_TARGET_HZ)

_Static_assert(PIT_DIVISOR > 0 && PIT_DIVISOR * 1000ULL <= PIT_INPUT_HZ,
               "Every u64 tick count must fit in u64 milliseconds");

static volatile u64 ticks;
static bool timer_ready;

static void timer_interrupt(const interrupt_context_t *context)
{
    (void) context;
    ticks++;
}

void timer_init(void)
{
    if (!irq_register_handler(PIT_IRQ, timer_interrupt)) {
        panic("PIT: cannot register IRQ0 handler");
    }

    const u16 divisor = PIT_DIVISOR;
    outb(PIT_COMMAND_PORT, PIT_CHANNEL0_RATE_LOHI);
    outb(PIT_CHANNEL0_PORT, (u8) divisor);
    outb(PIT_CHANNEL0_PORT, (u8) (divisor >> 8));
    if (!pic_unmask_irq(PIT_IRQ)) {
        panic("PIT: cannot unmask IRQ0");
    }
    timer_ready = true;
}

u64 timer_get_ticks(void)
{
    u64 flags = cpu_irq_save();
    u64 snapshot = ticks;
    cpu_irq_restore(flags);
    return snapshot;
}

u64 timer_get_ms(void)
{
    return pit_ticks_to_ms(timer_get_ticks(), PIT_DIVISOR);
}

void sleep_ms(u32 ms)
{
    if (ms == 0) {
        return;
    }

    u64 flags = cpu_irq_save();
    if (!timer_ready) {
        panic("sleep_ms: timer not initialized");
    }
    if (!(flags & RFLAGS_INTERRUPT_ENABLE)) {
        panic("sleep_ms: interrupts disabled");
    }

    u64 start_ms = timer_get_ms();
    while (timer_get_ms() - start_ms < ms) {
        cpu_enable_interrupts_and_halt();
        cpu_disable_interrupts();
    }
    cpu_irq_restore(flags);
}
