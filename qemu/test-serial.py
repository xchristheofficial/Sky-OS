#!/usr/bin/env python3
"""Sky OS — headless QEMU boot test (expect-style serial driver).

Boots build/sky.img in QEMU with no display, attaches the guest's
COM1 to a Unix-socket chardev, and drives the Sky Shell over it:
waits for the shell prompt (signing in at the GUI login greeter
with bare Enters when needed), sends each command only after the
previous prompt, and asserts on the captured serial transcript.

Why a socket instead of `-serial stdio` + a timed pipe? The stdio
chardev buffers guest output when stdout is redirected to a file
(lost when the timeout kill lands) and a blind sleep timeline races
SeaBIOS, the splash screen and the login greeter. Reading the
socket gives unbuffered output and prompt-synchronised input, so
the test is deterministic on slow CI runners.

Usage:  make qemu-test        (or: python3 qemu/test-serial.py)
Env:    QEMU_BIN=/path/to/qemu-system-x86_64
Exit code 0 = booted, signed in, shell answered, shutdown powered off.
"""

import base64
import os
import select
import shutil
import socket
import subprocess
import sys
import time
import traceback
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
IMG = ROOT / "build" / "sky.img"
LOG = ROOT / "build" / "qemu-test.log"
ERR_LOG = ROOT / "build" / "qemu-stderr.log"
DEBUG_LOG = ROOT / "build" / "qemu-debug.log"
SOCK = ROOT / "build" / "qemu-serial.sock"
MON_SOCK = ROOT / "build" / "qemu-monitor.sock"
PROMPT = "sky@skyos:~$ "

COMMANDS = [
    ("help", "show this help"),
    ("echo Sky AI ready", "Sky AI ready"),
    ("uptime", "seconds (SkyKernel uptime)"),
    ("skyfetch", "Uptime:"),
    ("date", "Shell:"),
    ("ls", "native-apps/"),
]

CHECKS = [
    ("Sky OS 1.0", "boot banner printed"),
    ("SkyKernel 1.0", "kernel boot log printed"),
    ("Sky Shell ready", "shell initialised"),
    (PROMPT.strip(), "shell prompt shown"),
]


def find_qemu():
    env = os.environ.get("QEMU_BIN")
    if env:
        return env
    for name in ("qemu-system-x86_64", "qemu-system-i386"):
        path = shutil.which(name)
        if path:
            return path
    return None


class SerialDriver:
    def __init__(self, sock):
        self.sock = sock
        self.buf = bytearray()

    def _pump(self, timeout):
        """Read whatever arrives within `timeout` seconds."""
        end = time.time() + timeout
        while time.time() < end:
            ready, _, _ = select.select([self.sock], [], [], 0.2)
            if not ready:
                continue
            try:
                chunk = self.sock.recv(65536)
            except OSError:
                return False
            if not chunk:
                return False
            self.buf += chunk
            return True
        return True

    def text(self):
        return bytes(self.buf).replace(b"\r", b"").decode("utf-8", "replace")

    def wait_for_prompt(self, timeout, nudge=False):
        """Wait until the shell prompt appears. With nudge=True, send a
        bare Enter every 2 s meanwhile — at the GUI login greeter that
        signs in, in the text shell it just re-prompts."""
        deadline = time.time() + timeout
        last_nudge = 0.0
        while time.time() < deadline:
            if self.text().endswith(PROMPT):
                return True
            if nudge and time.time() - last_nudge >= 2.0:
                self.send("\n")
                last_nudge = time.time()
            self._pump(0.5)
        return self.text().endswith(PROMPT)

    def send(self, line):
        self.sock.sendall(line.encode())

    def run_command(self, cmd, timeout=10):
        mark = len(self.buf)
        self.send(cmd + "\n")
        deadline = time.time() + timeout
        while time.time() < deadline:
            # prompt for THIS command must appear after `mark`
            tail = bytes(self.buf[mark:]).replace(b"\r", b"").decode("utf-8", "replace")
            if tail.endswith(PROMPT):
                return True
            self._pump(0.5)
        tail = bytes(self.buf[mark:]).replace(b"\r", b"").decode("utf-8", "replace")
        return tail.endswith(PROMPT)


def annotate(title, payload_bytes):
    if not payload_bytes:
        return
    enc = base64.b64encode(payload_bytes).decode()
    print(f"::error title={title}::{enc}")


def query_monitor():
    """Ask the still-running guest where it is stuck: registers + status.
    EIP lands in SeaBIOS (0xFxxxx), stage-1 (0x7xxx), or the kernel
    (0x1xxxx+) — or a reset loop — which localises a silent boot."""
    out = bytearray()
    try:
        mon = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        mon.settimeout(2)
        mon.connect(str(MON_SOCK))
        for cmd in (b"info status\n", b"info registers\n"):
            mon.sendall(cmd)
            end = time.time() + 2
            while time.time() < end:
                try:
                    chunk = mon.recv(65536)
                except socket.timeout:
                    break
                if not chunk:
                    break
                out += chunk
                if out.rstrip().endswith(b"(qemu)"):
                    break
        mon.close()
    except OSError as exc:
        out += f"\nmonitor query failed: {exc}".encode()
    return bytes(out)


