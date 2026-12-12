#include "drivers/ata.h"
#include "defs.h"
#include "lib/assert.h"
#include "lib/kprintf.h"
#include "lib/string.h"
#include "types.h"

#define TEST_SECTOR_SIZE 512
#define TEST_MULTI 8
#define TEST_DISK_SECTORS 131072ULL

/* Static buffers: the kernel stack is too small for several KiB. */
static u8 buf_a[TEST_SECTOR_SIZE * TEST_MULTI] __aligned(16);
static u8 buf_b[TEST_SECTOR_SIZE * TEST_MULTI] __aligned(16);
static u8 backup[TEST_SECTOR_SIZE * TEST_MULTI] __aligned(16);

static const struct ata_drive *test_drive(void)
{
    const struct ata_drive *d = ata_get_drive(0);
    assert(d != NULL);
    return d;
}

static void fill_pattern(u8 *p, size_t n, u8 seed)
{
    for (size_t i = 0; i < n; i++) {
        p[i] = (u8) (i * 13 + seed);
    }
}

void test_ata_detect(void)
{
    assert(ata_drive_count() >= 1);
    const struct ata_drive *d = test_drive();
    assert(d->present);
    assert(d->type == ATA_TYPE_PATA);
    assert(d->model[0] != '\0');
    assert(d->sector_count == TEST_DISK_SECTORS);

    kprintf("[PASS] ata detect: \"%s\", %lu sectors\n", d->model, d->sector_count);
}

void test_ata_boot_signature(void)
{
    const struct ata_drive *d = test_drive();
    assert(ata_read_sectors(d, 0, 1, buf_a) == 0);
    assert(buf_a[510] == 0x55);
    assert(buf_a[511] == 0xAA);

    kprintf("[PASS] ata sector 0 has the 0x55AA boot signature\n");
}

void test_ata_multi_read_matches_single(void)
{
    const struct ata_drive *d = test_drive();

    assert(ata_read_sectors(d, 0, TEST_MULTI, buf_a) == 0);
    for (u8 i = 0; i < TEST_MULTI; i++) {
        assert(ata_read_sectors(d, i, 1, buf_b + i * TEST_SECTOR_SIZE) == 0);
    }
    assert(memcmp(buf_a, buf_b, sizeof(buf_a)) == 0);

    kprintf("[PASS] ata multi-sector read matches single-sector reads\n");
}

void test_ata_write_read_single(void)
{
    const struct ata_drive *d = test_drive();
    const u64 lba = d->sector_count - 1; /* scratch sector at the very end of the disk */

    assert(ata_read_sectors(d, lba, 1, backup) == 0);

    fill_pattern(buf_a, TEST_SECTOR_SIZE, 0x11);
    assert(ata_write_sectors(d, lba, 1, buf_a) == 0);
    memset(buf_b, 0, TEST_SECTOR_SIZE);
    assert(ata_read_sectors(d, lba, 1, buf_b) == 0);
    assert(memcmp(buf_a, buf_b, TEST_SECTOR_SIZE) == 0);

    /* restore and verify */
    assert(ata_write_sectors(d, lba, 1, backup) == 0);
    assert(ata_read_sectors(d, lba, 1, buf_b) == 0);
    assert(memcmp(backup, buf_b, TEST_SECTOR_SIZE) == 0);

    kprintf("[PASS] ata single-sector write/read-back\n");
}

void test_ata_write_read_multi(void)
{
    const struct ata_drive *d = test_drive();
    const u64 lba = d->sector_count - TEST_MULTI; /* scratch area at the end of the disk */
    const size_t bytes = TEST_SECTOR_SIZE * TEST_MULTI;

    assert(ata_read_sectors(d, lba, TEST_MULTI, backup) == 0);

    fill_pattern(buf_a, bytes, 0x5A);
    assert(ata_write_sectors(d, lba, TEST_MULTI, buf_a) == 0);
    memset(buf_b, 0, bytes);
    assert(ata_read_sectors(d, lba, TEST_MULTI, buf_b) == 0);
    assert(memcmp(buf_a, buf_b, bytes) == 0);

    /* restore and verify */
    assert(ata_write_sectors(d, lba, TEST_MULTI, backup) == 0);
    assert(ata_read_sectors(d, lba, TEST_MULTI, buf_b) == 0);
    assert(memcmp(backup, buf_b, bytes) == 0);

    kprintf("[PASS] ata multi-sector write/read-back\n");
}

void test_ata_invalid_requests(void)
{
    const struct ata_drive *d = test_drive();

    assert(ata_read_sectors(d, 0, 0, buf_a) != 0);                   /* count 0 */
    assert(ata_read_sectors(d, d->sector_count, 1, buf_a) != 0);     /* first sector past the end */
    assert(ata_read_sectors(d, d->sector_count - 1, 2, buf_a) != 0); /* runs past the end */
    assert(ata_read_sectors(d, 0, 1, NULL) != 0);                    /* no buffer */
    assert(ata_read_sectors(NULL, 0, 1, buf_a) != 0);                /* no drive */
    assert(ata_write_sectors(d, d->sector_count, 1, buf_a) != 0);    /* write past the end */

    kprintf("[PASS] ata rejects invalid requests\n");
}

void run_ata_tests(void)
{
    test_ata_detect();
    test_ata_boot_signature();
    test_ata_multi_read_matches_single();
    test_ata_write_read_single();
    test_ata_write_read_multi();
    test_ata_invalid_requests();
}
