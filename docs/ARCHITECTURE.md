# Sky OS — Native Architecture

Sky OS is a **native operating system only**. There is no browser build,
no web server and no JavaScript port — `scripts/check_no_web.py` fails CI
if one appears. Sky OS boots from `build/sky.img` on hardware or in QEMU
(see [`QEMU.md`](QEMU.md)).

## Layers (bottom → top)

1. **Bootloader** (`bootloader/sky-boot/loader/boot.S`) — 512-byte stage-1:
   BIOS int13h loads 160 kernel sectors to linear `0x10000`, A20 gate,
   flat 32-bit GDT, `CR0.PE`, far jump to protected mode. UEFI/BIOS
   variants and Secure Boot live alongside it in `bootloader/`.
2. **Kernel** (`kernel/`) — freestanding x86_32 today (arm64/riscv64 ports
   scaffolded under `kernel/arch/`), linked at `0x10000` by
   `kernel/linker.ld`:
   - `arch/x86_32/boot.S` — entry stack/BSS setup → `kernel_main`
   - `core/` — boot sequence, scheduler/memory/process subsystem folders
   - `drivers/` — running code: `vga.c` (text mode 0xB8000), `serial.c`
     (16550 COM1), `keyboard.c` (PS/2 scancodes), `timer.c` (PIT 1000 Hz),
     `rtc.c` (CMOS), `pci.c` (config-space enumeration), `ata.c` (IDE PIO),
     `framebuffer.c` (Bochs VBE 1024x768x32 linear mode), `mouse.c` (PS/2 aux)
   - `lib/kstring.c` — freestanding string/memory (no libc below the kernel)
   - `subsystems/terminal/` — unified VGA+serial console, `kprintf`
     (`%s %d %u %x %c`, `%02u` padding)
   - `subsystems/shell/` — Sky Shell over keyboard **and** serial
   - `subsystems/gui/` — the graphical desktop: window manager (drag,
     minimize/maximize/close, z-order, focus), splash screen, wallpaper,
     desktop icons, taskbar + start menu + live clock, mouse cursor
     overlay, and 7 native apps (Terminal, Files, Sky AI chat, Paint,
     System Monitor with live CPU graph, Settings themes, About).
     Rendering is damage-based (full redraw only on change).
3. **Drivers** (`drivers/`) — the full device-driver tree: GPU/display
   (Intel/NVIDIA/AMD/virtio per-model folders), input + biometrics, audio,
   network, storage, USB/PCI/ACPI platform, sensors, Bluetooth, camera.
4. **Core services & daemons** (`system/`) — sky-init, session/login/display
   managers, window-manager compositor, power/update/package managers,
   notification daemon, clipboard, search indexer; network/bluetooth/
   audio/media/print/VPN daemons. Each service carries `src/ config/
   tests/ monitoring/ docs/` internally.
5. **Graphics & audio** (`graphics/`, `audio/`) — compositor (damage
   tracking, surface tree, effects), multi-monitor/HDR display manager,
   Sky Audio server (streams, routing, devices, latency).
6. **Libraries** (`libs/`) — sky-libc, sky-ui, sky-gfx, sky-network,
   sky-media, sky-crypto: the APIs applications program against.
7. **Userspace** (`userspace/`) — sky-shell, Sky Terminal, system binaries.
8. **Native apps** (`native-apps/`) — 40+ applications, each a complete
   project (`src/ include/ ui/ assets/ tests/ docs/ packaging/`).
9. **Sky AI** (`sky-ai/`) — cross-cutting assistant above every layer:
   brain/intent-router/planner, voice pipeline, NLU, skills (system
   control, productivity, media, smart-home, web, coding), vision,
   learning/routines, privacy/offline modes, plugin SDK. See
   [`SKY-AI.md`](SKY-AI.md).
10. **Platform concerns** — `networking/`, `security/`, `filesystem/`
    (VFS + SkyFS), `accessibility/`, `localization/` (96-locale canonical
    matrix), `power/`, `virtualization/` (incl. QEMU integration).

## Folder matrices

| Tree | Folders | Where |
|---|---|---|
| Canonical (in git) | 8,539 | this repo (`tools/generate_structure.py`) |
| Full deployment matrix | 274,992 generated | `make full-tree` → `./generated-tree` (git-ignored) |

The full matrix is every maintained combination — locale × component,
driver family × bus × class × variant, app × module × layer × arch,
skill × handler × locale, test subsystem × arch × type × suite, docs
audience × topic × format × version. Git stores the curated subset
because 100k+ empty folders each need a tracked file and would make
the repo effectively uncloneable; the generator is the source of truth.

## Boot flow (verified)

```
SeaBIOS ─► Sky Boot (int13h load 160 sectors, A20, GDT, CR0.PE, far jump)
        ─► kernel/arch/x86_32/boot.S (stack, BSS zero)
        ─► kernel_main: serial → VGA banner → PIT/PS2/PCI/ATA init
                       → RTC boot log → Bochs-VBE framebuffer probe
        ├─ display present → splash → graphical desktop
        │                    (Terminal app mirrors the shell prompt to
        │                     serial, so headless tests still drive it)
        └─ no display      → Sky Shell (keyboard + serial)
        ─► shell commands: help skyfetch ls date uptime pci disk
                           sky-ai qemu beep reboot shutdown
```

Verified by `qemu/test-boot.sh` (real QEMU, headless serial assertions)
and `qemu/test-unicorn.py` (CPU-emulator fallback, 12/12 checks).
The desktop itself was verified interactively under CPU emulation with
VBE/PS2 device emulation: window management, Terminal-app commands,
Sky AI app launching and Paint strokes all exercised end-to-end.
