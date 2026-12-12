#include "drivers/ata.h"

#include "drivers/pci.h"
#include "arch/io.h"

#define LOG_SCOPE "ATA"
#include "lib/log.h"

#define ATA_SECTOR_SIZE 512
#define ATA_SECTOR_WORDS (ATA_SECTOR_SIZE / 2)
#define ATA_MAX_DRIVES 4
#define ATA_DRIVES_PRO_CHANNEL 2
#define ATA_MAX_CHANNELS 2
#define ATA_IDE_CLASS 0x01
#define ATA_IDE_SUBCLASS 0x01
#define ATA_PRIM_CHANNEL_INDEX 0
#define ATA_SEC_CHANNEL_INDEX 1

#define ATA_MODE_LEGACY_PRIMARY_MASK 0x01
#define ATA_MODE_LEGACY_SECONDARY_MASK 0x04
#define ATA_MODE_LEGACY 0

#define ATA_LEGACY_IO_BASE_PRIM 0x1F0
#define ATA_LEGACY_IO_BASE_SEC 0x170
#define ATA_LEGACY_CTRL_BASE_PRIM 0x3F6
#define ATA_LEGACY_CTRL_BASE_SEC 0x376
#define ATA_LEGACY_IRQ_PRIM 14
#define ATA_LEGACY_IRQ_SEC 15

#define ATA_BAR_INDEX_PRIM 0
#define ATA_BAR_INEDX_CTRL_PRIM 1
#define ATA_BAR_INDEX_SEC 2
#define ATA_BAR_INEDX_CTRL_SEC 3

#define ATA_CTL_NIEN (1 << 1)
#define ATA_CTL_IEN 0

#define ATA_REG_DATA 0x00
#define ATA_REG_SECCOUNT 0x02
#define ATA_REG_LBA_LO 0x03
#define ATA_REG_LBA_MID 0x04
#define ATA_REG_LBA_HI 0x05
#define ATA_REG_DRIVE 0x06
#define ATA_REG_STATUS 0x07
#define ATA_REG_COMMAND 0x07

#define ATA_CMD_READ_PIO 0x20
#define ATA_CMD_READ_PIO_EXT 0x24
#define ATA_CMD_WRITE_PIO 0x30
#define ATA_CMD_WRITE_PIO_EXT 0x34
#define ATA_CMD_CACHE_FLUSH 0xE7
#define ATA_CMD_CACHE_FLUSH_EXT 0xEA
#define ATA_CMD_IDENTIFY 0xEC

#define ATA_SR_BSY 0x80
#define ATA_SR_DF 0x20
#define ATA_SR_DRQ 0x08
#define ATA_SR_ERR 0x01
#define ATA_BUS_FLOATING 0xFF

#define ATA_DRIVE_MASTER 0xA0
#define ATA_DRIVE_SLAVE 0xB0
#define ATA_DRIVE_LBA28_MASTER 0xE0
#define ATA_DRIVE_LBA28_SLAVE 0xF0
#define ATA_DRIVE_LBA48_MASTER 0x40
#define ATA_DRIVE_LBA48_SLAVE 0x50
#define ATA_LBA28_HEAD_MASK 0x0F
#define ATA_LBA28_MAX_SECTORS 0x10000000ULL

#define ATA_DELAY_400NS_READS 4
#define ATA_POLL_TIMEOUT 1000000

#define ATA_PATAPI_SIG_MID 0x14
#define ATA_PATAPI_SIG_HI 0xEB
#define ATA_SATA_SIG_MID 0x3C
#define ATA_SATA_SIG_HI 0xC3

#define ATA_IDENTIFY_WORDS 256
#define ATA_ID_LBA28_SECTORS 60
#define ATA_ID_CMD_SET_2 83
#define ATA_ID_LBA48_BIT (1 << 10)
#define ATA_ID_LBA48_SECTORS 100
#define ATA_ID_MODEL_START 27
#define ATA_ID_MODEL_WORDS 20
#define ATA_MODEL_LEN 40

