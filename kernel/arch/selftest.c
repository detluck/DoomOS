#include "arch/selftest.h"
#include "arch/boot.h"
#include "arch/cpu.h"
#include "arch/irq.h"
#include "arch/io.h"
#include "arch/timer.h"
#include "arch/pic.h"
#include "idt.h"
#include "lib/assert.h"
#include "lib/kprintf.h"
#include "mm/vmm.h"
#include "drivers/vga.h"
#include "keyboard.h"
#include "uapi/input-event-codes.h"

#ifdef ARCH_SELFTEST

#define TEST_GP_SELECTOR 0x38
#define TEST_PF_ADDRESS 0x10000000ULL
#define TEST_DF_STACK_POINTER (TEST_PF_ADDRESS + PAGE_SIZE / 2)

extern void arch_test_ud(void) __noreturn;
extern void arch_test_gp(u64 selector) __noreturn;
extern void arch_test_pf(virt_addr_t address) __noreturn;
extern void arch_test_df_stack(virt_addr_t stack_pointer) __noreturn;
extern const u8 arch_test_ud_fault[], arch_test_gp_fault[], arch_test_pf_fault[];

#if defined(ARCH_TEST_GP) || defined(ARCH_TEST_DF)
static void check_gp_selector(void)
{
    struct {
        u16 limit;
        u64 base;
    } __packed gdtr;
    __asm__ volatile("sgdt %0" : "=m"(gdtr) : : "memory");
    assert(TEST_GP_SELECTOR > gdtr.limit);
}
#endif

#if defined(ARCH_TEST_PF) || defined(ARCH_TEST_DF_STACK)
static void check_unmapped_test_page(void)
{
    pml4_t *active_pml4 = (pml4_t *) PHYS_TO_VIRT_DIRECT(vmm_read_cr3());
    assert(IS_ALIGNED(TEST_PF_ADDRESS, PAGE_SIZE));
    assert(!vmm_is_mapped(active_pml4, TEST_PF_ADDRESS));
}
#endif

#if defined(ARCH_TEST_UD) || defined(ARCH_TEST_GP) || defined(ARCH_TEST_PF)
static void show_trigger(const char *name, const u8 *address)
{
    vga_write("ARCH_TEST ");
    vga_write(name);
    vga_write(" trigger RIP=0x");
    vga_write_hex((uintptr_t) address);
    vga_write("\n");
}
#endif

#if defined(ARCH_TEST_PIC)
static void check_pic_mask(u16 expected)
{
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    u16 actual = pic_get_mask();
    if (actual != expected) {
        panic_begin();
        vga_write("ARCH_TEST pic FAIL: expected mask=0x");
        vga_write_hex(expected);
        vga_write(" actual=0x");
        vga_write_hex(actual);
        vga_write("\n");
        panic_halt();
    }
}

static void test_pic_masks(void)
{
    check_pic_mask(0xFFFF);
    assert(pic_unmask_irq(1));
    check_pic_mask(0xFFFD);
    assert(pic_unmask_irq(1));
    check_pic_mask(0xFFFD);
    assert(pic_unmask_irq(0));
    check_pic_mask(0xFFFC);
    assert(pic_mask_irq(1));
    check_pic_mask(0xFFFE);
    assert(pic_mask_irq(0));
    check_pic_mask(0xFFFF);
    assert(pic_mask_irq(0));
    check_pic_mask(0xFFFF);
    assert(pic_unmask_irq(7));
    check_pic_mask(0xFF7F);
    assert(pic_mask_irq(7));
    check_pic_mask(0xFFFF);

    /* Slave changes must preserve other master and slave lines. */
    assert(pic_unmask_irq(1));
    check_pic_mask(0xFFFD);
    assert(pic_unmask_irq(8));
    check_pic_mask(0xFEF9);
    assert(pic_unmask_irq(15));
    check_pic_mask(0x7EF9);
    assert(pic_mask_irq(8));
    check_pic_mask(0x7FF9);
    assert(pic_mask_irq(15));
    check_pic_mask(0xFFFD);
    assert(pic_mask_irq(1));
    check_pic_mask(0xFFFF);

    static const u8 invalid_irqs[] = {PIC_CASCADE_IRQ, PIC_IRQ_COUNT, 255};
    for (size_t i = 0; i < sizeof(invalid_irqs) / sizeof(invalid_irqs[0]); i++) {
        assert(!pic_mask_irq(invalid_irqs[i]));
        check_pic_mask(0xFFFF);
        assert(!pic_unmask_irq(invalid_irqs[i]));
        check_pic_mask(0xFFFF);
    }

    assert(pic_unmask_irq(8));
    check_pic_mask(0xFEFB);
    assert(!pic_mask_irq(PIC_CASCADE_IRQ));
    check_pic_mask(0xFEFB);
    assert(!pic_unmask_irq(PIC_CASCADE_IRQ));
    check_pic_mask(0xFEFB);
    /* Master changes must preserve an open slave cascade. */
    assert(pic_unmask_irq(0));
    check_pic_mask(0xFEFA);
    assert(pic_mask_irq(0));
    check_pic_mask(0xFEFB);
    assert(pic_mask_irq(8));
    check_pic_mask(0xFFFF);
}
#endif

