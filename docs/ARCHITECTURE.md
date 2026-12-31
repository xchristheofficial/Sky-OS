# Sky OS — Architecture Overview

Sky OS is designed as a complete modern OS. The repo root is the **native
blueprint** (kernel → drivers → services → userspace → apps); `web/` is a
**working reference implementation** of the same layers in web technology, so
Sky OS runs anywhere today while the native build matures.

## Layers (bottom → top)

1. **Bootloader** (`bootloader/`) — UEFI/BIOS chain, Secure Boot, Sky Boot.
2. **Kernel** (`kernel/`) — arch ports (x86_64, arm64, riscv64), scheduler,
   memory manager, process/thread model, synchronisation, VFS, IPC,
   capability security, syscall ABI, power and debug/tracing.
3. **Drivers** (`drivers/`) — GPU/display, input (incl. biometrics),
   audio, networking, storage, USB/PCI/ACPI platform, sensors.
4. **Core services & daemons** (`system/`) — sky-init, session/login/display
   managers, the window-manager compositor, power/update/package managers,
   notification daemon, clipboard, search indexer; network/bluetooth/audio/
   media/print/VPN daemons.
5. **Graphics & audio** (`graphics/`, `audio/`) — compositor (blur, shadows,
   animations), multi-monitor/HDR display manager, Sky Audio server.
6. **Libraries** (`libs/`) — sky-libc, sky-ui, sky-gfx, sky-network,
   sky-media: the surfaces apps program against.
7. **Userspace** (`userspace/`) — sky-shell + Sky Terminal, system binaries.
8. **Native apps** (`native-apps/`) — 36 built-in applications.
9. **Sky AI** (`sky-ai/`) — cross-cutting assistant that sits *above* all
   layers and drives them through service APIs (web mirror:
   `web/js/sky-ai/` + `web/js/os/control-api.js`).
10. **Platform concerns** — `networking/`, `security/`, `filesystem/`
    (VFS + SkyFS), `accessibility/`, `localization/`, `power/`,
    `virtualization/` (incl. Windows/Linux/Android compatibility layers).

## Web reference implementation (`web/`)

| Native subsystem | Web mirror | Notes |
|---|---|---|
| Window manager / compositor | `web/js/os/window-manager.js` | drag, focus z-order, min/max/close |
| Core services | `web/js/os/control-api.js` | the one API everything drives |
| Native apps | `web/js/apps/` | 14 apps: Sky AI, Files, Browser, Notes, Terminal, Settings, Calculator, Music, Photos, Calendar, Mail, Store, Weather, Clock |
| Sky shell | `web/js/apps/terminal-core.js` | shared by Terminal app **and** Sky AI |
| Sky AI | `web/js/sky-ai/{brain,voice,ui}.js` | intents→skills→Control API; STT/TTS/wake word |
| Session/display mgr | `web/js/main.js` | boot → lock → desktop → taskbar |

State (theme, wallpaper, accent, volume, brightness, toggles, notes) persists
in `localStorage`, mirroring the native per-user config in `config/users/`.

## Folder count

517 directories, 437 with subsystem READMEs — regenerate any time with:

```bash
python3 tools/generate_structure.py
```
