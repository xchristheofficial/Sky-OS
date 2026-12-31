/* Sky Kernel — PCI enumeration via configuration mechanism #1.
 *
 * Address port 0xCF8: bit31 enable | bus<<16 | slot<<11 | func<<8 |
 * offset&0xFC. Data port 0xCFC returns the 32-bit register. A slot
 * with vendor_id 0xFFFF (or 0x0000 on emulators without PCI) has no
 * device. Every probe is a plain port read, so this is safe to run
 * anywhere — real QEMU machines enumerate their VGA/IDE/NIC here. */

#include "pci.h"
#include "io.h"
#include "terminal.h"

#define PCI_CONFIG_ADDR  0xCF8
#define PCI_CONFIG_DATA  0xCFC

void pci_init(void) {
    /* Mechanism #1 needs no initialisation beyond the ports existing;
     * kept as the driver entry point for symmetry with ata_init(). */
}

uint32_t pci_config_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t address = (1u << 31)
        | ((uint32_t)bus << 16)
        | ((uint32_t)slot << 11)
        | ((uint32_t)func << 8)
        | (offset & 0xFCu);
    /* Ports 0xCF8/0xCFC are 32-bit, so use inl/outl forms. */
    {
        uint32_t value;
        __asm__ volatile ("outl %0, %1" : : "a"(address), "Nd"((uint16_t)PCI_CONFIG_ADDR));
        __asm__ volatile ("inl %1, %0" : "=a"(value) : "Nd"((uint16_t)PCI_CONFIG_DATA));
        return value;
    }
}

void pci_config_write32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value) {
    uint32_t address = (1u << 31)
        | ((uint32_t)bus << 16)
        | ((uint32_t)slot << 11)
        | ((uint32_t)func << 8)
        | (offset & 0xFCu);
    __asm__ volatile ("outl %0, %1" : : "a"(address), "Nd"((uint16_t)PCI_CONFIG_ADDR));
    __asm__ volatile ("outl %0, %1" : : "a"(value), "Nd"((uint16_t)PCI_CONFIG_DATA));
}

static const char *pci_class_name(uint8_t base_class) {
    switch (base_class) {
        case 0x00: return "legacy";
        case 0x01: return "storage";
        case 0x02: return "network";
        case 0x03: return "display";
        case 0x04: return "multimedia";
        case 0x05: return "memory";
        case 0x06: return "bridge";
        case 0x07: return "communication";
        case 0x08: return "system";
        case 0x09: return "input";
        case 0x0C: return "serial-bus";
        case 0xFF: return "vendor-specific";
        default:   return "other";
    }
}

int pci_enumerate_and_print(void) {
    int found = 0;
    for (uint8_t slot = 0; slot < 32; slot++) {
        uint32_t id = pci_config_read32(0, slot, 0, 0x00);
        uint16_t vendor = (uint16_t)(id & 0xFFFFu);
        uint16_t device = (uint16_t)(id >> 16);
        if (vendor == 0xFFFFu || vendor == 0x0000u) continue; /* empty slot */

        uint32_t class_rev = pci_config_read32(0, slot, 0, 0x08);
        uint8_t base_class = (uint8_t)(class_rev >> 24);
        uint8_t sub_class = (uint8_t)((class_rev >> 16) & 0xFFu);
        uint32_t header = pci_config_read32(0, slot, 0, 0x0C);
        uint8_t multifunction = (uint8_t)((header >> 16) & 0x80u) ? 1 : 0;

        kprintf("  %02u:%02u.%01u  vendor=%04x device=%04x  class=%s (%02x/%02x)%s\n",
                (unsigned)0, (unsigned)slot, 0u,
                (unsigned)vendor, (unsigned)device,
                pci_class_name(base_class),
                (unsigned)base_class, (unsigned)sub_class,
                multifunction ? " [multi-function]" : "");
        found++;

        if (multifunction) {
            for (uint8_t func = 1; func < 8; func++) {
                uint32_t fid = pci_config_read32(0, slot, func, 0x00);
                uint16_t fv = (uint16_t)(fid & 0xFFFFu);
                if (fv == 0xFFFFu || fv == 0x0000u) continue;
                uint16_t fd = (uint16_t)(fid >> 16);
                uint32_t fc = pci_config_read32(0, slot, func, 0x08);
                kprintf("  %02u:%02u.%01u  vendor=%04x device=%04x  class=%s (%02x/%02x)\n",
                        (unsigned)0, (unsigned)slot, (unsigned)func,
                        (unsigned)fv, (unsigned)fd,
                        pci_class_name((uint8_t)(fc >> 24)),
                        (unsigned)(fc >> 24), (unsigned)((fc >> 16) & 0xFFu));
                found++;
            }
        }
    }
    if (found == 0) {
        kprint("  (no PCI devices reported - emulator without PCI config space)\n");
    }
    return found;
}