#define ATA_BYTES_PER_MIB (1024ULL * 1024ULL)

static struct ata_channel channels[ATA_MAX_CHANNELS];
static struct ata_drive drives[ATA_MAX_DRIVES];
static size_t device_count = 0;
static bool initialized = false;

static void ata_400ns_delay(const struct ata_channel *ch)
{
    for (int i = 0; i < ATA_DELAY_400NS_READS; i++) {
        inb(ch->ctrl_base);
    }
}

static int ata_poll(const struct ata_channel *ch, bool check_drq)
{
    ata_400ns_delay(ch);

    u8 status = inb(ch->io_base + ATA_REG_STATUS);
    u32 timeout = ATA_POLL_TIMEOUT;
    while ((status & ATA_SR_BSY) && --timeout) {
        status = inb(ch->io_base + ATA_REG_STATUS);
    }
    if (timeout == 0 || (status & (ATA_SR_ERR | ATA_SR_DF)))
        return -1;

    if (!check_drq)
        return 0;

    timeout = ATA_POLL_TIMEOUT;
    while (!(status & (ATA_SR_DRQ | ATA_SR_ERR | ATA_SR_DF)) && --timeout) {
        status = inb(ch->io_base + ATA_REG_STATUS);
    }
    if (timeout == 0 || (status & (ATA_SR_ERR | ATA_SR_DF)))
        return -1;

    return 0;
}

