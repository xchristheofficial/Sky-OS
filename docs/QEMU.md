# Sky OS in QEMU 🖥️✦

Sky OS now ships a **real native kernel** that boots in QEMU: a stage-1
bootloader (SeaBIOS → protected mode) loads the freestanding x86_32
SkyKernel, which brings up VGA text mode, the COM1 serial console, the
PS/2 keyboard, PIT timer and CMOS RTC, then runs the interactive
graphical desktop + Sky Shell (in its Terminal app, or as the text
fallback on display-less emulators). This page is the complete testing guide.

## Quick start

```bash
make kernel        # build build/sky.img (host gcc + GNU as — no cross toolchain, no NASM)
make qemu          # boot it in a QEMU window (64 MiB, floppy, SeaBIOS)
make qemu-test     # headless boot test over serial (CI-friendly)
```

On the desktop, open the **Terminal** app (it auto-opens at boot) and at
the `sky@skyos:~$` prompt try: `help`, `skyfetch`, `ls`, `date`,
`uptime`, `echo hello`, `sky-ai`, `beep`, `shutdown`.

## Install QEMU

| Platform | Command |
|---|---|
| Debian/Ubuntu | `sudo apt install qemu-system-x86 gcc make` |
| Fedora | `sudo dnf install qemu-system-x86 gcc make` |
| Arch | `sudo pacman -S qemu-system-x86 gcc make` |
| macOS | `brew install qemu gcc make` |
| Windows (winget) | `winget install QEMU.QEMU` (+ run via Git Bash/WSL `make` targets) |

## What gets built

```
make kernel  ─►  build/bootloader/boot.bin   512-byte stage-1 (0xAA55 asserted)
             ├─► build/kernel/sky-kernel.bin flat kernel @ 0x10000 (linker.ld)
             └─► build/sky.img               1.44 MiB raw floppy
                                             [boot sector][kernel][pad]
```

- `bootloader/sky-boot/loader/boot.S` — GNU-as real-mode bootloader:
  BIOS int13h CHS load of 160 sectors to `0x1000:0000`, A20 via port
  `0x92`, flat GDT, `CR0.PE`, far jump into protected mode.
- `kernel/arch/x86_32/boot.S` — entry stub (own stack, BSS zero, call `kernel_main`)
- `kernel/core/kernel.c` — boot sequence + banner + boot log
- `kernel/drivers/` — `vga.c` (0xB8000 text), `serial.c` (16550 COM1 @38400),
  `keyboard.c` (PS/2 scancode set 1), `timer.c` (PIT 1000 Hz), `rtc.c` (CMOS)
- `kernel/subsystems/terminal/` — unified console: VGA **and** serial, `kprintf`
- `kernel/subsystems/shell/` — Sky Shell (keyboard + serial input, 20+ commands)
- `kernel/subsystems/gui/` — graphical desktop (window manager + 7 apps);
  its Terminal app mirrors the prompt to serial, so headless tests below
  keep working unchanged when the desktop owns the display
- `kernel/lib/kstring.c` — freestanding string/memory (no libc below the kernel)

## Run variants

```bash
make qemu                                   # graphical window (qemu/run.sh)
MEM=128 make qemu                           # more RAM
QEMU_BIN=qemu-system-i386 make qemu         # 32-bit binary instead of x86_64
./qemu/run.sh --serial                      # window + serial mirrored to stdio
```

## Headless test (`make qemu-test`)

`qemu/test-boot.sh` boots with `-display none -serial stdio`, pipes
`help / echo / uptime / skyfetch / date / ls / shutdown` into COM1 with
pauses, captures `build/qemu-test.log`, and asserts on the banner, boot
log, prompt and every reply. Exit 0 = Sky OS boots and the shell works.

Manual headless equivalent:

```bash
qemu-system-x86_64 -machine pc -cpu qemu32 -m 64M \
  -drive file=build/sky.img,format=raw,if=floppy \
  -boot order=a -display none -serial stdio -monitor none
# type commands at the sky@skyos:~$ prompt; `shutdown` exits QEMU
# via the 0xB004 power-off port. Ctrl-A x quits QEMU.
```

## Screenshot from the QEMU window

In the monitor (`-monitor stdio` instead of `none`): `screendump sky.ppm`
captures the VGA text screen — handy for bug reports.

## No QEMU binary available? (restricted sandboxes)

`qemu/test-unicorn.py` boots the *same* `sky.img` on the Unicorn CPU
emulator (SeaBIOS int10h/int13h stubbed from the image, COM1/PS2/PIT/RTC
ports emulated, 16→32-bit switch crossed at the far jump):

```bash
pip install unicorn
python3 qemu/test-unicorn.py     # 10/10 checks: banner, shell, commands, shutdown
```

This emulator test caught a real kernel bug during development: PIT
uptime accounting truncated sub-millisecond polls to zero, so
`timer_sleep_ms` never returned — now fixed with fractional accumulation
in `kernel/drivers/timer.c`.

## Machine configs

`qemu/configs/` holds per-architecture notes: `x86_64/` is the tested
path above (the 32-bit kernel also runs on `qemu-system-i386`);
`arm64/` and `riscv64/` document the `qemu-system-aarch64 -machine virt`
/ `qemu-system-riscv64 -machine virt` invocations planned for those
kernel ports (`kernel/arch/arm64`, `kernel/arch/riscv64`).

## Troubleshooting

| Symptom | Fix |
|---|---|
| SeaBIOS: "Booting from Hard Disk..." then nothing | Boot order must be floppy: `-boot order=a` (scripts set it) |
| `make kernel` fails on `gcc -m32` | Install multilib headers (`gcc-multilib` on Debian) — freestanding needs only compiler internals, but keep `-m32` support present |
| Kernel size error from the build | Bootloader loads 160 sectors (80 KiB); grow `LOAD_SECTORS` in `kernel/Makefile` |
| Serial garbled/nothing | Use `-serial stdio` (not `-nographic` alone with our default machine flags) and a 38400-capable terminal; QEMU stdio is raw anyway |
| Window mouse trapped | `Ctrl-Alt-G` releases the pointer in the QEMU window |
| `shutdown` prints but QEMU stays open | Depends on machine type; add `-no-reboot` mentally — the 0xB004 port used is the QEMU `pc` ACPI shutdown, verified in test |