def main():
    if not IMG.exists():
        print(f"{IMG} not found — build it first: make kernel")
        return 1
    qemu = find_qemu()
    if not qemu:
        print("ERROR: QEMU not found. Install qemu-system-x86 (see docs/QEMU.md).")
        print("Fallback decoder test (no QEMU needed): python3 qemu/test-unicorn.py")
        return 1

    SOCK.unlink(missing_ok=True)
    MON_SOCK.unlink(missing_ok=True)
    print(f"Booting Sky OS headlessly in QEMU ({qemu})...")
    print(f"Serial log -> {LOG.relative_to(ROOT)}")

    err_f = open(ERR_LOG, "wb")
    proc = subprocess.Popen(
        [
            qemu,
            "-machine", "pc", "-cpu", "qemu32", "-m", "64M",
            "-drive", f"file={IMG},format=raw,if=floppy",
            "-boot", "order=a",
            "-display", "none",
            "-chardev", f"socket,path={SOCK},server=on,wait=on,id=ser0",
            "-serial", "chardev:ser0",
            "-d", "guest_errors,cpu_reset",
            "-D", str(DEBUG_LOG),
            "-monitor", f"unix:{MON_SOCK},server,nowait",
        ],
        stdin=subprocess.DEVNULL,
        stdout=err_f,
        stderr=subprocess.STDOUT,
    )

    driver = None
    powered_off = False
    driver_error = ""
    monitor_info = b""
    try:
        # wait=on: QEMU holds the guest at reset until we connect, so
        # no early boot output can be missed.
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        deadline = time.time() + 15
        while True:
            try:
                sock.connect(str(SOCK))
                break
            except OSError:
                if time.time() > deadline or proc.poll() is not None:
                    raise RuntimeError(f"could not connect to QEMU serial socket; "
                                       f"QEMU exited early (rc={proc.poll()}), see {ERR_LOG}")
                time.sleep(0.2)
        driver = SerialDriver(sock)

        prompted = driver.wait_for_prompt(timeout=45, nudge=True)
        print(f"shell prompt reached: {prompted}")

        answered = {}
        for cmd, needle in COMMANDS:
            ok = driver.run_command(cmd)
            answered[cmd] = ok
            print(f"  {'ok' if ok else 'no-prompt'}  `{cmd}`")

        driver.send("shutdown\n")
        try:
            proc.wait(timeout=15)
            powered_off = proc.returncode is not None
        except subprocess.TimeoutExpired:
            powered_off = False
    except Exception:
        driver_error = traceback.format_exc()
        print(driver_error, file=sys.stderr)
    finally:
        if proc.poll() is None:
            monitor_info = query_monitor()
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
        err_f.close()

    transcript = driver.text() if driver else ""
    LOG.write_text(transcript)
    print("----- captured serial console -----")
    print(transcript)
    print("-----------------------------------")

    fail = 0

    def check(needle, label):
        nonlocal fail
        if needle in transcript:
            print(f"  PASS  {label}")
        else:
            print(f"  FAIL  {label} (missing: {needle!r})")
            fail = 1

    for needle, label in CHECKS:
        check(needle, label)
    for cmd, needle in COMMANDS:
        check(needle, f"`{cmd}` answered")
    check("Shutting down", "`shutdown` reached power-off port")
    if not powered_off:
        print("  FAIL  QEMU powered off on shutdown (had to be killed)")
        fail = 1
    else:
        print("  PASS  QEMU powered off on shutdown")

    if fail:
        print("QEMU BOOT TEST: FAIL — see log above.", file=sys.stderr)
        raw = transcript.encode()
        annotate("QemuSerialSize", str(len(raw)).encode())
        annotate("QemuDriverErrorB64", driver_error.encode())
        annotate("QemuSerialLogHeadB64", raw[:2000])
        annotate("QemuSerialLogTailB64", raw[-3000:])
        err_f.close()
        annotate("QemuStderrTailB64", ERR_LOG.read_bytes()[-2000:] if ERR_LOG.exists() else b"")
        annotate("QemuDebugSize", str(DEBUG_LOG.stat().st_size if DEBUG_LOG.exists() else -1).encode())
        annotate("QemuDebugTailB64", DEBUG_LOG.read_bytes()[-3000:] if DEBUG_LOG.exists() else b"")
        annotate("QemuMonitorB64", monitor_info[-3000:])
    else:
        print("QEMU BOOT TEST: PASS — Sky OS boots and the Sky Shell works over serial.")
    return fail


if __name__ == "__main__":
    sys.exit(main())
