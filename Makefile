CC = gcc
LD = ld
AS = nasm
# Compiler flags for freestanding 64-bit kernel
CFLAGS = -m64 -march=x86-64 -ffreestanding -fno-stack-protector -mno-red-zone -mgeneral-regs-only -Wall -Wextra -nostdlib -O2 -mcmodel=kernel -fno-pie -fno-pic -Ikernel/include
ASFLAGS = -f elf64
LDFLAGS = -n -T linker.ld --no-warn-rwx-segments -z max-page-size=0x1000

BUILD_DIR = build

# Architecture self-tests run in isolated, compiler-specific builds only.
ARCH_TEST ?=
ARCH_TEST_NAMES = smoke ud gp pf df df-stack panic-reentry pic pit timebase \
                  sleep sleep-if-off sleep-uninitialized keyboard
ARCH_TEST_DEFINE_smoke = ARCH_TEST_SMOKE
ARCH_TEST_DEFINE_ud = ARCH_TEST_UD
ARCH_TEST_DEFINE_gp = ARCH_TEST_GP
ARCH_TEST_DEFINE_pf = ARCH_TEST_PF
ARCH_TEST_DEFINE_df = ARCH_TEST_DF
ARCH_TEST_DEFINE_df-stack = ARCH_TEST_DF_STACK
ARCH_TEST_DEFINE_panic-reentry = ARCH_TEST_PANIC_REENTRY
ARCH_TEST_DEFINE_pic = ARCH_TEST_PIC
ARCH_TEST_DEFINE_pit = ARCH_TEST_PIT
ARCH_TEST_DEFINE_timebase = ARCH_TEST_TIMEBASE
ARCH_TEST_DEFINE_sleep = ARCH_TEST_SLEEP
ARCH_TEST_DEFINE_sleep-if-off = ARCH_TEST_SLEEP_IF_OFF
ARCH_TEST_DEFINE_sleep-uninitialized = ARCH_TEST_SLEEP_UNINITIALIZED
ARCH_TEST_DEFINE_keyboard = ARCH_TEST_KEYBOARD

ifneq ($(strip $(ARCH_TEST)),)
ifneq ($(words $(ARCH_TEST)),1)
$(error Select exactly one ARCH_TEST from: $(ARCH_TEST_NAMES))
endif
ifneq ($(filter $(ARCH_TEST_NAMES),$(strip $(ARCH_TEST))),$(strip $(ARCH_TEST)))
$(error Unknown ARCH_TEST '$(ARCH_TEST)'; choose: $(ARCH_TEST_NAMES))
endif
ifeq ($(RUN_TESTS),1)
$(error ARCH_TEST and RUN_TESTS=1 are separate boot modes)
endif
override BUILD_DIR := build/arch-tests/$(notdir $(firstword $(CC)))/$(strip $(ARCH_TEST))
ARCH_TEST_FLAGS = -DARCH_SELFTEST -D$(ARCH_TEST_DEFINE_$(strip $(ARCH_TEST)))
endif

ISO_DIR = $(BUILD_DIR)/isodir

# Recursively find files: $(call rwildcard,directory,pattern)
rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) $(filter $(subst *,%,$2),$d))

