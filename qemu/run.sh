#!/usr/bin/env bash
# Sky OS — run the native kernel in QEMU (graphical window).
#
#   ./qemu/run.sh              # boot sky.img in a QEMU window
#   ./qemu/run.sh --serial     # also mirror the serial console to stdio
#   QEMU_BIN=qemu-system-i386 ./qemu/run.sh
#   MEM=128 ./qemu/run.sh
#
# Builds build/sky.img first if it is missing or older than the sources.
set -euo pipefail
cd "$(dirname "$0")/.."

IMG="build/sky.img"
if [ ! -f "$IMG" ] || [ -n "$(find kernel bootloader -newer "$IMG" -name '*.c' -o -newer "$IMG" -name '*.S' -o -newer "$IMG" -name '*.h' 2>/dev/null | head -1)" ]; then
  echo "Building Sky OS boot image..."
  make -C kernel image >/dev/null 2>&1 || make -C kernel
  make -C kernel >/dev/null
fi

QEMU_BIN="${QEMU_BIN:-}"
if [ -z "$QEMU_BIN" ]; then
  if command -v qemu-system-x86_64 >/dev/null 2>&1; then QEMU_BIN=qemu-system-x86_64;
  elif command -v qemu-system-i386 >/dev/null 2>&1; then QEMU_BIN=qemu-system-i386;
  else
    echo "ERROR: no QEMU found. Install it first (see docs/QEMU.md):" >&2
    echo "  Debian/Ubuntu: sudo apt install qemu-system-x86" >&2
    echo "  macOS:         brew install qemu" >&2
    echo "  Fedora:        sudo dnf install qemu-system-x86" >&2
    exit 1
  fi
fi

SERIAL_ARGS=()
if [ "${1:-}" = "--serial" ]; then
  SERIAL_ARGS=(-serial stdio)
fi

echo "Booting Sky OS in QEMU ($QEMU_BIN, ${MEM:-64} MiB)..."
echo "Type 'help' in the Sky Shell. Ctrl-C quits the serial console; in the window use Ctrl-Alt-G to release the mouse, then close or Ctrl-C."
exec "$QEMU_BIN" \
  -machine pc \
  -cpu qemu32 \
  -m "${MEM:-64}M" \
  -drive file="$IMG",format=raw,if=floppy \
  -boot order=a \
  -vga std \
  -monitor none \
  "${SERIAL_ARGS[@]}"
