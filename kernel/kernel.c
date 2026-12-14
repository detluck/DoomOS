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
#include "keyboard.h"
#include "shell.h"

#ifdef ARCH_SELFTEST
#include "arch/selftest.h"
#endif

extern void run_heap_tests(void);
extern void run_pmm_tests(void);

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
    const struct multiboot_tag_framebuffer *fb = multiboot_get_framebuffer();
    if (fb) {
        vga_fb_init(fb->addr, fb->pitch);
    }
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
    keyboard_init();
    cpu_enable_interrupts();
    vga_set_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);
    vga_putchar('\n');
    shell_run();
#else
    vga_set_color(VGA_COLOR_YELLOW, VGA_COLOR_BLACK);
    vga_write("\n--- RUNNING IN-KERNEL TESTS ---\n");

    run_pmm_tests();
    run_heap_tests();

    vga_set_color(VGA_COLOR_GREEN, VGA_COLOR_BLACK);
    vga_write("--- ALL TESTS PASSED! ---\n");

    /* Automatically shut down QEMU when tests succeed */
    outw(0xF4, 0x10);
    cpu_halt_forever();
#endif
#endif
}