# Source files
BOOT_ASM_SRC = boot/header.asm boot/boot.asm
ARCH_ASM_SRC = $(filter-out kernel/arch/selftest_asm.asm,$(wildcard kernel/arch/*.asm))
C_SRC = $(filter-out kernel/arch/selftest.c,$(call rwildcard,kernel,*.c))
ifneq ($(strip $(ARCH_TEST)),)
ARCH_ASM_SRC += kernel/arch/selftest_asm.asm
C_SRC += kernel/arch/selftest.c
endif

# Object files
BOOT_ASM_OBJ = $(patsubst boot/%.asm, $(BUILD_DIR)/%.o, $(BOOT_ASM_SRC))
ARCH_ASM_OBJ = $(patsubst kernel/arch/%.asm, $(BUILD_DIR)/asm/arch/%.o, $(ARCH_ASM_SRC))
ASM_OBJ = $(BOOT_ASM_OBJ) $(ARCH_ASM_OBJ)
C_OBJ = $(patsubst kernel/%.c, $(BUILD_DIR)/%.o, $(C_SRC))

# Kernel integration tests
KERNEL_TEST_SRC = tests/test_pmm.c tests/test_heap.c tests/test_ata.c
KERNEL_TEST_OBJ = $(patsubst tests/%.c, $(BUILD_DIR)/tests/%.o, $(KERNEL_TEST_SRC))

# Host unit tests
HOST_TESTS = string list vsnprintf irq timer keyboard
HOST_TEST_BIN = $(addprefix $(BUILD_DIR)/host_test_, $(HOST_TESTS))

ifeq ($(RUN_TESTS),1)
CFLAGS += -DRUN_TESTS
C_OBJ += $(KERNEL_TEST_OBJ)
endif

KERNEL_BIN = $(BUILD_DIR)/kernel.bin
KERNEL_ISO = $(BUILD_DIR)/kernel.iso

HOST_CC ?= gcc

.PHONY: all run run-iso iso clean test host-test test-kernel run-tests debug-tests format format-check lint
.PHONY: run-arch-test test-keyboard

all: $(KERNEL_BIN)

# Assemble NASM files
$(BUILD_DIR)/%.o: boot/%.asm
	@mkdir -p $(BUILD_DIR)
	$(AS) $(ASFLAGS) $< -o $@

# Assemble kernel architecture NASM files separately from C objects
$(BUILD_DIR)/asm/arch/%.o: kernel/arch/%.asm
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

# Compile C files
$(BUILD_DIR)/arch/timer.o: kernel/arch/pit_time.h kernel/include/arch/timer.h kernel/include/arch/cpu.h

$(BUILD_DIR)/%.o: kernel/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ARCH_TEST_FLAGS) -c $< -o $@

# Link 64-bit ELF kernel binary
$(KERNEL_BIN): $(ASM_OBJ) $(C_OBJ)
	$(LD) $(LDFLAGS) -o $@ $^

# Create bootable ISO with GRUB
iso: $(KERNEL_BIN)
	@mkdir -p $(ISO_DIR)/boot/grub
	cp $(KERNEL_BIN) $(ISO_DIR)/boot/kernel.bin
	cp boot/grub.cfg $(ISO_DIR)/boot/grub/grub.cfg
	grub-mkrescue -o $(KERNEL_ISO) $(ISO_DIR)

# Test disk: 64 MiB, formatted as FAT32 (sector 0 gets the 0x55AA signature).
# The ATA tests expect exactly 131072 sectors (TEST_DISK_SECTORS in tests/test_ata.c).
DISK_IMG := $(BUILD_DIR)/disk.img
# -boot d: boot the CD first, because the formatted disk now looks bootable to the BIOS.
QEMU_DISK = -boot d -drive file=$(DISK_IMG),format=raw,if=ide,index=0

$(DISK_IMG):
	@mkdir -p $(dir $@)
	truncate -s 64M $@
	mkfs.fat -F 32 $@

# Run GRUB bootable ISO in QEMU (Multiboot 2)
run: iso $(DISK_IMG)
	qemu-system-x86_64 -cdrom $(KERNEL_ISO) $(QEMU_DISK)

run-iso: run

# Example: make run-arch-test ARCH_TEST=pf CC=clang
run-arch-test:
ifeq ($(strip $(ARCH_TEST)),)
	$(error run-arch-test requires ARCH_TEST: $(ARCH_TEST_NAMES))
else
	$(MAKE) iso ARCH_TEST=$(ARCH_TEST)
	qemu-system-x86_64 -cdrom $(KERNEL_ISO) -no-reboot -no-shutdown
endif

# Host unit tests
HOST_TEST_CFLAGS = -Wall -Wextra -fno-builtin -Ikernel/include \
                   -Wno-memset-transposed-args \
                   -Wno-stringop-truncation \
                   -Wno-stringop-overread \
                   -Wno-format-truncation \
                   -Wno-format

# String tests: link the actual kernel string implementation
$(BUILD_DIR)/host_test_string: tests/test_string.c kernel/lib/string.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $^ -o $@

# List tests: header-only implementation
$(BUILD_DIR)/host_test_list: tests/test_list.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $^ -o $@

# Formatter tests: link the actual kernel vsnprintf implementation
$(BUILD_DIR)/host_test_vsnprintf: tests/test_vsnprintf.c kernel/lib/vsnprintf.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_TEST_CFLAGS) $^ -o $@

# IRQ tests: real dispatch/PIC code with test-local CPU and port I/O replacements
$(BUILD_DIR)/host_test_irq: tests/test_irq.c kernel/arch/irq.c kernel/arch/pic.c \
                          kernel/arch/interrupts.c \
                          $(wildcard tests/support/irq/arch/*.h kernel/include/arch/*.h) \
                          kernel/include/types.h kernel/include/defs.h kernel/include/drivers/vga.h \
                          kernel/include/lib/assert.h kernel/include/lib/log.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -Itests/support/irq $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

# Keyboard tests: real driver with stubbed IRQ/PIC/port I/O
$(BUILD_DIR)/host_test_keyboard: tests/test_keyboard.c kernel/drivers/keyboard.c \
                                kernel/include/keyboard.h kernel/include/uapi/input-event-codes.h \
                                $(wildcard tests/support/irq/arch/*.h kernel/include/arch/*.h) \
                                kernel/include/types.h kernel/include/defs.h kernel/include/lib/assert.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -Itests/support/irq $(HOST_TEST_CFLAGS) $(filter %.c,$^) -o $@

# Timer conversion tests use the same arithmetic as the PIT driver.
$(BUILD_DIR)/host_test_timer: tests/test_timer.c kernel/arch/pit_time.h kernel/include/types.h
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_TEST_CFLAGS) -Ikernel/arch $< -o $@

# Compile kernel integration tests
$(BUILD_DIR)/tests/%.o: tests/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Run all host tests
test-host: $(HOST_TEST_BIN)
	@for test in $(HOST_TEST_BIN); do \
		printf "\nRunning %s...\n" "$$test"; \
		if ./$$test; then \
			printf '\033[0;32m[PASS] %s\033[0m\n' "$$test"; \
		else \
			status=$$?; \
			printf '\033[0;31m[FAIL] %s (exit code: %d)\033[0m\n' "$$test" "$$status"; \
			exit $$status; \
		fi; \
	done
	@printf '\n\033[0;32mAll host tests passed!\033[0m\n'

# Run everything: host unit tests first, then headless kernel tests in QEMU
test: test-host test-kernel test-keyboard

test-keyboard:
	$(MAKE) iso ARCH_TEST=keyboard
	python3 tests/qemu_keyboard.py build/arch-tests/$(notdir $(firstword $(CC)))/keyboard/kernel.iso

# Headless kernel-level tests (CI): expects QEMU exit code 33 (isa-debug-exit 0x10)
test-kernel: $(DISK_IMG)
	$(MAKE) BUILD_DIR=build-test iso RUN_TESTS=1
	timeout 60s qemu-system-x86_64 -cdrom build-test/kernel.iso $(QEMU_DISK) -display none -no-reboot \
		-device isa-debug-exit,iobase=0xf4,iosize=0x04 \
		-d int,cpu_reset -D build-test/qemu.log; \
	status=$$?; \
	if [ $$status -ne 33 ]; then \
		printf '\033[0;31m[FAIL] Kernel tests failed (QEMU exit code %s, expected 33)\033[0m\n' "$$status"; \
		grep -m1 -A22 check_exception build-test/qemu.log; \
		rip=$$(grep -m1 -oE 'IP=0008:[0-9a-f]+' build-test/qemu.log | cut -d: -f2); \
		[ -n "$$rip" ] && addr2line -f -e build-test/kernel.bin 0x$$rip; \
		exit 1; \
	fi; \
	printf '\033[0;32m[PASS] Kernel tests passed!\033[0m\n'

# Show the kernel tests in a QEMU window (VGA output visible), VM stays up after a crash
run-tests: $(DISK_IMG)
	$(MAKE) BUILD_DIR=build-test iso RUN_TESTS=1
	qemu-system-x86_64 -cdrom build-test/kernel.iso $(QEMU_DISK) -no-reboot -no-shutdown

# Same build, headless, writes a CPU exception log and prints the first entries
debug-tests: $(DISK_IMG)
	$(MAKE) BUILD_DIR=build-test iso RUN_TESTS=1
	-timeout 20s qemu-system-x86_64 -cdrom build-test/kernel.iso $(QEMU_DISK) -display none -no-reboot \
		-no-shutdown -d int,cpu_reset -D build-test/qemu.log
	@tail -40 build-test/qemu.log

# Code formatting (in-place)
format:
	find kernel tests -type f \( -name '*.c' -o -name '*.h' \) -exec clang-format -i {} +

# Code formatting check (dry-run for CI)
format-check:
	find kernel tests -type f \( -name '*.c' -o -name '*.h' \) -exec clang-format --dry-run --Werror {} +

# Static analysis
lint:
	cppcheck --enable=all \
	         --force \
	         --inconclusive \
	         --check-level=exhaustive \
	         --std=c11 \
	         --error-exitcode=1 \
	         --inline-suppr \
	         --suppress=missingIncludeSystem \
	         --suppress=unusedFunction \
	         --suppress=staticFunction \
	         --suppress=checkersReport \
	         --suppress=unmatchedSuppression \
	         -Ikernel/include \
	         kernel/

clean:
	rm -rf $(BUILD_DIR) build-test
