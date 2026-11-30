#include "drivers/pci.h"
#include "arch/io.h"
#include "lib/kprintf.h"

#define LOG_SCOPE "PCI"
#include "lib/log.h"

#define PCI_DEVICES_MAX_COUNT 128
#define PCI_WRITE_PORT 0xCF8
#define PCI_READ_PORT 0xCFC

#define PCI_BUS_MAX_COUNT 256
#define PCI_DEV_MAX_ON_BUS 32

#define PCI_BUS_SHIFT 16
#define PCI_DEV_SHIFT 11
#define PCI_FUNC_SHIFT 8
#define PCI_DWORD_MASK 0xFC
#define PCI_ACTIVATION_SHIFT 31

#define PCI_VENDOR_NONE 0xFFFF
#define PCI_HEADER_TYPE_MASK 0x7F
#define PCI_HEADER_MULTIFUNCTION 0x80
#define PCI_HEADER_TYPE_0 0x00
#define PCI_HEADER_TYPE_1 0x01

#define PCI_REG_VENDOR 0
#define PCI_REG_CLASS 0x08
#define PCI_REG_HEADER 0x0E
#define PCI_REG_IRQ 0x3C

#define PCI_MAX_BAR_COUNT_TYPE_0 5
#define PCI_MAX_BAR_COUNT_TYPE_1 1
#define PCI_INDEX_TO_BAR(i) (0x10 + 4 * (i))
#define PCI_BAR_SPACE_TYPE_MASK 0x1
#define PCI_BAR_NONE 0
#define PCI_BAR_SPACE_TYPE_IO 1
#define PCI_BAR_SPACE_TYPE_MEM 0
#define PCI_BAR_IO_PORT_MASK (~0x3U)
#define PCI_BAR_MEM_WIDTH_MASK 0x3
#define PCI_BAR_MEM_BASE_MASK (~0xFU)
#define PCI_BAR_MEM_32 0x0
#define PCI_BAR_MEM_64 0x2
#define PCI_BAR_MEM_OLD 0x1
#define PCI_BAR_MEM_RESERVED 0x3
#define PCI_BAR_MEM_PREFETCHABLE_MASK (1U << 3)

#define WORD_MASK 0xFFFF
#define BYTE_MASK 0xFF
#define DWORD_SHIFT 32
#define WORD_SHIFT 16
#define BYTE_SHIFT 8

static struct pci_device devices[PCI_DEVICES_MAX_COUNT];
static size_t count;
static bool initialized = false;

static char *pci_bar_type_to_string(enum pci_bar_type type)
{
    switch (type) {
    case PCI_BAR_NONE:
        return "None";
        break;
    case PCI_BAR_IO:
        return "IO";
        break;
    case PCI_BAR_MEM:
        return "Memory";
        break;
    }
    return "";
}

static u32 pci_config_read32(u8 bus, u8 dev, u8 func, u8 offset)
{
    u32 address = ((u32) bus << PCI_BUS_SHIFT) | ((u32) dev << PCI_DEV_SHIFT) |
                  ((u32) func << PCI_FUNC_SHIFT) | (offset & PCI_DWORD_MASK) |
                  (1u << PCI_ACTIVATION_SHIFT);
    outl(PCI_WRITE_PORT, address);
    return inl(PCI_READ_PORT);
}

static u16 pci_config_read16(u8 bus, u8 dev, u8 func, u8 offset)
{
    return (u16) ((pci_config_read32(bus, dev, func, offset) >> ((offset & 2) * 8)) & WORD_MASK);
}

static u8 pci_config_read8(u8 bus, u8 dev, u8 func, u8 offset)
{
    return (u8) ((pci_config_read32(bus, dev, func, offset) >> ((offset & 3) * 8)) & BYTE_MASK);
}

static void pci_record_function(u8 bus, u8 dev, u8 func)
{
    if (count == PCI_DEVICES_MAX_COUNT) {
        pr_warn("PCI devices list is full, aborting adding one more device");
        return;
    }
    u32 vendor_device = pci_config_read32(bus, dev, func, PCI_REG_VENDOR);
    u32 class_sub_prog_rev = pci_config_read32(bus, dev, func, PCI_REG_CLASS);
    u8 header_type = pci_config_read8(bus, dev, func, PCI_REG_HEADER);
    u16 irq = pci_config_read16(bus, dev, func, PCI_REG_IRQ);
    struct pci_device device = {0};
    device.bus = bus;
    device.dev = dev;
    device.func = func;
    device.vendor_id = (u16) (vendor_device & WORD_MASK);
    device.device_id = (u16) ((vendor_device >> WORD_SHIFT) & WORD_MASK);
    device.revision = (u8) (class_sub_prog_rev & BYTE_MASK);
    device.prog_if = (u8) ((class_sub_prog_rev >> BYTE_SHIFT) & BYTE_MASK);
    device.subclass = (u8) ((class_sub_prog_rev >> WORD_SHIFT) & BYTE_MASK);
    device.class = (u8) ((class_sub_prog_rev >> (WORD_SHIFT + BYTE_SHIFT)) & BYTE_MASK);
    device.header_type = header_type & PCI_HEADER_TYPE_MASK;
    device.irq_line = (u8) (irq & BYTE_MASK);
    device.irq_pin = (u8) ((irq >> BYTE_SHIFT) & BYTE_MASK);
    devices[count] = device;
    count++;
}

static u16 pci_vendor_id(u8 bus, u8 dev, u8 func)
{
    return pci_config_read16(bus, dev, func, PCI_REG_VENDOR);
}

static u8 pci_header_type(u8 bus, u8 dev, u8 func)
{
    return pci_config_read8(bus, dev, func, PCI_REG_HEADER);
}