#if defined(ARCH_TEST_PIT) || defined(ARCH_TEST_TIMEBASE) || defined(ARCH_TEST_KEYBOARD)
extern bool arch_test_irq_wakeup(void);
#endif

#ifdef ARCH_TEST_KEYBOARD
static void check_key(key_event_t event, u8 key, bool pressed, char ascii)
{
    assert(event.key == key && event.pressed == pressed && event.ascii == ascii);
}

static void test_keyboard(void)
{
    keyboard_init();
    assert(pic_get_mask() == 0xFFFD);
    /* The host sends 'a' when ready. IRQ1 is the only unmasked wake source. */
    outb(0xE9, 'K');
    key_event_t event;
    do {
        assert(arch_test_irq_wakeup());
        cpu_disable_interrupts();
    } while (!keyboard_poll(&event));
    check_key(event, KEY_A, true, 'a');
    cpu_enable_interrupts();
    check_key(keyboard_wait(), KEY_A, false, 0);

    cpu_disable_interrupts();
    timer_init();
    assert(pic_get_mask() == 0xFFFC);
    cpu_enable_interrupts();
    outb(0xE9, 'T');
    /* Collect the next make and break across sleeps, even on a slow host. */
    for (u8 index = 0; index < 2; index++) {
        do {
            u64 start = timer_get_ms();
            sleep_ms(50);
            assert(timer_get_ms() - start >= 50);
        } while (!keyboard_poll(&event));
        check_key(event, KEY_B, index == 0, index == 0 ? 'b' : 0);
    }
    cpu_disable_interrupts();
    assert(irq_get_unhandled_mask() == 0);
    vga_write("ARCH_TEST keyboard PASS\n");
    outb(0xF4, 0x10);
}
#endif

#ifdef ARCH_TEST_PIT
static void test_pit(void)
{
    timer_init();
    assert(pic_get_mask() == 0xFFFE);
    u64 disabled = cpu_irq_save();
    assert(!(disabled & RFLAGS_INTERRUPT_ENABLE));
    assert(timer_get_ticks() == 0);
    cpu_irq_restore(disabled);
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));

    cpu_enable_interrupts();
    u64 enabled = cpu_irq_save();
    assert(enabled & RFLAGS_INTERRUPT_ENABLE);
    u64 nested = cpu_irq_save();
    cpu_irq_restore(nested);
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    cpu_irq_restore(enabled);

    u64 start = timer_get_ticks();
    assert(read_rflags() & RFLAGS_INTERRUPT_ENABLE);
    for (u32 wakeup = 0; wakeup < 100; wakeup++) {
        u64 before = timer_get_ticks();
        assert(arch_test_irq_wakeup());
        assert(timer_get_ticks() > before);
    }
    cpu_disable_interrupts();
    u64 elapsed = timer_get_ticks() - start;
    assert(elapsed >= 100);
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    assert(irq_get_unhandled_mask() == 0);
    vga_write("PIT tick delta=0x");
    vga_write_hex(elapsed);
    vga_write("\nARCH_TEST pit PASS\n");
}
#endif

#ifdef ARCH_TEST_TIMEBASE
static void test_timebase(void)
{
    timer_init();
    assert(pic_get_mask() == 0xFFFE);
    assert(timer_get_ticks() == 0);
    assert(timer_get_ms() == 0);
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));

    cpu_enable_interrupts();
    u64 milliseconds = timer_get_ms();
    assert(read_rflags() & RFLAGS_INTERRUPT_ENABLE);
    u64 ticks;
    do {
        assert(arch_test_irq_wakeup());
        u64 previous_ms = milliseconds;
        u64 flags = cpu_irq_save();
        ticks = timer_get_ticks();
        milliseconds = timer_get_ms();
        cpu_irq_restore(flags);

        assert(milliseconds >= previous_ms);
        /* Independent short-run reference for the programmed divisor of 1193. */
        assert(ticks < 1000000);
        assert(milliseconds == ticks * 1193000ULL / 1193182ULL);
    } while (ticks < 7000);

    cpu_disable_interrupts();
    assert(irq_get_unhandled_mask() == 0);
    vga_write("PIT ticks=0x");
    vga_write_hex(ticks);
    vga_write(" ms=0x");
    vga_write_hex(milliseconds);
    vga_write("\nARCH_TEST timebase PASS\n");
}
#endif

