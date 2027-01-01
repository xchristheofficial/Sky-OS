/* Sky Kernel — Sky Shell (kernel/subsystems/shell/).
 * The native command interpreter. Input is unified from TWO sources:
 *   1. the PS/2 keyboard (the QEMU window you type in), and
 *   2. COM1 serial (`-serial stdio` — used by scripts & CI).
 * Output mirrors to VGA + serial via the terminal layer, so a
 * headless QEMU run (`qemu/test-boot.sh`) can pipe commands in on
 * stdin and assert on the captured serial log.
 *
 * Commands: help clear echo about skyfetch uptime date time ls pwd
 *           whoami uname beep sky-ai gui qemu reboot shutdown exit */

#include "shell.h"
#include "terminal.h"
#include "keyboard.h"
#include "serial.h"
#include "timer.h"
#include "rtc.h"
#include "pci.h"
#include "ata.h"
#include "io.h"
#include "kstring.h"

#define LINE_MAX 128
#define PROMPT "sky@skyos:~$ "

/* ── Unified input: PS/2 keyboard OR serial, whichever speaks first ── */
static int shell_getch(void) {
    for (;;) {
        timer_poll();
        int sc = serial_getc();
        if (sc >= 0) {
            if (sc == '\r') return '\n';
            return sc;
        }
        int kb = keyboard_getc();
        if (kb == KEY_ENTER) return '\n';
        if (kb == KEY_BACKSPACE) return '\b';
        if (kb == KEY_ESC) return 27;
        if (kb > 0) return kb;
        __asm__ volatile ("pause");
    }
}

/* Read one edited line (echo + backspace + Ctrl-C/Ctrl-L handling). */
static void shell_readline(char *buf, unsigned cap) {
    unsigned len = 0;
    buf[0] = '\0';
    for (;;) {
        int c = shell_getch();
        if (c == '\n') {
            kputc('\n');
            break;
        }
        if (c == 3) {                       /* Ctrl-C: abandon line */
            kprint("^C\n");
            len = 0; buf[0] = '\0';
            kprint(PROMPT);
            continue;
        }
        if (c == 12) {                      /* Ctrl-L: clear screen */
            kclear();
            kprint(PROMPT);
            kprint(buf);
            continue;
        }
        if (c == '\b' || c == 127) {        /* backspace */
            if (len > 0) {
                len--;
                buf[len] = '\0';
                kprint("\b \b");
            }
            continue;
        }
        if (c < 32 || c == 27) continue;    /* swallow other control keys */
        if (len + 1 < cap) {
            buf[len++] = (char)c;
            buf[len] = '\0';
            kputc((char)c);
        }
    }
}

/* ── Small formatting helpers ── */
static void print_u32_padded(unsigned v, unsigned width) {
    char tmp[12];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    /* Pad with leading zeros up to `width` (counter must advance!) */
    for (unsigned pads = (unsigned)n; pads < width; pads++) kputc('0');
    while (n > 0) kputc(tmp[--n]);
}

static void print_system_info(void) {
    uint32_t up_s = timer_uptime_s();
    sky_time_t t;
    rtc_now(&t);
    kprint("        _ _        sky@skyos\n");
    kprint("       (_) |_        --------------\n");
    kprint("        _| |        OS:      Sky OS 1.0 (Aurora) - native kernel edition\n");
    kprint("       | | |        Kernel:  SkyKernel 1.0 (x86_32, freestanding C)\n");
    kprintf("       |_|_|        Uptime:  %u s\n", up_s);
    kprintf("                    Date:    %u-", t.year);
    print_u32_padded(t.month, 2); kputc('-'); print_u32_padded(t.day, 2);
    kputc(' ');
    print_u32_padded(t.hour, 2); kputc(':'); print_u32_padded(t.minute, 2);
    kputc(':'); print_u32_padded(t.second, 2); kputc('\n');
    kprint("                    Shell:   Sky Shell 1.0 (keyboard + serial)\n");
    kprint("                    Sky AI:  type `sky-ai` - assistant online\n");
}

