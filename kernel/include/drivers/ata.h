#pragma once

#include "types.h"

enum ata_drive_type {
    ATA_TYPE_NONE = 0,
    ATA_TYPE_PATA,
    ATA_TYPE_PATAPI,
    ATA_TYPE_SATA,
};

struct ata_channel {
    u16 io_base;    // 0x1F0 (Primary) or 0x170 (Secondary)
    u16 ctrl_base;  // 0x3F6 (Primary) or 0x376 (Secondary)
    u16 bmide_base; // Bus Master IDE base from PCI BAR4
    u8 irq;         // 14 (Primary) or 15 (Secondary)
    bool nien;      // True when interrupts are disabled on this channel
};

struct ata_drive {
    bool present;
    enum ata_drive_type type;
    u8 channel_idx;   // 0 = Primary, 1 = Secondary
    u8 drive_idx;     // 0 = Master (0xA0), 1 = Slave (0xB0)
    bool lba48;       // True if 48-bit LBA supported
    u64 sector_count; // Total addressable sectors
    char model[41];   // Null-terminated ASCII model string from IDENTIFY
};

void ata_init(void);
size_t ata_drive_count(void);
const struct ata_drive *ata_get_drive(size_t index);
void ata_dump(void);
void ata_dump_devices(void);

int ata_read_sectors(const struct ata_drive *drive, u64 lba, u8 count, void *buffer);
int ata_write_sectors(const struct ata_drive *drive, u64 lba, u8 count, const void *buffer);
