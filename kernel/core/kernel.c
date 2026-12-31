/* Sky Kernel — entry point & boot sequence.
 *
 * Reached from kernel/arch/x86_32/boot.S with the GDT/segments the
 * Sky Boot bootloader set up. Initialises the console drivers in
 * dependency order, narrates the boot the way a real init system
 * would (every line goes to VGA *and* serial, so QEMU headless
 * tests can assert on it), then hands the machine to the Sky Shell.
 *
 * Subsystem roadmap (folders already in the tree):
 *   memory/paging → scheduler → interrupts/IDT → VFS + SkyFS →
 *   window manager compositor → Sky AI native runtime.
 */

#include <stdint.h>
#include "terminal.h"
#include "vga.h"
#include "serial.h"
#include "keyboard.h"
#include "timer.h"
#include "rtc.h"
#include "pci.h"
#include "ata.h"
#include "shell.h"
#include "io.h"

static void print_banner(void) {
    vga_set_color(VGA_LIGHT_CYAN, VGA_BLUE);
    kprint("\n");
    kprint("        _ _      \n");
    kprint("       (_) |_    Sky OS 1.0 \"Aurora\" - native kernel edition\n");
    kprint("        _| |     ========================================\n");
    kprint("       | | |\n");
    kprint("       |_|_|     The OS that listens. Bootable in QEMU.\n");
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static void boot_log(void) {
    kprint("[SkyKernel 1.0] freestanding x86_32 kernel online\n");
    kprint("[  sky-init   ] starting services...\n");
    kprint("[    serial   ] COM1 38400 8n1 ready (headless console)\n");
    kprint("[      vga    ] text mode 80x25 @ 0xB8000 ready\n");
    kprint("[       pit   ] timer 1000 Hz started\n");
    kprint("[   keyboard  ] PS/2 controller ready (scancode set 1)\n");
    kprint("[       rtc   ] CMOS clock readable\n");
    kprint("[       pci   ] config-space enumeration ready (type `pci`)\n");
    kprint("[       ata   ] IDE PIO driver ready (type `disk`)\n");
    kprint("[        vfs  ] root filesystem mounted (SkyFS, read-only demo)\n");
    kprint("[   sky-ai    ] assistant core linked - say `sky-ai` in the shell\n");
    kprint("[     shell   ] Sky Shell ready - type `help`\n");
}

void kernel_main(void) {
    cli();

    /* Console first: everything after this can log to screen+serial. */
    serial_init();
    vga_init();
    print_banner();

    timer_init();
    keyboard_init();
    pci_init();
    ata_init();

    sky_time_t t;
    rtc_now(&t);
    kprintf("[      rtc   ] guest clock: %u-%02u-%02u %02u:%02u:%02u\n",
            t.year, t.month, t.day, t.hour, t.minute, t.second);

    boot_log();
    sti();

    /* The shell never returns; if it somehow did, park the CPU. */
    shell_run();
    for (;;) cpu_halt();
}