static void print_help(void) {
    kprint("Sky Shell 1.0 - commands:\n");
    kprint("  help              show this help\n");
    kprint("  about | skyfetch  Sky OS system information\n");
    kprint("  ls                list the Sky OS root folders\n");
    kprint("  echo <text>       print text\n");
    kprint("  uptime            seconds since boot\n");
    kprint("  date | time       real-time clock (CMOS RTC)\n");
    kprint("  pwd               current directory\n");
    kprint("  whoami            current user\n");
    kprint("  uname             kernel identification\n");
    kprint("  sky-ai            about the Sky AI assistant\n");
    kprint("  qemu              QEMU guest information\n");
    kprint("  pci               enumerate PCI devices (lspci)\n");
    kprint("  disk              ATA disk probe + sector-0 read test\n");
    kprint("  beep              PC speaker beep\n");
    kprint("  gui | desktop     about the Sky OS graphical desktop\n");
    kprint("  clear             clear the screen (Ctrl-L works too)\n");
    kprint("  reboot            restart the machine\n");
    kprint("  shutdown          power off (QEMU/Bochs ACPI port)\n");
    kprint("  exit              restart the shell\n");
}

/* PC speaker: PIT channel 2 -> port 0x61 gate. 880 Hz for 180 ms. */
static void pc_beep(void) {
    uint16_t divisor = (uint16_t)(1193182u / 880u);
    outb(0x43, 0xB6);                                  /* ch2, lo/hi, square wave */
    outb(0x42, (uint8_t)(divisor & 0xFF));
    outb(0x42, (uint8_t)(divisor >> 8));
    outb(0x61, (uint8_t)(inb(0x61) | 0x03));           /* gate + data on */
    timer_sleep_ms(180);
    outb(0x61, (uint8_t)(inb(0x61) & 0xFC));           /* speaker off */
}

static void machine_reboot(void) {
    kprint("Restarting...\n");
    timer_sleep_ms(150);
    outb(0x64, 0xFE);          /* keyboard-controller CPU reset pulse */
    for (;;) cpu_halt();
}

static void machine_shutdown(void) {
    kprint("Shutting down. Goodbye from Sky OS.\n");
    /* PM1a_CNT: SLP_EN (bit 13) | SLP_TYP=7 (S5) << 10. QEMU's PIIX4/
     * ICH9 PM models ignore SLP_EN alone (typ 0 = S0, a no-op), so the
     * value must be 0x3C00, not 0x2000. Try every known power-off
     * port/encoding: writes to absent ports are harmlessly ignored.
     * (No farewell sleep first: nothing may delay the port writes.) */
    outw(0xB004, 0x3C00);      /* QEMU pc (PIIX4 PM1a_CNT) */
    outw(0x604, 0x3C00);       /* Q35/ICH9 PM1a_CNT */
    outw(0x4004, 0x3C00);      /* alternate ICH9 PM base */
    outw(0xB004, 0x2000);      /* older QEMU accepted SLP_EN alone */
    outw(0x604, 0x2000);
    outw(0x8900, 0x3400);      /* older Bochs shutdown port */
    for (;;) cpu_halt();
}

