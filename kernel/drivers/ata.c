/* Sky Kernel — ATA IDE PIO driver (primary bus 0x1F0, master drive).
 *
 * Register map (I/O base 0x1F0):
 *   +0 data (16-bit)   +1 error/features   +2 sector count
 *   +3 LBA lo          +4 LBA mid         +5 LBA hi
 *   +6 drive/head      +7 status/command
 * Alternate status at 0x3F6 (reads do not clear interrupts).
 *
 * Every wait is bounded by a spin counter: missing hardware (status
 * floating at 0x00/0xFF) yields "no disk" rather than a hang, which
 * the boot test exercises on the floppy-only image. Attach a disk in
 * QEMU with `-drive file=disk.img,format=raw,if=ide,index=0` to see
 * real IDENTIFY data from the `disk` shell command. */

#include "ata.h"
#include "io.h"
#include "terminal.h"
#include "kstring.h"

#define ATA_IO      0x1F0
#define ATA_ALT     0x3F6
#define ATA_REG_DATA   (ATA_IO + 0)
#define ATA_REG_COUNT  (ATA_IO + 2)
#define ATA_REG_LBALO  (ATA_IO + 3)
#define ATA_REG_LBAMID (ATA_IO + 4)
#define ATA_REG_LBAHI  (ATA_IO + 5)
#define ATA_REG_DRIVE  (ATA_IO + 6)
#define ATA_REG_STATUS (ATA_IO + 7)
#define ATA_CMD_READ   0x20
#define ATA_CMD_IDENTIFY 0xEC

#define ATA_SR_BSY  0x80
#define ATA_SR_DRQ  0x08
#define ATA_SR_ERR  0x01
#define ATA_POLL_LIMIT 100000u

static ata_disk_t g_disk;

void ata_init(void) {
    g_disk.present = 0;
    g_disk.model[0] = '\0';
    g_disk.sectors28 = 0;
    g_disk.bytes = 0;
}

static uint8_t ata_read_status(void) {
    return inb(ATA_REG_STATUS);
}

/* 400 ns delay: read the alternate-status register four times. */
static void ata_io_wait(void) {
    inb(ATA_ALT); inb(ATA_ALT); inb(ATA_ALT); inb(ATA_ALT);
}

/* Wait until BSY clears. Returns 1 ok, 0 timeout. */
static int ata_wait_bsy_clear(void) {
    for (uint32_t i = 0; i < ATA_POLL_LIMIT; i++) {
        if ((ata_read_status() & ATA_SR_BSY) == 0) return 1;
    }
    return 0;
}

/* Wait until DRQ sets (data ready). Returns 1 ok, 0 timeout/error. */
static int ata_wait_drq(void) {
    for (uint32_t i = 0; i < ATA_POLL_LIMIT; i++) {
        uint8_t st = ata_read_status();
        if ((st & ATA_SR_ERR) || (st & 0x20)) return 0;  /* ERR or DF */
        if ((st & ATA_SR_DRQ) && !(st & ATA_SR_BSY)) return 1;
    }
    return 0;
}

int ata_probe_master(ata_disk_t *out) {
    /* Select master, LBA mode, top nibble of the sector number (0). */
    outb(ATA_REG_DRIVE, 0xA0);
    ata_io_wait();

    uint8_t st = ata_read_status();
    if (st == 0x00 || st == 0xFF) {         /* nobody home on the bus */
        if (out) *out = g_disk;
        return 0;
    }
    if (!ata_wait_bsy_clear()) return 0;

    outb(ATA_REG_COUNT, 0);
    outb(ATA_REG_LBALO, 0);
    outb(ATA_REG_LBAMID, 0);
    outb(ATA_REG_LBAHI, 0);
    outb(ATA_REG_STATUS, ATA_CMD_IDENTIFY);
    ata_io_wait();

    if (ata_read_status() == 0) return 0;   /* no device accepted it */
    if (!ata_wait_bsy_clear()) return 0;
    /* ATAPI devices report a signature in the mid/hi registers instead. */
    if (inb(ATA_REG_LBAMID) != 0 || inb(ATA_REG_LBAHI) != 0) return 0;
    if (!ata_wait_drq()) return 0;

    uint16_t identify[256];
    for (int i = 0; i < 256; i++) identify[i] = inw(ATA_REG_DATA);

    g_disk.present = 1;
    /* Model string: words 27..46, byte-swapped within each word. */
    for (int i = 0; i < 40; i++) {
        uint16_t w = identify[27 + i / 2];
        char c = (i % 2 == 0) ? (char)(w >> 8) : (char)(w & 0xFF);
        g_disk.model[i] = c;
    }
    g_disk.model[40] = '\0';
    for (int i = 39; i > 0 && g_disk.model[i - 1] == ' '; i--) g_disk.model[i] = '\0';
    /* Total sectors (LBA28): words 60 (low) and 61 (high). */
    g_disk.sectors28 = (uint32_t)identify[60] | ((uint32_t)identify[61] << 16);
    g_disk.bytes = g_disk.sectors28 * 512u;
    if (out) *out = g_disk;
    return 1;
}

int ata_read_sectors28(uint32_t lba, uint8_t count, void *buffer) {
    if (!g_disk.present || count == 0) return -1;
    uint16_t *buf = (uint16_t *)buffer;

    outb(ATA_REG_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    ata_io_wait();
    if (!ata_wait_bsy_clear()) return -2;

    outb(ATA_REG_COUNT, count);
    outb(ATA_REG_LBALO, (uint8_t)(lba & 0xFF));
    outb(ATA_REG_LBAMID, (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_REG_LBAHI, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_REG_STATUS, ATA_CMD_READ);
    ata_io_wait();

    for (uint32_t s = 0; s < count; s++) {
        if (!ata_wait_drq()) return -3;
        for (int i = 0; i < 256; i++) buf[s * 256 + i] = inw(ATA_REG_DATA);
    }
    return 0;
}

void ata_print_info(void) {
    ata_disk_t d;
    if (!ata_probe_master(&d)) {
        kprint("ATA primary master: no disk detected (attach one with -drive if=ide)\n");
        return;
    }
    kprintf("ATA primary master: %s\n", d.model);
    kprintf("  sectors (LBA28): %u  capacity: %u bytes\n", d.sectors28, d.bytes);
    /* Prove reads work: read sector 0 and show its first bytes. */
    static uint16_t sector0[256];
    if (ata_read_sectors28(0, 1, sector0) == 0) {
        unsigned char *b = (unsigned char *)sector0;
        kprintf("  sector 0 passed PIO read; first bytes: %02x %02x %02x %02x\n",
                (unsigned)b[0], (unsigned)b[1], (unsigned)b[2], (unsigned)b[3]);
    }
}
