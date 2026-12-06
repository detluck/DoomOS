#pragma once

#include "types.h"
#include "defs.h"

#define RFLAGS_INTERRUPT_ENABLE (1ULL << 9)

static __always_inline u64 read_cr2(void)
{
    u64 address;
    __asm__ volatile("mov %%cr2, %0" : "=r"(address) : : "memory");
    return address;
}

static inline void cpu_disable_interrupts(void)
{
    __asm__ volatile("cli" : : : "memory");
}

static inline __noreturn void cpu_halt_forever(void)
{
    for (;;) {
        __asm__ volatile("cli; hlt" : : : "memory");
    }
}

static inline u64 read_rflags(void)
{
    u64 flags;
    __asm__ volatile("pushfq; popq %0" : "=r"(flags) : : "memory");
    return flags;
}

static inline void cpu_enable_interrupts(void)
{
    __asm__ volatile("sti" : : : "memory");
}

/* Enter with IF clear so a pending IRQ can wake the immediately following HLT. */
static inline void cpu_enable_interrupts_and_halt(void)
{
    __asm__ volatile("sti; hlt" : : : "memory");
}

static inline u64 cpu_irq_save(void)
{
    u64 flags = read_rflags();
    cpu_disable_interrupts();
    return flags;
}

static inline void cpu_irq_restore(u64 flags)
{
    if (flags & RFLAGS_INTERRUPT_ENABLE) {
        cpu_enable_interrupts();
    } else {
        cpu_disable_interrupts();
    }
}
