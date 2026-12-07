#include "mm/vmm.h"
#include "drivers/vga.h"
#include "drivers/pci.h"
#include "drivers/ata.h"
#include "gdt.h"
#include "tss.h"
#include "idt.h"
#include "types.h"
#include "arch/io.h"
#include "arch/cpu.h"
#include "arch/timer.h"
#include "arch/pic.h"
#include "mm/multiboot2.h"
#include "mm/pmm.h"
#include "mm/heap.h"
#include "lib/assert.h"
#include "lib/kprintf.h"

#ifdef ARCH_SELFTEST
#include "arch/selftest.h"
#endif

extern void run_heap_tests(void);
extern void run_pmm_tests(void);

#if !defined(ARCH_SELFTEST) && !defined(RUN_TESTS)
static u8 ps2_read(void)
{
    while (!(inb(0x64) & 0x01))
        ;
    return inb(0x60);
}

static void print_scancode_set(void)
{
    outb(0x60, 0xF0);
    ps2_read(); // ACK
    outb(0x60, 0x00);
    ps2_read(); // ACK
    kprintf("scancode set reply: 0x%x\n", ps2_read());
}
#endif

void kernel_main(u64 magic, u64 mb2_info_adr)
{
    vga_init();

    vga_set_color(VGA_COLOR_YELLOW, VGA_COLOR_CYAN);
    vga_write("DoomOS 64-bit kernel initialized.\n");
    vga_write("VGA text driver online: 80x25, hardware cursor, scrolling.\n\n");

    gdt_init();
    tss_init();
    idt_init();

    if (!multiboot_init(magic, mb2_info_adr)) {
        panic("Failed to initialize Multiboot2: cannot detect physical memory!");
    }
    print_multiboot_mmap();

    pmm_init();
    pmm_test();
    vmm_init();
    vmm_test();
    idt_check_active();
    pic_init();
#ifdef ARCH_SELFTEST
    arch_selftest_run();
#else
    kmalloc_init();
    pci_scan();
    pci_dump_all_bars();
    ata_init();
    ata_dump_devices();

#ifndef RUN_TESTS
    timer_init();
    cpu_enable_interrupts();
    print_scancode_set(); // returned 0x41 - set 2
#else
    vga_set_color(VGA_COLOR_YELLOW, VGA_COLOR_BLACK);
    vga_write("\n--- RUNNING IN-KERNEL TESTS ---\n");

    run_pmm_tests();
    run_heap_tests();

    vga_set_color(VGA_COLOR_GREEN, VGA_COLOR_BLACK);
    vga_write("--- ALL TESTS PASSED! ---\n");

    /* Automatically shut down QEMU when tests succeed */
    outw(0xF4, 0x10);
#endif

    while (1) {
        __asm__ volatile("hlt");
    }
#endif
}