static void identify(u8 channel_idx, u8 drive_idx)
{
    if (device_count >= ATA_MAX_DRIVES)
        return;

    const struct ata_channel *ch = &channels[channel_idx];

    // Select Master or Slave
    outb(ch->io_base + ATA_REG_DRIVE, drive_idx == 0 ? ATA_DRIVE_MASTER : ATA_DRIVE_SLAVE);
    ata_400ns_delay(ch);

    // Clear Sector Count and LBA registers
    outb(ch->io_base + ATA_REG_SECCOUNT, 0);
    outb(ch->io_base + ATA_REG_LBA_LO, 0);
    outb(ch->io_base + ATA_REG_LBA_MID, 0);
    outb(ch->io_base + ATA_REG_LBA_HI, 0);

    // Send IDENTIFY DEVICE
    outb(ch->io_base + ATA_REG_COMMAND, ATA_CMD_IDENTIFY);

    ata_400ns_delay(ch);
    u8 status = inb(ch->io_base + ATA_REG_STATUS);
    if (status == 0)
        return; // No drive in this slot

    // Wait for BSY to clear
    u32 timeout = ATA_POLL_TIMEOUT;
    while ((status & ATA_SR_BSY) && --timeout) {
        status = inb(ch->io_base + ATA_REG_STATUS);
    }
    if (timeout == 0) {
        pr_err("ATA ch %u drv %u: IDENTIFY BSY timeout", channel_idx, drive_idx);
        return;
    }

    // Check for ATAPI / SATA signatures or errors
    u8 lba_mid = inb(ch->io_base + ATA_REG_LBA_MID);
    u8 lba_hi = inb(ch->io_base + ATA_REG_LBA_HI);

    if (lba_mid == ATA_PATAPI_SIG_MID && lba_hi == ATA_PATAPI_SIG_HI) {
        pr_info("ATA ch %u drv %u: PATAPI device (skipped)", channel_idx, drive_idx);
        return;
    }
    if (lba_mid == ATA_SATA_SIG_MID && lba_hi == ATA_SATA_SIG_HI) {
        pr_info("ATA ch %u drv %u: SATA device (skipped)", channel_idx, drive_idx);
        return;
    }
    if (lba_mid != 0 || lba_hi != 0 || (status & ATA_SR_ERR))
        return;

    // Wait for DRQ (or ERR)
    timeout = ATA_POLL_TIMEOUT;
    while (!(status & (ATA_SR_DRQ | ATA_SR_ERR)) && --timeout) {
        status = inb(ch->io_base + ATA_REG_STATUS);
    }
    if (timeout == 0 || (status & ATA_SR_ERR))
        return;

    u16 id[ATA_IDENTIFY_WORDS];
    for (int i = 0; i < ATA_IDENTIFY_WORDS; i++) {
        id[i] = inw(ch->io_base + ATA_REG_DATA);
    }

    // Fill struct ata_drive
    struct ata_drive *drv = &drives[device_count++];
    drv->present = true;
    drv->type = ATA_TYPE_PATA;
    drv->channel_idx = channel_idx;
    drv->drive_idx = drive_idx;
    drv->lba48 = (id[ATA_ID_CMD_SET_2] & ATA_ID_LBA48_BIT) != 0;

    if (drv->lba48) {
        drv->sector_count =
            (u64) id[ATA_ID_LBA48_SECTORS] | ((u64) id[ATA_ID_LBA48_SECTORS + 1] << 16) |
            ((u64) id[ATA_ID_LBA48_SECTORS + 2] << 32) | ((u64) id[ATA_ID_LBA48_SECTORS + 3] << 48);
    } else {
        drv->sector_count =
            (u64) id[ATA_ID_LBA28_SECTORS] | ((u64) id[ATA_ID_LBA28_SECTORS + 1] << 16);
    }

    // Model string: words 27-46, byte-swapped per 16-bit word
    for (int i = 0; i < ATA_ID_MODEL_WORDS; i++) {
        drv->model[i * 2] = (char) (id[ATA_ID_MODEL_START + i] >> 8);
        drv->model[i * 2 + 1] = (char) (id[ATA_ID_MODEL_START + i] & 0xFF);
    }
    drv->model[ATA_MODEL_LEN] = '\0';
    for (int i = ATA_MODEL_LEN - 1; i >= 0 && drv->model[i] == ' '; i--) {
        drv->model[i] = '\0';
    }
}
static struct ata_channel ata_read_from_bar(const struct pci_device *dev, u8 cmd_index,
                                            u8 ctrl_index)
{
    struct ata_channel ch = {0};
    if (!dev)
        return ch;
    struct pci_bar cmd = pci_read_bar(dev, cmd_index);
    if (cmd.type == PCI_BAR_IO) {
        ch.io_base = (u16) cmd.base;
    }
    struct pci_bar ctrl = pci_read_bar(dev, ctrl_index);
    if (ctrl.type == PCI_BAR_IO) {
        ch.ctrl_base = (u16) (ctrl.base + 2);
    }
    return ch;
}

static void ata_interrupts_disable(u16 port)
{
    outb(port, ATA_CTL_NIEN);
}

static void ata_interrupts_enable(u16 port)
{
    outb(port, ATA_CTL_IEN);
}

static void ata_get_devices(void)
{
    for (u8 ch = 0; ch < ATA_MAX_CHANNELS; ch++) {
        if (channels[ch].io_base == 0 || channels[ch].ctrl_base == 0)
            continue;

        if (inb(channels[ch].io_base + ATA_REG_STATUS) == ATA_BUS_FLOATING)
            continue; // floating bus: no drives on this channel

        ata_interrupts_disable(channels[ch].ctrl_base);
        for (u8 drv = 0; drv < ATA_DRIVES_PRO_CHANNEL; drv++) {
            identify(ch, drv);
        }
        ata_interrupts_enable(channels[ch].ctrl_base);
    }
}

