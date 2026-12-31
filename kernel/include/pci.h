/* Sky Kernel — PCI bus enumeration (configuration mechanism #1).
 * Scans bus 0 via ports 0xCF8 (address) / 0xCFC (data) and reports
 * vendor/device/class for each function found — the same inventory
 * `lspci` shows on Linux. This is how the kernel discovers the
 * QEMU machine's devices (VGA, IDE, NIC…) before driving them. */
#ifndef SKY_PCI_H
#define SKY_PCI_H

#include <stdint.h>

void pci_init(void);
uint32_t pci_config_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset);
void pci_config_write32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value);

/* Enumerate bus 0 and print one line per device. Returns device count. */
int pci_enumerate_and_print(void);

#endif /* SKY_PCI_H */
