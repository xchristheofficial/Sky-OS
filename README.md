# ✦ Sky OS

**The OS that listens — on real hardware and in QEMU.**

Sky OS is a modern operating system built natively: a freestanding x86_32
kernel, drivers, a native graphical desktop (window manager + built-in apps), and **Sky AI** —
the built-in voice/text assistant that will control the entire system,
the way Cortana assisted Windows, but wired into the OS itself.

> **Native-only, by design:** there is **no browser build** — no web
> server, no JavaScript port, nothing to `npm install`. Sky OS boots
> from `sky.img` on hardware or in QEMU. `make check-no-web` enforces it.

---

## 🖥️ Boot it in QEMU (the real thing)

```bash
make kernel       # build build/sky.img  (host gcc + GNU as — no NASM, no cross toolchain)
make qemu         # boot in a QEMU window → graphical desktop (Terminal app runs the Sky Shell)
make qemu-test    # headless boot test over serial (asserts banner + every reply)
python3 qemu/test-unicorn.py   # fallback CPU-emulator boot test (12 checks)
```

At the prompt: `help` · `skyfetch` · `ls` · `date` · `uptime` · `pci` ·
`disk` · `sky-ai` · `beep` · `shutdown`. The kernel mirrors all output to
VGA **and** COM1 serial, so the same boot can be driven headlessly.
Full guide: [`docs/QEMU.md`](docs/QEMU.md).

**Already boot-verified:** the emulator boot test passes 12/12 (bootloader
→ protected mode → banner in VGA + serial → shell commands → ATA probe →
QEMU power-off port). It caught and we fixed two real kernel bugs en route
(PIT uptime truncation; shell zero-padding loop).
The graphical desktop was additionally verified interactively under CPU
emulation with a VBE framebuffer: windows open/drag/minimize/maximize/close,
the Terminal app executes shell commands, Sky AI launches apps from chat,
and Paint draws mouse strokes into its canvas buffer.

![Sky OS desktop — Aurora theme](docs/desktop.png)

