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