static void pci_check_device(u8 bus, u8 dev)
{
    u8 func = 0;
    u16 vendor = pci_vendor_id(bus, dev, func);
    if (vendor == PCI_VENDOR_NONE) {
        return;
    }
    pci_record_function(bus, dev, func);
    u8 header = pci_header_type(bus, dev, func);
    if ((header & PCI_HEADER_MULTIFUNCTION) != 0) {
        // It's a multi-function device, so check remaining functions
        for (func = 1; func < 8; func++) {
            if (pci_vendor_id(bus, dev, func) != PCI_VENDOR_NONE) {
                pci_record_function(bus, dev, func);
            }
        }
    }
}

void pci_scan(void)
{
    if (initialized) {
        return;
    }
    for (u16 bus = 0; bus < PCI_BUS_MAX_COUNT; bus++) {
        for (u8 dev = 0; dev < PCI_DEV_MAX_ON_BUS; dev++) {
            pci_check_device((u8) bus, dev);
        }
    }
    initialized = true;
}

size_t pci_device_count()
{
    return count;
}

const struct pci_device *pci_find_class(u8 class, u8 subclass)
{
    for (size_t i = 0; i < count; i++) {
        if (devices[i].class == class && devices[i].subclass == subclass) {
            return &devices[i];
        }
    }
    return NULL;
}

const struct pci_device *pci_find_device(u16 vendor_id, u16 device_id)
{
    for (size_t i = 0; i < count; i++) {
        if (devices[i].vendor_id == vendor_id && devices[i].device_id == device_id) {
            return &devices[i];
        }
    }
    return NULL;
}

void pci_dump(void)
{
    for (size_t i = 0; i < count; i++) {
        struct pci_device dev = devices[i];
        kprintf("%d bus, vendor_id: %d, device_id %d, class %d, subclass %d\n", dev.bus,
                dev.vendor_id, dev.device_id, dev.class, dev.subclass);
    }
}

struct pci_bar pci_read_bar(const struct pci_device *dev, u8 index)
{
    struct pci_bar bar = {0};
    if (!dev) {
        return bar;
    }

    u8 max_index;
    if (dev->header_type == PCI_HEADER_TYPE_0) {
        max_index = PCI_MAX_BAR_COUNT_TYPE_0;
    } else if (dev->header_type == PCI_HEADER_TYPE_1) {
        max_index = PCI_MAX_BAR_COUNT_TYPE_1;
    } else {
        pr_err("Header type %d has no bars", dev->header_type);
        return bar;
    }

    if (index > max_index) {
        pr_err("Index %d is out of range, max. %d", index, max_index);
        return bar;
    }

    u32 config = pci_config_read32(dev->bus, dev->dev, dev->func, PCI_INDEX_TO_BAR(index));
    if (config == 0) {
        bar.type = PCI_BAR_NONE;
        return bar;
    }

    if ((config & PCI_BAR_SPACE_TYPE_MASK) == PCI_BAR_SPACE_TYPE_IO) {
        bar.type = PCI_BAR_IO;
        bar.base = (u64) (config & PCI_BAR_IO_PORT_MASK);
        return bar;
    }

    bar.type = PCI_BAR_MEM;
    bar.prefetchable = (config & PCI_BAR_MEM_PREFETCHABLE_MASK) != 0;
    u8 width = (u8) ((config >> 1) & PCI_BAR_MEM_WIDTH_MASK);

    if (width == PCI_BAR_MEM_32) {
        bar.is_64bit = false;
        bar.base = (u64) (config & PCI_BAR_MEM_BASE_MASK);
    } else if (width == PCI_BAR_MEM_64) {
        if (index + 1 > max_index) {
            pr_err("64-bit BAR at index %d exceeds max BAR index %d", index, max_index);
            bar.type = PCI_BAR_NONE;
            return bar;
        }
        u32 bar_high =
            pci_config_read32(dev->bus, dev->dev, dev->func, PCI_INDEX_TO_BAR(index + 1));
        u32 bar_low = config & PCI_BAR_MEM_BASE_MASK;
        bar.is_64bit = true;
        bar.base = ((u64) bar_high << DWORD_SHIFT) | bar_low;
    } else if (width == PCI_BAR_MEM_OLD) {
        pr_err("Deprecated memory type for index %d", index);
        bar.type = PCI_BAR_NONE;
    } else {
        pr_err("Reserved memory type on BAR index %d", index);
        bar.type = PCI_BAR_NONE;
    }

    return bar;
}

void pci_bar_dump(const struct pci_bar *bar)
{
    kprintf("1. Type: %s\n", pci_bar_type_to_string(bar->type));
    kprintf("2. Base: %lu\n", bar->base);
    kprintf("3. Is 64 Bit: %d\n", bar->is_64bit);
    kprintf("4. Is Prefetchable: %d\n", bar->prefetchable);
}

void pci_dump_all_bars(void)
{
    for (size_t i = 0; i < count; i++) {
        const struct pci_device *dev = &devices[i];
        u8 max_bars = (dev->header_type == PCI_HEADER_TYPE_0)   ? 6
                      : (dev->header_type == PCI_HEADER_TYPE_1) ? 2
                                                                : 0;

        kprintf("Bus %d, dev %d, func %d (%x:%x):\n", dev->bus, dev->dev, dev->func, dev->vendor_id,
                dev->device_id);

        for (u8 idx = 0; idx < max_bars; idx++) {
            struct pci_bar bar = pci_read_bar(dev, idx);
            if (bar.type == PCI_BAR_NONE) {
                continue;
            }

            kprintf("  BAR%d: \n", idx);
            pci_bar_dump(&bar);

            if (bar.type == PCI_BAR_MEM && bar.is_64bit) {
                idx++; // skip upper 32-bit half of 64-bit BAR
            }
        }
    }
}