The desktop has a complete visual system, all drawn by the kernel's own
software rasterizer: four wallpaper themes (Aurora, Ocean, Sunset, Graphite)
with multi-stop gradient skies, soft nebula glows, waving aurora ribbons (Aurora theme), a cratered moon,
scattered stars and layered ridge silhouettes; a frosted-glass desktop clock widget (blurred backdrop, toggleable
in Settings) with live time, date and uptime, plus a frosted-glass SYSTEM widget beneath it showing a live CPU sparkline and free RAM; Mica-style near-white titlebars with dark tracked-caps titles, soft
feathered shadows and glossy window buttons; antialiased typography from a generated 16x16
coverage font (tools/generate_aa_font.py); hand-drawn app icon artwork
(terminal prompt, folder, AI sparkle, paint palette, calculator keypad, mine, notepad, clock face, shopping bag, pulse graph, gear, info);
frosted-glass start menu, calendar and context menus plus an acrylic
taskbar, with gradient Sky button and system tray; and
polished app surfaces — chat bubbles in Sky AI, row cards in Files, a gloss
palette, bucket-fill and Line/Rect/Ellipse shape tools (with live preview) plus multi-level Undo/Redo (buttons or Ctrl+Z/Ctrl+Y) and a right-click eyedropper in Paint, a grid-lined graph panel in Monitor, gradient theme cards
in Settings, a dark-display keypad in Calculator (STD/SCI modes with sqrt, x^2, 1/x, pi, e, Ans and sin/cos/tan with a DEG/RAD toggle, plus MC/MR/MS/M+/M- memory keys), a numbered mine grid with LED counters
in Minesweeper, a lined editor page in Notes, a stopwatch, countdown timer and alarm clock in Clock (rings with a flashing readout until dismissed or snoozed), app cards in Sky Store, and a sparkle-logo splash screen.
Windows show a translucent snap preview while dragged toward an edge,
then snap to a screen half on release (or to a quarter at a corner) (drag a snapped window's titlebar to pull it free); drag a window's right or bottom edge (or its corner) to resize it, with per-app minimum sizes; double-clicking a
titlebar maximizes/restores; the clock widget opens a calendar popup; right-clicking
the desktop opens a context menu (wallpaper themes, quick app launch); and the
Terminal recalls previous commands with the ↑/↓ arrow keys, completes command names with Tab, cycles wallpaper themes with `theme`, toggles frosted glass with `glass`, and launches apps with
`sky-*-app` commands, lists them all with `apps`, and opens any app by name with `open <app>` and closes one with `close <app>`; `ps` lists open windows and `theme <name>` jumps straight to a wallpaper. Files filters entries live as you type, creates, renames and deletes your own folders and files (built-in entries are protected), right-clicking a titlebar offers Minimize/Maximize/Close, and Ctrl+C/X/V copy, cut and paste in Notes (with drag-to-select text), the Terminal and Sky AI. Deleted files land in the Trash (restore or empty it from the pill in Files), you can drag to select Terminal output and copy it anywhere, Ctrl+F finds text in Notes, and the new Sky Store app (also reached from the sky-store folder in Files) downloads featured apps with a progress readout - OPEN then launches the ones backed by real apps (Sky Paint+, Todo Sky, Pixel Quest).

## 🗂️ Folder structure — thousands tracked, 100,000+ generated

Sky OS is laid out like a real modern OS: **8,539 folders in git**
(6,803 documented subsystem entries, each with its own README), plus a
generator mode that materialises the complete **100,000+ folder
deployment matrix** locally in ~12 seconds:

```bash
python3 tools/generate_structure.py            # canonical tracked tree (this repo)
python3 tools/generate_structure.py --full     # FULL matrix -> ./generated-tree (274,992 folders)
make full-tree                                 # same, via make
```

(Verified: `--full` generates **274,992 folders** — every locale ×
component, driver family × bus × device class × chipset variant, app ×
module × layer × architecture, Sky AI skill × handler × locale, and the
test-suite matrix. Git carries the curated subset because 100k empty
folders would each need a file and make the repo uncloneable; the
generator is the source of truth, the generated tree is git-ignored.)

```
Sky-OS/
├── bootloader/        Sky Boot stage-1 (SeaBIOS→protected mode), UEFI/BIOS, Secure Boot
├── kernel/            ★ the running kernel: arch/x86_32 boot stub, core, drivers
│                      (VGA text/VBE framebuffer/serial/PS2 keyboard+mouse/PIT/RTC/PCI/ATA), lib,
│                      subsystems (terminal, shell, gui desktop), linker.ld
├── drivers/           display/GPU (Intel/NVIDIA/AMD/virtio), input+biometrics, audio,
│                      network, storage, USB/PCI/ACPI platform, sensors, bluetooth…
├── system/            core services (sky-init, sessions, login, window manager,
│   core-services/     power, updates, packages) + daemons (network, audio, VPN…)
├── userspace/         sky-shell, Sky Terminal, system binaries
├── libs/              sky-libc, sky-ui, sky-gfx, sky-network, sky-media, sky-crypto…
├── native-apps/       40+ apps with full project layouts (src/ui/assets/tests/docs):
│                      sky-ai-app, sky-files, sky-browser-native, sky-store, sky-settings,
│                      sky-terminal-app, sky-paint, sky-games, sky-system-monitor,
│                      sky-disk-manager, sky-backup, sky-contacts, sky-mail, sky-maps…
├── sky-ai/            ★ THE ASSISTANT (native design): core brain/intent-router/planner,
│                      voice (STT/TTS/wake-word/audio pipeline), NLU, skills
│                      (system-control, productivity, media, smart-home, web, coding),
│                      vision, learning/routines, privacy (on-device/offline), orb UI, plugin SDK
├── graphics/          compositor, display manager, effects, themes, icons, cursors
├── audio/ · networking/ · security/ · filesystem/ (SkyFS) · power/
├── accessibility/     screen reader, magnifier, voice control, captions
├── localization/      96 locales × 12 components × 4 kinds (canonical matrix)
├── virtualization/    hypervisor, containers, compatibility layers, QEMU integration
├── developer/         Sky SDK, toolchain, Sky Studio IDE, debugger, profiler
├── testing/           unit/integration/e2e/perf per subsystem × arch × suite (canonical matrix)
├── qemu/              run scripts, configs (x86_64/arm64/riscv64), serial boot tests
├── tools/             build system, ISO/USB installers, packaging, diagnostics, recovery
├── installer/ · firmware/ · hardware-support/ · legal/ · community/ · examples/
├── docs/              QEMU guide, architecture, Sky AI spec, per-audience docs
├── config/ · assets/ · home-skeleton/ · scripts/ (incl. the no-web guard)
└── build/             artifacts from `make kernel` (sky.img etc., git-ignored)
```

## ✦ Sky AI (native)

Sky AI is designed into every layer (`sky-ai/`): a brain/intent engine
routing natural language to **skills** — system control (windows, apps,
settings, volume, network, power, files, search, appearance,
accessibility), productivity, media, smart-home, web and coding — plus
voice (speech-to-text, text-to-speech, “Hey Sky” wake word), routines,
on-device privacy modes and a plugin SDK for third-party skills.

Current native status: the **Sky AI app ships in the desktop** — chat with
it by typing (or use the Sky Shell's `sky-ai` command): it opens apps (any plain "open <app>" or "close <app>" works, e.g. "open notes"), rolls dice on request, sets themes by name ("set theme sunset") and tidies up with "close all",
tells the time, shows system info and can run shell commands (`run ls`),
all through the same kernel APIs. Voice I/O (STT/TTS/wake-word) is the
next milestone, binding to the native audio server. Specification &
skill catalogue: [`docs/SKY-AI.md`](docs/SKY-AI.md).

## 🛠️ Develop

```bash
make kernel          # build the boot image
make qemu            # boot it (graphical QEMU window)
make qemu-test       # headless serial boot test (needs qemu-system-x86)
make unicorn-test    # emulator boot test (pip install unicorn)
make structure       # regenerate the canonical folder tree
make full-tree       # generate the 100,000+ folder matrix locally
make check           # no-web guard + kernel build + boot test
make tree            # list every folder
```

## 📄 Docs

- [`docs/QEMU.md`](docs/QEMU.md) — build, boot, headless testing, troubleshooting
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — layer-by-layer native design
- [`docs/SKY-AI.md`](docs/SKY-AI.md) — Sky AI architecture & skill catalogue
- [`docs/FOLDER-TREE.txt`](docs/FOLDER-TREE.txt) — every tracked folder listed

## License

Sky OS is free software — see [`LICENSE`](LICENSE).
