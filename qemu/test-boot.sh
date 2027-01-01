#!/usr/bin/env bash
# Sky OS — headless QEMU boot test.
#
# Boots build/sky.img with NO display, pipes Sky Shell commands into
# the serial console (COM1), captures everything the kernel prints,
# and asserts on the log:
#   banner -> boot log -> login sign-in -> help -> echo -> uptime -> ...
#
#   ./qemu/test-boot.sh            # uses system qemu-system-x86_64/i386
#   QEMU_BIN=/path/to/qemu-system-x86_64 ./qemu/test-boot.sh
#
# Exit code 0 = Sky OS booted in QEMU and the shell answered correctly.
set -uo pipefail
cd "$(dirname "$0")/.."

IMG="build/sky.img"
LOG="build/qemu-test.log"

if [ ! -f "$IMG" ]; then
  echo "Building Sky OS boot image..."
  make -C kernel >/dev/null || { echo "BUILD FAILED"; exit 1; }
fi

QEMU_BIN="${QEMU_BIN:-}"
if [ -z "$QEMU_BIN" ]; then
  if command -v qemu-system-x86_64 >/dev/null 2>&1; then QEMU_BIN=qemu-system-x86_64;
  elif command -v qemu-system-i386 >/dev/null 2>&1; then QEMU_BIN=qemu-system-i386;
  else
    echo "ERROR: QEMU not found. Install qemu-system-x86 (see docs/QEMU.md)." >&2
    echo "Fallback decoder test (no QEMU needed): python3 qemu/test-unicorn.py" >&2
    exit 1
  fi
fi

echo "Booting Sky OS headlessly in QEMU ($QEMU_BIN)..."
echo "Serial log -> $LOG"

# Feed commands with pauses so each line is echoed & executed before
# the next arrives (the GUI polls serial between renders). The first
# Enters sign in at the GUI login greeter — one lands after the splash
# regardless of boot speed, and any extras just re-prompt the shell —
# so `help` reaches the shell instead of being eaten as a password.
(
  sleep 3; printf '\n'
  sleep 1; printf '\n'
  sleep 1; printf '\n'
  sleep 2; printf 'help\n'
  sleep 2; printf 'echo Sky AI ready\n'
  sleep 2; printf 'uptime\n'
  sleep 2; printf 'skyfetch\n'
  sleep 2; printf 'date\n'
  sleep 2; printf 'ls\n'
  sleep 2; printf 'shutdown\n'
  sleep 3
) | timeout 60 "$QEMU_BIN" \
  -machine pc -cpu qemu32 -m 64M \
  -drive file="$IMG",format=raw,if=floppy \
  -boot order=a -display none -serial stdio -monitor none \
  > "$LOG" 2>&1 || true

echo "----- captured serial console -----"
cat "$LOG"
echo "-----------------------------------"

fail=0
check() { # check <needle> <label>
  if grep -qF "$1" "$LOG"; then echo "  PASS  $2";
  else echo "  FAIL  $2 (missing: $1)"; fail=1; fi
}
check "Sky OS 1.0"        "boot banner printed"
check "SkyKernel 1.0"     "kernel boot log printed"
check "Sky Shell ready"   "shell initialised"
check "sky@skyos"         "shell prompt shown"
check "show this help"    "`help` answered"
check "native-apps/"      "`ls` answered (folder listing)"
check "Sky AI ready"      "`echo` answered"
check "seconds (SkyKernel uptime)" "`uptime` answered"
check "Uptime:"           "`skyfetch` answered (system info)"
check "Shell:   Sky Shell" "`date`/`skyfetch` session alive"
check "Shutting down"     "`shutdown` reached power-off port"

if [ "$fail" -eq 0 ]; then
  echo "QEMU BOOT TEST: PASS — Sky OS boots and the Sky Shell works over serial."
else
  echo "QEMU BOOT TEST: FAIL — see log above ($LOG)." >&2
  # Surface the serial log tail as a GitHub check annotation (base64) so
  # failures stay diagnosable from the check-runs API alone.
  enc=$(tail -c 3000 "$LOG" | base64 -w0)
  echo "::error title=Sky OS QEMU serial log tail (base64)::${enc}"
fi
exit $fail
