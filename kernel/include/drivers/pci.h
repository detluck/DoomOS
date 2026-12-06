#pragma once

#include "types.h"

struct pci_device {
    u8 bus;
    u8 dev;
    u8 func;
    u16 vendor_id;
    u16 device_id;
    u8 revision;
    u8 prog_if;
    u8 class;
    u8 subclass;
    u8 header_type;
    u8 irq_line;
    u8 irq_pin;
};

enum pci_bar_type {
    PCI_BAR_NONE,
    PCI_BAR_IO,
    PCI_BAR_MEM
};

struct pci_bar {
    enum pci_bar_type type;
    u64 base;
    bool prefetchable; // memory only
    bool is_64bit;     // memory only
};

void pci_scan(void);
size_t pci_device_count();
const struct pci_device *pci_find_class(u8 class, u8 subclass);
const struct pci_device *pci_find_device(u16 vendor_id, u16 device_id);

struct pci_bar pci_read_bar(const struct pci_device *dev, u8 index);
void pci_enable(const struct pci_device *dev, u16 flags);

void pci_dump(void);
void pci_bar_dump(const struct pci_bar *bar);
void pci_dump_all_bars(void);
