/* Sky Kernel — ATA/IDE disk driver (primary bus, PIO mode).
 * The boot floppy is not ATA, but any `-drive if=ide` disk attached
 * to QEMU is: the driver selects the master drive, issues IDENTIFY
 * (0xEC), decodes the model string and capacity, and can read
 * sectors in PIO mode. All polls are bounded — absent hardware
 * reports "no disk" instead of hanging (verified under emulation). */
#ifndef SKY_ATA_H
#define SKY_ATA_H

#include <stdint.h>

typedef struct {
    int present;
    char model[41];
    uint32_t sectors28;   /* total sectors from IDENTIFY words 60-61 */
    uint32_t bytes;       /* sectors28 * 512 */
} ata_disk_t;

void ata_init(void);

/* Probe the primary master drive. Returns 1 if a disk answered. */
int ata_probe_master(ata_disk_t *out);

/* Read `count` 512-byte sectors with LBA28 PIO. Requires a probed disk.
 * Returns 0 on success, negative on timeout/error. */
int ata_read_sectors28(uint32_t lba, uint8_t count, void *buffer);

/* Print probe results for the shell `disk` command. */
void ata_print_info(void);

#endif /* SKY_ATA_H */