#ifdef ARCH_TEST_SLEEP
static void check_sleep(u32 duration)
{
    u64 start_ticks = timer_get_ticks();
    u64 start_ms = timer_get_ms();
    bool start_if = (read_rflags() & RFLAGS_INTERRUPT_ENABLE) != 0;
    sleep_ms(duration);
    bool end_if = (read_rflags() & RFLAGS_INTERRUPT_ENABLE) != 0;
    u64 end_ms = timer_get_ms();
    u64 end_ticks = timer_get_ticks();

    kprintf("sleep %u ms: ms %lu->%lu ticks %lu->%lu IF %d->%d\n", duration, start_ms, end_ms,
            start_ticks, end_ticks, start_if, end_if);
    assert(start_if && end_if);
    assert(end_ms >= start_ms && end_ms - start_ms >= duration);
    assert(duration == 0 || end_ticks > start_ticks);
}

static void test_sleep(void)
{
    sleep_ms(0);
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    vga_write("sleep 0 ms before timer init: IF 0->0\n");

    timer_init();
    assert(pic_get_mask() == 0xFFFE);
    cpu_enable_interrupts();
    check_sleep(0);
    for (u32 run = 0; run < 3; run++) {
        check_sleep(1);
        check_sleep(10);
        check_sleep(100);
    }
    cpu_disable_interrupts();
    assert(irq_get_unhandled_mask() == 0);
    vga_write("ARCH_TEST sleep PASS\n");
}
#endif

/* Assembly falls through here if an expected fatal instruction did not fault. */
void arch_test_unexpected_return(void) __noreturn;
void arch_test_unexpected_return(void)
{
    panic("ARCH_TEST FAIL: expected CPU exception did not occur");
}

void arch_selftest_run(void)
{
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
#if defined(ARCH_TEST_SMOKE)
    vga_write("ARCH_TEST smoke PASS\n");
    cpu_halt_forever();
#elif defined(ARCH_TEST_PIC)
    test_pic_masks();
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    vga_write("ARCH_TEST pic PASS\n");
    cpu_halt_forever();
#elif defined(ARCH_TEST_PIT)
    test_pit();
    cpu_halt_forever();
#elif defined(ARCH_TEST_KEYBOARD)
    test_keyboard();
    cpu_halt_forever();
#elif defined(ARCH_TEST_TIMEBASE)
    test_timebase();
    cpu_halt_forever();
#elif defined(ARCH_TEST_SLEEP)
    test_sleep();
    cpu_halt_forever();
#elif defined(ARCH_TEST_SLEEP_IF_OFF)
    timer_init();
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    sleep_ms(1);
    panic("ARCH_TEST sleep-if-off FAIL: sleep returned");
#elif defined(ARCH_TEST_SLEEP_UNINITIALIZED)
    assert(pic_get_mask() == 0xFFFF);
    cpu_enable_interrupts();
    assert(read_rflags() & RFLAGS_INTERRUPT_ENABLE);
    sleep_ms(1);
    panic("ARCH_TEST sleep-uninitialized FAIL: sleep returned");
#elif defined(ARCH_TEST_UD)
    show_trigger("ud", arch_test_ud_fault);
    arch_test_ud();
#elif defined(ARCH_TEST_GP)
    check_gp_selector();
    show_trigger("gp", arch_test_gp_fault);
    arch_test_gp(TEST_GP_SELECTOR);
#elif defined(ARCH_TEST_PF)
    check_unmapped_test_page();
    show_trigger("pf", arch_test_pf_fault);
    arch_test_pf(TEST_PF_ADDRESS);
#elif defined(ARCH_TEST_DF)
    check_gp_selector();
    vga_write("ARCH_TEST df: disable GP gate, then load invalid selector\n");
    idt_test_disable_gp_gate();
    arch_test_gp(TEST_GP_SELECTOR);
#elif defined(ARCH_TEST_DF_STACK)
    check_unmapped_test_page();
    vga_write("ARCH_TEST df-stack: push on unmapped stack, RSP=0x");
    vga_write_hex(TEST_DF_STACK_POINTER);
    vga_write("\n");
    arch_test_df_stack(TEST_DF_STACK_POINTER);
#elif defined(ARCH_TEST_PANIC_REENTRY)
    panic_begin();
    assert(!(read_rflags() & RFLAGS_INTERRUPT_ENABLE));
    vga_write("ARCH_TEST panic-reentry: first entry, IF=0\n");
    panic("ARCH_TEST FAIL: second panic reached console output");
#else
#error "ARCH_SELFTEST requires a supported test selection"
#endif
}

#endif
