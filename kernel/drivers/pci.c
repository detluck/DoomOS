#include "drivers/pci.h"
#include "arch/io.h"

#define PCI_DEVICES_MAX_COUNT 128

#define PCI_WRITE_PORT 0xCF8
#define PCI_READ_PORT 0xCFC

#define PCI_BUS_SHIFT 16
#define PCI_DEV_SHIFT 11
#define PCI_FUNC_SHIFT 8
#define PCI_DWORD_MASK 0xFC
#define PCI_ACTIVATION_SHIFT 31

static struct pci_device devices[PCI_DEVICES_MAX_COUNT];
static size_t count;
bool initialized = false;

u32 pci_config_read32(u8 bus, u8 dev, u8 func, u8 offset)
{
    u32 address = ((u32) bus << PCI_BUS_SHIFT) | ((u32) dev << PCI_DEV_SHIFT) |
                  ((u32) func << PCI_FUNC_SHIFT) | (offset & PCI_DWORD_MASK) |
                  (1u << PCI_ACTIVATION_SHIFT);
    outl(PCI_WRITE_PORT, address);
    return inl(PCI_READ_PORT);
}
