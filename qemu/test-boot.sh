#!/usr/bin/env bash
# Sky OS — headless QEMU boot test.
#
# Boots build/sky.img with NO display and drives COM1 over a QEMU
# socket chardev (see qemu/test-serial.py for why: unbuffered output,
# prompt-synchronised input, no stdio/TTY or sleep-timeline races):
#   banner -> boot log -> sign-in -> help -> echo -> uptime -> ...
#
#   ./qemu/test-boot.sh            # uses system qemu-system-x86_64/i386
#   QEMU_BIN=/path/to/qemu-system-x86_64 ./qemu/test-boot.sh
#
# Exit code 0 = Sky OS booted in QEMU and the shell answered correctly.
set -uo pipefail
cd "$(dirname "$0")/.."

IMG="build/sky.img"

if [ ! -f "$IMG" ]; then
  echo "Building Sky OS boot image..."
  make -C kernel >/dev/null || { echo "BUILD FAILED"; exit 1; }
fi

exec python3 qemu/test-serial.py