/* Execute one command line. Returns through `line` buffer reuse. */
void shell_execute(char *line) {
    /* Split into command word + argument. */
    while (*line == ' ') line++;
    if (*line == '\0') return;

    char cmdbuf[32];
    unsigned ci = 0;
    char *p = line;
    while (*p && *p != ' ' && ci < sizeof(cmdbuf) - 1) cmdbuf[ci++] = *p++;
    cmdbuf[ci] = '\0';
    while (*p == ' ') p++;
    char *arg = p;
    kstrlower(cmdbuf);

    if (kstrcmp(cmdbuf, "help") == 0 || kstrcmp(cmdbuf, "?") == 0) {
        print_help();
    } else if (kstrcmp(cmdbuf, "clear") == 0) {
        kclear();
    } else if (kstrcmp(cmdbuf, "echo") == 0) {
        kprint(arg);
        kputc('\n');
    } else if (kstrcmp(cmdbuf, "about") == 0 || kstrcmp(cmdbuf, "skyfetch") == 0) {
        print_system_info();
    } else if (kstrcmp(cmdbuf, "uptime") == 0) {
        uint32_t s = timer_uptime_s();
        kprintf("up %u seconds (SkyKernel uptime)\n", s);
    } else if (kstrcmp(cmdbuf, "date") == 0 || kstrcmp(cmdbuf, "time") == 0) {
        sky_time_t t;
        rtc_now(&t);
        kprintf("%u-", t.year);
        print_u32_padded(t.month, 2); kputc('-'); print_u32_padded(t.day, 2);
        kputc(' ');
        print_u32_padded(t.hour, 2); kputc(':'); print_u32_padded(t.minute, 2);
        kputc(':'); print_u32_padded(t.second, 2); kputc('\n');
    } else if (kstrcmp(cmdbuf, "ls") == 0) {
        kprint("kernel/  bootloader/  drivers/  system/  userspace/  libs/\n");
        kprint("native-apps/  sky-ai/  graphics/  audio/  networking/\n");
        kprint("security/  filesystem/  accessibility/  localization/  power/\n");
        kprint("virtualization/  developer/  testing/  tools/  qemu/\n");
    } else if (kstrcmp(cmdbuf, "pwd") == 0) {
        kprint("/home/skyuser\n");
    } else if (kstrcmp(cmdbuf, "whoami") == 0) {
        kprint("skyuser (Sky OS default account)\n");
    } else if (kstrcmp(cmdbuf, "uname") == 0) {
        kprint("SkyKernel 1.0 x86_32-pc-skyos freestanding (QEMU i386)\n");
    } else if (kstrcmp(cmdbuf, "beep") == 0) {
        pc_beep();
    } else if (kstrcmp(cmdbuf, "qemu") == 0) {
        kprint("QEMU guest: i386 PC machine, SeaBIOS boot, COM1 serial console\n");
        kprint("Boot image: sky.img (bootloader + SkyKernel, raw floppy)\n");
        kprint("Run: make qemu   |   Headless test: make qemu-test\n");
    } else if (kstrcmp(cmdbuf, "sky-ai") == 0) {
        kprint("Sky AI - the Sky OS assistant - is online.\n");
        kprint("Native status: intent engine + skills live under sky-ai/ and\n");
        kprint("drive the OS through the same service APIs this shell uses.\n");
        kprint("Open the Sky AI app on the desktop to chat with it, or\n");
        kprint("type commands here in the Terminal app - same engine.\n");
    } else if (kstrcmp(cmdbuf, "gui") == 0 || kstrcmp(cmdbuf, "desktop") == 0) {
        kprint("Sky OS boots straight to the native graphical desktop\n");
        kprint("when a std-VGA (Bochs VBE) display is present - this text\n");
        kprint("shell is its fallback on display-less emulators.\n");
    } else if (kstrcmp(cmdbuf, "pci") == 0) {
        kprint("PCI devices (bus 0):\n");
        pci_enumerate_and_print();
    } else if (kstrcmp(cmdbuf, "disk") == 0) {
        ata_print_info();
    } else if (kstrcmp(cmdbuf, "reboot") == 0) {
        machine_reboot();
    } else if (kstrcmp(cmdbuf, "shutdown") == 0) {
        machine_shutdown();
    } else if (kstrcmp(cmdbuf, "exit") == 0 || kstrcmp(cmdbuf, "quit") == 0 || kstrcmp(cmdbuf, "logout") == 0) {
        kprint("Sky Shell session ended - restarting shell...\n");
    } else {
        kprintf("sky-shell: command not found: %s (try `help`)\n", cmdbuf);
    }
    (void)arg;
}

void shell_run(void) {
    char line[LINE_MAX];
    for (;;) {
        kprint(PROMPT);
        shell_readline(line, sizeof(line));
        shell_execute(line);
        timer_poll();
    }
}
