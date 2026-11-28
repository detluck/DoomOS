#pragma once

#include "types.h"

struct pci_device {
    u8 bus;
    u8 dev;
    u8 func;
    u16 vendor_id;
    u16 device_id;
    u8 class_code;
    u8 subclass;
    u8 prog_if;
    u8 revision;
    u8 header_type;
    u8 irq_line;
};

enum pci_bar_type {
    PCI_BAR_NONE,
    PCI_BAR_IO,
    PCI_BAR_MEM
};

struct pci_bar {
    enum pci_bar_type type;
    u64 base;
    u64 size;
    bool prefetchable; // memory only
    bool is_64bit;     // memory only
};

u32 pci_config_read32(u8 bus, u8 dev, u8 func, u8 offset);
u16 pci_config_read16(u8 bus, u8 dev, u8 func, u8 offset);
u8 pci_config_read8(u8 bus, u8 dev, u8 func, u8 offset);

void pci_config_write32(u8 bus, u8 dev, u8 func, u8 offset, u32 value);
void pci_config_write16(u8 bus, u8 dev, u8 func, u8 offset, u16 value);
void pci_config_write8(u8 bus, u8 dev, u8 func, u8 offset, u8 value);

void pci_scan(void);
size_t pci_device_count();
const struct pci_device *pci_get_device(size_t index);
const struct pci_device *pci_find_class(u8 class, u8 subclass);
const struct pci_device *pci_find_device(u16 vendor_id, u16 device_id);

struct pci_bar pci_read_bar(const struct pci_device *dev, u8 index);
void pci_enable(const struct pci_device *dev, u16 flags);

void pci_dump(void);