void ata_init(void)
{
    if (initialized)
        return;

    const struct pci_device *dev = pci_find_class(ATA_IDE_CLASS, ATA_IDE_SUBCLASS);
    if (!dev) {
        pr_err("No ATA controller found on PCI");
        return;
    }
    // get primary channel
    if ((dev->prog_if & ATA_MODE_LEGACY_PRIMARY_MASK) == ATA_MODE_LEGACY) {
        struct ata_channel primary = {0};
        primary.io_base = (u16) ATA_LEGACY_IO_BASE_PRIM;
        primary.ctrl_base = (u16) ATA_LEGACY_CTRL_BASE_PRIM;
        primary.irq = ATA_LEGACY_IRQ_PRIM;
        channels[ATA_PRIM_CHANNEL_INDEX] = primary;
    } else {
        struct ata_channel prim_native =
            ata_read_from_bar(dev, ATA_BAR_INDEX_PRIM, ATA_BAR_INEDX_CTRL_PRIM);
        channels[ATA_PRIM_CHANNEL_INDEX] = prim_native;
    }
    // get secondary
    if ((dev->prog_if & ATA_MODE_LEGACY_SECONDARY_MASK) == ATA_MODE_LEGACY) {
        struct ata_channel sec = {0};
        sec.io_base = (u16) ATA_LEGACY_IO_BASE_SEC;
        sec.ctrl_base = (u16) ATA_LEGACY_CTRL_BASE_SEC;
        sec.irq = ATA_LEGACY_IRQ_SEC;
        channels[ATA_SEC_CHANNEL_INDEX] = sec;
    } else {
        struct ata_channel sec_native =
            ata_read_from_bar(dev, ATA_BAR_INDEX_SEC, ATA_BAR_INEDX_CTRL_SEC);
        channels[ATA_SEC_CHANNEL_INDEX] = sec_native;
    }

    initialized = true;
    // get devices

    ata_get_devices();
}

static const char *ata_type_str(enum ata_drive_type type)
{
    switch (type) {
    case ATA_TYPE_PATA:
        return "PATA";
    case ATA_TYPE_PATAPI:
        return "PATAPI";
    case ATA_TYPE_SATA:
        return "SATA";
    default:
        return "NONE";
    }
}

void ata_dump_devices(void)
{
    if (device_count == 0) {
        pr_info("No ATA drives found");
        return;
    }

    pr_info("Detected %lu ATA drive(s):", (u64) device_count);
    for (size_t i = 0; i < device_count; i++) {
        const struct ata_drive *d = &drives[i];
        u64 size_mib = (d->sector_count * ATA_SECTOR_SIZE) / ATA_BYTES_PER_MIB;
        pr_info("  [%lu] %s %s (%s): \"%s\" | %s | %lu sectors (%lu MiB)", (u64) i,
                d->channel_idx == ATA_PRIM_CHANNEL_INDEX ? "Primary" : "Secondary",
                d->drive_idx == 0 ? "Master" : "Slave", ata_type_str(d->type), d->model,
                d->lba48 ? "LBA48" : "LBA28", d->sector_count, size_mib);
    }
}

size_t ata_drive_count(void)
{
    return device_count;
}

const struct ata_drive *ata_get_drive(size_t index)
{
    if (index >= device_count) {
        return NULL;
    }
    return &drives[index];
}

