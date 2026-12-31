#!/usr/bin/env python3
"""Generate the complete Sky OS folder structure.

Every folder gets a README.md explaining its purpose, so Git tracks it
and contributors know what belongs there. Run from repo root:

    python3 tools/generate_structure.py
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

TREE = {
    "kernel": [
        "arch/x86_64", "arch/arm64", "arch/riscv64",
        "boot", "core/scheduler", "core/memory", "core/process", "core/thread",
        "core/sync", "core/timers", "core/signals",
        "vfs", "ipc", "security/capabilities", "security/modules",
        "syscall", "syscall/abi32", "syscall/abi64",
        "debug/tracing", "debug/profiling", "lib/kstring", "lib/kprintf",
        "drivers-core", "power", "include", "tests/unit", "tests/integration",
    ],
    "bootloader": [
        "uefi", "bios/legacy", "sky-boot/splash", "sky-boot/loader",
        "secure-boot/keys", "secure-boot/policies", "grub/themes",
    ],
    "drivers": [
        "display/gpu/intel", "display/gpu/nvidia", "display/gpu/amd",
        "display/gpu/sky-gpu", "display/framebuffer",
        "input/keyboard", "input/mouse", "input/touchpad",
        "input/touchscreen", "input/biometrics/fingerprint",
        "input/biometrics/face", "input/gamepad", "input/stylus",
        "audio/hda", "audio/usb-audio", "audio/bluetooth-audio",
        "network/ethernet", "network/wifi", "network/usb-network",
        "network/cellular",
        "storage/nvme", "storage/sata", "storage/usb-storage", "storage/sd-card",
        "hardware/platform/acpi", "hardware/platform/device-tree",
        "hardware/usb", "hardware/pci", "hardware/sensors",
        "hardware/battery", "hardware/camera", "hardware/printer",
        "hardware/bluetooth", "hardware/nfc", "hardware/gps",
    ],
    "system/core-services": [
        "sky-init", "session-manager", "login-manager", "display-manager",
        "window-manager/compositor", "window-manager/rules",
        "window-manager/effects", "power-manager", "update-manager",
        "package-manager", "notification-daemon", "clipboard-service",
        "search-indexer", "time-service", "locale-service",
    ],
    "system/daemons": [
        "network-manager", "bluetooth-manager", "audio-service",
        "media-service", "print-service", "scanner-service",
        "hotspot-service", "vpn-service", "sync-service", "backup-service",
    ],
    "userspace": [
        "bin", "sbin", "lib", "share/applications", "share/icons",
        "share/sounds", "share/wallpapers", "share/fonts",
        "shell/sky-shell/builtins", "shell/sky-shell/completion",
        "shell/sky-shell/history", "shell/sky-terminal",
    ],
    "libs": [
        "sky-libc/stdio", "sky-libc/stdlib", "sky-libc/string",
        "sky-libc/math", "sky-libc/time", "sky-libc/unistd",
        "sky-ui/widgets", "sky-ui/layout", "sky-ui/animations",
        "sky-ui/theming", "sky-ui/accessibility",
        "sky-gfx/2d", "sky-gfx/3d", "sky-gfx/text", "sky-gfx/fonts",
        "sky-network/stack", "sky-network/sockets", "sky-network/tls",
        "sky-media/codecs", "sky-media/image", "sky-media/audio", "sky-media/video",
        "sky-ai-sdk", "sky-json", "sky-sqlite", "sky-crypto",
    ],
    "native-apps": [
        "sky-ai-app", "sky-files", "sky-browser/browser-engine",
        "sky-browser/ui", "sky-store", "sky-settings/display",
        "sky-settings/sound", "sky-settings/network", "sky-settings/personalization",
        "sky-settings/accounts", "sky-settings/accessibility",
        "sky-terminal-app", "sky-editor", "sky-mail", "sky-calendar",
        "sky-music", "sky-photos", "sky-camera", "sky-calculator",
        "sky-weather", "sky-clock", "sky-contacts", "sky-maps",
        "sky-video", "sky-recorder", "sky-notes", "sky-tasks",
        "sky-paint", "sky-games", "sky-system-monitor", "sky-disk-manager",
        "sky-backup", "sky-help", "sky-login", "sky-lock",
    ],
    "sky-ai": [
        "core/brain", "core/intent-router", "core/planner",
        "core/context", "core/memory/short-term", "core/memory/long-term",
        "core/personality", "core/dialog",
        "voice/speech-to-text", "voice/text-to-speech",
        "voice/wakeword", "voice/audio-pipeline", "voice/noise-suppression",
        "nlu/language-understanding", "nlu/entities", "nlu/synonyms",
        "skills/system-control/windows", "skills/system-control/apps",
        "skills/system-control/settings", "skills/system-control/volume",
        "skills/system-control/network", "skills/system-control/power",
        "skills/system-control/files", "skills/system-control/search",
        "skills/system-control/appearance", "skills/system-control/accessibility",
        "skills/productivity/notes", "skills/productivity/calendar",
        "skills/productivity/reminders", "skills/productivity/tasks",
        "skills/media/music", "skills/media/photos", "skills/media/video",
        "skills/smart-home/lights", "skills/smart-home/thermostat",
        "skills/smart-home/security", "skills/web/search",
        "skills/web/open-sites", "skills/coding/run-code",
        "vision/screen-understanding", "vision/ocr", "vision/object-detection",
        "learning/user-profile", "learning/routines", "learning/automations",
        "learning/suggestions",
        "privacy/on-device", "privacy/permissions", "privacy/offline-mode",
        "ui/orb-avatar", "ui/waveform", "ui/chat-panel", "ui/voice-panel",
        "sdk/api", "sdk/plugins", "sdk/custom-commands",
        "models/manifests", "models/model-cards", "tests/voice-commands",
        "tests/intents", "tests/skills",
    ],
    "graphics": [
        "compositor", "display-manager/multi-monitor", "display-manager/hdr",
        "effects/blur", "effects/shadows", "effects/animations",
        "themes/icons", "themes/cursors", "wallpapers/static",
        "wallpapers/dynamic", "wallpapers/live",
    ],
    "audio": ["server", "mixer", "effects", "spatial-audio", "recorder"],
    "networking": [
        "stack/tcp-ip", "stack/dns", "stack/dhcp", "firewall",
        "vpn", "hotspot", "proxies", "diagnostics",
    ],
    "security": [
        "kernel-security", "encryption/disk", "encryption/files",
        "encryption/network", "sandboxing", "permissions",
        "vault/keyring", "authentication/password",
        "authentication/biometric", "authentication/2fa",
        "updates/signing", "audit-logs", "privacy-telemetry",
    ],
    "filesystem": [
        "vfs", "skyfs/journaling", "skyfs/snapshots", "skyfs/compression",
        "fuse", "mounts", "quotas", "recovery", "sync",
    ],
    "accessibility": [
        "screen-reader", "screen-magnifier", "voice-control",
        "captions", "switch-control", "high-contrast", "motor-assistance",
    ],
    "localization": [
        "languages/en", "languages/sw", "languages/fr", "languages/es",
        "languages/ar", "keyboard-layouts", "locales", "fonts/unicode",
        "fonts/emoji", "fonts/arabic", "fonts/cjk",
    ],
    "power": ["management", "battery", "thermal", "sleep", "hibernate", "profiles"],
    "virtualization": [
        "hypervisor", "containers", "compatibility/windows-apps",
        "compatibility/android-apps", "compatibility/linux-apps",
    ],
    "developer": [
        "sdk/toolchain", "sdk/debugger", "sdk/profiler", "sdk/apis",
        "ide/sky-studio/editor", "ide/sky-studio/preview",
        "ide/sky-studio/debugger", "documentation", "examples",
    ],
    "testing": [
        "unit", "integration", "e2e", "performance/benchmarks",
        "accessibility-tests", "sky-ai-tests", "hardware-in-loop",
        "fuzzing",
    ],
    "tools": [
        "build-system", "installer/iso-creator", "installer/usb-installer",
        "packaging", "diagnostics", "recovery-tools", "firmware-flasher",
    ],
    "scripts": ["build", "ci", "release", "dev-setup"],
    "config": ["defaults", "system", "users", "keybindings"],
    "assets": [
        "branding/logo", "branding/marketing", "icons/app-icons",
        "icons/system-icons", "wallpapers", "sounds/startup",
        "sounds/notifications", "sounds/voice", "animations/boot",
        "animations/login",
    ],
    "docs": [
        "architecture/kernel", "architecture/boot", "architecture/graphics",
        "architecture/audio", "architecture/networking",
        "architecture/filesystem", "architecture/security",
        "sky-ai/spec", "sky-ai/commands", "sky-ai/skills",
        "user-guide", "developer-guide", "design-system",
        "api-reference", "whitepapers",
    ],
    "installer": ["iso", "live-usb", "recovery-image", "oem"],
    "firmware": ["peripherals", "system-firmware", "updates"],
    "hardware-support": ["compatibility-lists", "tested-devices", "drivers-status"],
    "legal": ["licenses", "third-party", "trademarks"],
    "community": ["wallpapers", "themes", "plugins", "translations", "events"],
    "examples": ["hello-sky", "sky-ai-plugin", "custom-app", "custom-skill", "custom-theme"],
    "home-skeleton": [
        "Documents", "Pictures/Screenshots", "Pictures/Camera",
        "Music", "Videos", "Downloads", "Projects", "Desktop",
    ],
    "web": [
        "css/themes", "css/components",
        "js/core", "js/os", "js/sky-ai/brain", "js/sky-ai/voice",
        "js/sky-ai/skills", "js/sky-ai/ui",
        "js/apps", "js/components", "assets/wallpapers", "assets/icons",
        "public/sounds",
    ],
    "qemu": [
        "configs/x86_64", "configs/arm64", "configs/riscv64",
        "scripts", "images", "guest-agent", "tests",
    ],
    "build": [
        "kernel", "bootloader", "images",
    ],
}

DESCRIPTIONS = {
    "kernel": "The Sky kernel — the heart of the OS: scheduling, memory, processes, syscalls and hardware abstraction.",
    "bootloader": "Boot chain: UEFI/BIOS bootloaders, secure boot and the Sky Boot splash/loader.",
    "drivers": "Hardware drivers for display, input, audio, network, storage and platform devices.",
    "system": "Core OS services and daemons (init, sessions, window manager, power, updates).",
    "userspace": "Everything that runs above the kernel: shell, terminal and user-space binaries/libraries.",
    "libs": "Sky system libraries other programs build on: sky-libc, sky-ui, sky-gfx, sky-network, sky-media.",
    "native-apps": "Built-in Sky OS applications (native build). The web/ folder is the runnable reference implementation of these.",
    "sky-ai": "Sky AI — the built-in voice/text assistant that can control the ENTIRE OS. Brain, voice, NLU, skills, vision, learning, privacy and UI.",
    "graphics": "Compositor, display manager, visual effects, themes, icons, cursors and wallpapers.",
    "audio": "Sky Audio server, mixer and effects — the pipe all sound flows through.",
    "networking": "TCP/IP stack, DNS, DHCP, firewall, VPN, hotspot and network diagnostics.",
    "security": "Encryption, sandboxing, permissions, vault, authentication and signed updates.",
    "filesystem": "VFS + SkyFS: journaling, snapshots, compression, mounts, quotas and recovery.",
    "accessibility": "Screen reader, magnifier, voice control, captions and motor assistance — accessibility is core, not an add-on.",
    "localization": "Languages (English, Swahili, French, Spanish, Arabic…), keyboard layouts, locales and fonts.",
    "power": "Power management, battery awareness, thermal control, sleep/hibernate and power profiles.",
    "virtualization": "Hypervisor, containers and compatibility layers for Windows/Linux/Android apps.",
    "developer": "Sky SDK, toolchain, Sky Studio IDE, debugger, profiler and developer documentation.",
    "testing": "Unit, integration, e2e, performance, accessibility and Sky AI test suites.",
    "tools": "Build system, installers, packaging, diagnostics and recovery tools.",
    "scripts": "Developer and CI/release automation scripts.",
    "config": "Default system/user configuration and keybindings.",
    "assets": "Branding, icons, wallpapers, sounds and animations shipped with Sky OS.",
    "docs": "Architecture docs, Sky AI spec & command reference, user/developer guides and design system.",
    "installer": "ISO, live-USB and recovery image builders.",
    "firmware": "System and peripheral firmware blobs and update tooling.",
    "hardware-support": "Hardware compatibility lists and driver status tracking.",
    "legal": "Licenses, third-party notices and trademark guidelines.",
    "community": "Community wallpapers, themes, plugins, translations and events.",
    "examples": "Sample projects: hello-sky app, Sky AI plugins/skills and custom themes.",
    "home-skeleton": "Template home directory copied for every new Sky OS user account.",
    "web": "THE RUNNABLE SKY OS — a complete desktop environment (windows, taskbar, 14 apps, control center) plus Sky AI, implemented in web tech so it runs anywhere today.",
}


# ══════════════════════════════════════════════════════════════
#  EXPANSION — every app/service/skill/library gets a full
#  internal layout (src, include, ui, assets, tests, docs…),
#  and every hardware family gets per-model driver folders.
# ══════════════════════════════════════════════════════════════

# Every native app: complete internal project layout
for _app in sorted({p.split("/")[0] for p in TREE["native-apps"]}):
    for _s in ["src/core", "src/services", "src/utils", "src/models",
               "include/api", "include/internal", "ui/views", "ui/widgets",
               "ui/controllers", "ui/viewmodels", "assets/icons",
               "assets/sounds", "assets/localization", "tests/unit",
               "tests/integration", "tests/e2e", "docs", "packaging"]:
        TREE["native-apps"].append(f"{_app}/{_s}")

# Every system service/daemon: src + config + tests + monitoring
for _top in ["system/core-services", "system/daemons"]:
    for _svc in sorted({p.split("/")[0] for p in TREE[_top]}):
        for _s in ["src/handlers", "src/workers", "src/api", "config",
                   "tests/unit", "tests/integration", "monitoring", "docs"]:
            TREE[_top].append(f"{_svc}/{_s}")

# Every Sky AI skill: handlers, prompts, examples, tests
for _skill in sorted({p for p in TREE["sky-ai"] if p.startswith("skills/")}):
    for _s in ["handlers", "prompts", "examples", "tests", "docs"]:
        TREE["sky-ai"].append(f"{_skill}/{_s}")
for _s in ["core/brain/tools", "core/brain/plugins", "voice/dialog-streaming",
           "voice/speaker-identification", "nlu/intent-training",
           "nlu/sentiment", "vision/face-recognition", "vision/gesture",
           "learning/recommendations", "privacy/data-export",
           "sdk/cli", "sdk/testing-harness", "tests/golden-dataset",
           "tests/performance", "models/quantized", "models/tokenizers"]:
    TREE["sky-ai"].append(_s)

# Every library: include/src/tests/examples layout
for _lib in sorted({p.split("/")[0] for p in TREE["libs"]}):
    for _s in ["include", "src/core", "src/platform", "tests/unit",
               "tests/integration", "examples", "docs", "fuzzing"]:
        TREE["libs"].append(f"{_lib}/{_s}")

# Hardware: per-chipset / per-model driver folders
for _m in ["intel-gpu", "nvidia-rtx", "amd-radeon", "apple-silicon-gpu",
           "virtio-gpu", "qemu-virtio"]:
    TREE["drivers"].append(f"display/gpu/{_m}")
for _m in ["usb-hid", "bluetooth-hid", "i2c-hid", "spi-touch",
           "ps2", "serial-ports", "special-keys"]:
    TREE["drivers"].append(f"input/{_m}")
for _m in ["intel-wifi", "realtek", "broadcom", "qualcomm",
           "virtio-net", "usb-tethering"]:
    TREE["drivers"].append(f"network/{_m}")
for _m in ["virtio-blk", "ahci", "nvme-queues", "mmc", "ufs"]:
    TREE["drivers"].append(f"storage/{_m}")
for _m in ["codecs", "hdmi-audio", "usb-headsets", "jack-detection"]:
    TREE["drivers"].append(f"audio/{_m}")
for _m in ["accelerometer", "gyroscope", "magnetometer", "barometer",
           "light-sensor", "proximity", "temperature"]:
    TREE["drivers"].append(f"hardware/sensors/{_m}")
for _m in ["xhci", "ehci", "ohci", "usb4"]:
    TREE["drivers"].append(f"hardware/usb/{_m}")
for _m in ["wifi-bt-combo", "ble-beacons", "audio-codec-bt"]:
    TREE["drivers"].append(f"hardware/bluetooth/{_m}")

# Kernel: deeper subsystems (incl. the QEMU-bootable x86_32 port)
TREE["kernel"] += [
    "arch/x86_32", "arch/x86_32/gdt", "arch/x86_32/idt", "arch/x86_32/pic",
    "arch/x86_32/pit", "arch/x86_32/apic", "arch/x86_32/boot",
    "core/memory/paging", "core/memory/vm", "core/memory/kmalloc",
    "core/memory/slab", "core/process/fork", "core/process/exec",
    "core/scheduler/mlfq", "core/scheduler/load-balancer",
    "core/interrupts", "core/ipc/message-queues", "core/ipc/shared-memory",
    "core/ipc/pipes", "core/console", "core/tty",
    "subsystems/terminal", "subsystems/shell", "subsystems/framebuffer",
    "subsystems/elf-loader", "subsystems/initramfs", "subsystems/procfs",
    "subsystems/devfs", "subsystems/sysfs", "drivers/vga", "drivers/serial",
    "drivers/keyboard", "drivers/timer", "drivers/rtc", "drivers/pit",
    "drivers/pic", "lib/kmath", "lib/ctype", "lib/stdio", "lib/stdlib",
    "qemu", "qemu/configs", "qemu/scripts",
]

# Graphics / audio / networking / security / filesystem depth
TREE["graphics"] += [f"compositor/{s}" for s in ["damage-tracking", "surface-tree", "input-routing", "xdg-shell", "layer-shell", "screenshot"]]
TREE["graphics"] += [f"effects/{s}" for s in ["rounded-corners", "backdrop-blur", "shadows", "transparency", "animations/spring-physics"]]
TREE["audio"] += [f"server/{s}" for s in ["streams", "routing", "devices", "latency"]] + ["codecs/opus", "codecs/flac", "codecs/aac"]
TREE["networking"] += [f"stack/{s}" for s in ["arp", "icmp", "ipv6", "udp", "quic"]] + ["diagnostics/ping", "diagnostics/traceroute", "diagnostics/speedtest"]
TREE["security"] += [f"authentication/{s}" for s in ["passwordless", "webauthn", "family-accounts"]] + ["sandboxing/profiles", "sandboxing/seccomp-like", "vault/backup", "audit-logs/viewer"]
TREE["filesystem"] += [f"skyfs/{s}" for s in ["checksums", "encryption-at-rest", "deduplication", "trim"]] + ["tools/fsck", "tools/imaging"]

# Web build depth
TREE["web"] += [
    "js/os/notifications", "js/os/widgets", "js/os/virtual-desktops",
    "js/apps/paint", "js/apps/games", "js/apps/system", "js/apps/media",
    "js/tests", "js/tests/e2e", "js/tests/skills",
    "qemu", "qemu/configs", "qemu/images", "qemu/guest-agent",
    "public/wallpapers", "public/avatars", "tools",
]

# Docs / testing / tools / installer depth
TREE["docs"] += [f"qemu/{s}" for s in ["x86_64", "arm64", "riscv64", "headless-testing", "debugging"]]
TREE["docs"] += [f"kernel/{s}" for s in ["memory", "scheduling", "interrupts", "drivers", "boot-process"]]
TREE["docs"] += [f"sky-ai/{s}" for s in ["routines", "voice", "personality", "troubleshooting"]]
TREE["testing"] += [f"qemu/{s}" for s in ["boot-tests", "serial-tests", "snapshot-tests"]]
TREE["tools"] += [f"qemu/{s}" for s in ["image-builder", "serial-console", "snapshot-manager"]]
TREE["installer"] += [f"automated/{s}" for s in ["kickstart", "preseed", "unattended"]]
TREE["virtualization"] += ["images", "snapshots", "guest-tools", "qemu-integration"]

# New DESCRIPTIONS for topped-level additions
DESCRIPTIONS.update({
    "qemu": "QEMU support: machine configs (x86_64/arm64/RISC-V), run scripts, headless serial boot tests and image builders — Sky OS boots and is testable in QEMU.",
    "build": "Artifacts produced by `make kernel` / `make image` (git-ignored): the Sky kernel ELF/binary and the bootable floppy image `sky.img`.",
})


def write_readme(folder: Path, title: str) -> None:
    readme = folder / "README.md"
    if readme.exists():
        return
    top = folder.relative_to(ROOT).parts[0] if folder != ROOT else ""
    desc = DESCRIPTIONS.get(top, f"Part of the Sky OS `{folder.relative_to(ROOT)}` subsystem.")
    if folder.name == "README.md":
        return
    readme.write_text(
        f"# {title}\n\n{desc}\n\n"
        f"> Part of **Sky OS** — see the root `README.md` and `docs/architecture/`.\n"
        f"> Runnable-web mirror of this subsystem lives under `web/` where applicable.\n",
        encoding="utf-8",
    )


def main() -> None:
    count = 0
    for top, subs in TREE.items():
        base = ROOT / top
        base.mkdir(parents=True, exist_ok=True)
        write_readme(base, top.replace("-", " ").replace("_", " ").title())
        count += 1
        for sub in subs:
            folder = base / sub
            folder.mkdir(parents=True, exist_ok=True)
            write_readme(folder, folder.name.replace("-", " ").replace("_", " ").title())
            count += 1
    print(f"Sky OS structure ready: {count} folders under {ROOT}")


if __name__ == "__main__":
    main()