static int ata_prepare_io(const struct ata_drive *drive, u64 lba, u8 count, bool is_write,
                          const struct ata_channel **out_ch)
{
    if (!drive || !drive->present || count == 0 || drive->type != ATA_TYPE_PATA)
        return -1;
    if (lba >= drive->sector_count || count > drive->sector_count - lba)
        return -1;
    if (!drive->lba48 && (lba + count) > ATA_LBA28_MAX_SECTORS)
        return -1;

    const struct ata_channel *ch = &channels[drive->channel_idx];
    if (ch->io_base == 0 || ch->ctrl_base == 0)
        return -1;

    ata_interrupts_disable(ch->ctrl_base);
    if (ata_poll(ch, false) != 0) {
        ata_interrupts_enable(ch->ctrl_base);
        return -1;
    }

    if (drive->lba48) {
        u8 drv_sel = drive->drive_idx == 0 ? ATA_DRIVE_LBA48_MASTER : ATA_DRIVE_LBA48_SLAVE;
        outb(ch->io_base + ATA_REG_DRIVE, drv_sel);
        ata_400ns_delay(ch);

        outb(ch->io_base + ATA_REG_SECCOUNT, 0);
        outb(ch->io_base + ATA_REG_LBA_LO, (u8) (lba >> 24));
        outb(ch->io_base + ATA_REG_LBA_MID, (u8) (lba >> 32));
        outb(ch->io_base + ATA_REG_LBA_HI, (u8) (lba >> 40));

        outb(ch->io_base + ATA_REG_SECCOUNT, count);
        outb(ch->io_base + ATA_REG_LBA_LO, (u8) lba);
        outb(ch->io_base + ATA_REG_LBA_MID, (u8) (lba >> 8));
        outb(ch->io_base + ATA_REG_LBA_HI, (u8) (lba >> 16));

        outb(ch->io_base + ATA_REG_COMMAND,
             is_write ? ATA_CMD_WRITE_PIO_EXT : ATA_CMD_READ_PIO_EXT);
    } else {
        u8 drv_sel = (drive->drive_idx == 0 ? ATA_DRIVE_LBA28_MASTER : ATA_DRIVE_LBA28_SLAVE) |
                     (u8) ((lba >> 24) & ATA_LBA28_HEAD_MASK);
        outb(ch->io_base + ATA_REG_DRIVE, drv_sel);
        ata_400ns_delay(ch);

        outb(ch->io_base + ATA_REG_SECCOUNT, count);
        outb(ch->io_base + ATA_REG_LBA_LO, (u8) lba);
        outb(ch->io_base + ATA_REG_LBA_MID, (u8) (lba >> 8));
        outb(ch->io_base + ATA_REG_LBA_HI, (u8) (lba >> 16));

        outb(ch->io_base + ATA_REG_COMMAND, is_write ? ATA_CMD_WRITE_PIO : ATA_CMD_READ_PIO);
    }

    *out_ch = ch;
    return 0;
}

int ata_read_sectors(const struct ata_drive *drive, u64 lba, u8 count, void *buffer)
{
    if (!buffer)
        return -1;

    const struct ata_channel *ch = NULL;
    if (ata_prepare_io(drive, lba, count, false, &ch) != 0)
        return -1;

    u16 *dst = (u16 *) buffer;
    for (u8 s = 0; s < count; s++) {
        if (ata_poll(ch, true) != 0) {
            ata_interrupts_enable(ch->ctrl_base);
            return -1;
        }
        for (size_t i = 0; i < ATA_SECTOR_WORDS; i++) {
            dst[i] = inw(ch->io_base + ATA_REG_DATA);
        }
        dst += ATA_SECTOR_WORDS;
    }

    ata_interrupts_enable(ch->ctrl_base);
    return 0;
}

int ata_write_sectors(const struct ata_drive *drive, u64 lba, u8 count, const void *buffer)
{
    if (!buffer)
        return -1;

    const struct ata_channel *ch = NULL;
    if (ata_prepare_io(drive, lba, count, true, &ch) != 0)
        return -1;

    const u16 *src = (const u16 *) buffer;
    for (u8 s = 0; s < count; s++) {
        if (ata_poll(ch, true) != 0) {
            ata_interrupts_enable(ch->ctrl_base);
            return -1;
        }
        for (size_t i = 0; i < ATA_SECTOR_WORDS; i++) {
            outw(ch->io_base + ATA_REG_DATA, src[i]);
        }
        src += ATA_SECTOR_WORDS;
    }

    if (ata_poll(ch, false) != 0) {
        ata_interrupts_enable(ch->ctrl_base);
        return -1;
    }
    outb(ch->io_base + ATA_REG_COMMAND,
         drive->lba48 ? ATA_CMD_CACHE_FLUSH_EXT : ATA_CMD_CACHE_FLUSH);
    if (ata_poll(ch, false) != 0) {
        ata_interrupts_enable(ch->ctrl_base);
        return -1;
    }

    ata_interrupts_enable(ch->ctrl_base);
    return 0;
}
