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
import re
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


def xp_bytes(mon, addr, count):
    dump = _monitor_cmd(mon, f"xp /{count}bx 0x{addr:x}".encode())
    out = bytearray()
    for ln in dump.decode("utf-8", "replace").splitlines():
        if ": 0x" in ln:
            out += bytes(int(h, 16) for h in re.findall(r"0x([0-9a-fA-F]{2})\b", ln))
    return bytes(out)


def probe_term_input():
    """Compact hex snapshot of the guest: nm symbol values plus RAM at
    the entry (0x10000 — is _start really there, and what are its BSS
    zeroing immediates?), at __bss_start (did zeroing run?) and at
    term_input_len. Parsed hex only, so monitor echo cannot pollute it."""
    try:
        elf = ROOT / "build" / "kernel" / "sky-kernel.elf"
        nm = subprocess.run(["nm", str(elf)], capture_output=True, text=True, timeout=10).stdout
        syms = {}
        for ln in nm.splitlines():
            parts = ln.split()
            if len(parts) == 3:
                try:
                    syms[parts[2]] = int(parts[0], 16)
                except ValueError:
                    pass
        mon = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        mon.settimeout(2)
        mon.connect(str(MON_SOCK))
        _drain_prompt(mon)

        def dump(addr, n):
            return xp_bytes(mon, addr, n).hex()

        def fmt(name):
            return f"{name}=0x{syms.get(name, 0):x}"

        report = (
            "symbols " + " ".join(fmt(s) for s in (
                "_start", "__bss_start", "__bss_end", "stack_top",
                "term_input_len", "term_input", "term_lines", "term_count",
                "g_need_render", "win_anim_mode", "kernel_main")) + "\n"
            f"@0x10000={dump(0x10000, 64)}\n"
            f"@bss_start={dump(syms.get('__bss_start', 0), 32)}\n"
            f"@term_input_len={dump(syms.get('term_input_len', 0), 96)}\n"
            f"@term_count={dump(syms.get('term_count', 0), 4)}\n"
        )
        mon.close()
        return report.encode()
    except Exception as exc:
        return f"term probe failed: {exc}".encode()


def annotate(title, payload_bytes):
    if not payload_bytes:
        return
    enc = base64.b64encode(payload_bytes).decode()
    print(f"::error title={title}::{enc}")


def _drain_prompt(mon):
    """Consume the monitor banner + first prompt so the next command's
    output cannot be mistaken for the greeting."""
    out = bytearray()
    end = time.time() + 3
    while time.time() < end:
        try:
            chunk = mon.recv(65536)
        except (socket.timeout, OSError):
            break
        if not chunk:
            break
        out += chunk
        if out.rstrip().endswith(b"(qemu)"):
            break
    return bytes(out)


def _monitor_cmd(mon, cmd):
    mon.sendall(cmd + b"\n")
    out = bytearray()
    end = time.time() + 3
    while time.time() < end:
        try:
            chunk = mon.recv(65536)
        except socket.timeout:
            break
        except OSError:
            break
        if not chunk:
            break
        out += chunk
        if out.rstrip().endswith(b"(qemu)"):
            break
    return bytes(out)


def probe_guest():
    """Ask the still-running guest where it is stuck, and what it loaded.
    Returns (monitor_text, vga_text, load_report): registers/status,
    the VGA text buffer decoded as ASCII, and a comparison of guest
    RAM at 0x10000 against the built kernel binary — which between
    them localise a silent boot to SeaBIOS, stage-1, the load, or
    the kernel entry path."""
    mon_out = bytearray()
    vga_text = ""
    load_report = "not probed"
    try:
        mon = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        mon.settimeout(2)
        mon.connect(str(MON_SOCK))
        _drain_prompt(mon)
        mon_out += _monitor_cmd(mon, b"info status")
        mon_out += _monitor_cmd(mon, b"info registers")
        vga_file = ROOT / "build" / "qemu-vga.bin"
        mon_out += _monitor_cmd(mon, f'pmemsave 0xb8000 4000 "{vga_file}"'.encode())
        mon.close()
        if vga_file.exists():
            raw = vga_file.read_bytes()
            chars = raw[0::2]
            vga_text = "".join(chr(c) if 32 <= c < 127 else " " for c in chars)
        # Compare guest RAM against the built kernel binary at the load
        # base and around stage-1's 64 KiB segment-wrap boundary, via
        # monitor xp dumps (no host files involved).
        kern_bin = ROOT / "build" / "kernel" / "sky-kernel.bin"
        if kern_bin.exists():
            expect = kern_bin.read_bytes()
            regions = [(0x10000, 0), (0x1FE00, 0xFE00), (0x20000, 0x10000)]
            parts = []
            mon2 = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            mon2.settimeout(2)
            mon2.connect(str(MON_SOCK))
            _drain_prompt(mon2)
            for addr, off in regions:
                dump = _monitor_cmd(mon2, f"xp /48bx 0x{addr:x}".encode())
                mon_out += dump
                got = bytes(int(h, 16) for ln in dump.decode("utf-8", "replace").splitlines()
                            if ": 0x" in ln
                            for h in re.findall(r"0x([0-9a-fA-F]{2})\b", ln))
                parts.append(f"@{off:#x}:{'OK' if got == expect[off:off+48] else 'DIFF guest=' + got[:8].hex() + ' build=' + expect[off:off+8].hex()}")
            mon2.close()
            load_report = " ".join(parts)
    except OSError as exc:
        mon_out += f"\nmonitor probe failed: {exc}".encode()
    return bytes(mon_out), vga_text, load_report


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
            "-d", "guest_errors,cpu_reset,int",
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
    vga_text = ""
    load_report = ""
    term_probe = b""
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

        t0 = time.time()
        prompted = driver.wait_for_prompt(timeout=150, nudge=True)
        print(f"shell prompt reached: {prompted} after {time.time() - t0:.1f}s")

        # Diagnostic: type a partial command (no newline), then dump
        # the terminal input buffer from guest RAM. Shows whether
        # printable RX bytes reach term_input at all.
        term_probe = b""
        if prompted:
            base_probe = probe_term_input()
            print(f"term probe baseline: {base_probe!r}")
            driver.send("help")
            time.sleep(2)
            driver._pump(0.5)
            term_probe = probe_term_input()
            print(f"term probe after help: {term_probe!r}")
            term_probe = b"BASELINE:\n" + base_probe + b"\nAFTER-HELP:\n" + term_probe
            driver.send("\n")
            time.sleep(1)
            driver._pump(0.5)

        answered = {}
        for cmd, needle in COMMANDS:
            ok = driver.run_command(cmd)
            answered[cmd] = ok
            print(f"  {'ok' if ok else 'no-prompt'}  `{cmd}`")

        driver.send("shutdown\n")
        # Keep draining the serial socket while QEMU powers off, so
        # the echo + "Shutting down" lines land in the transcript
        # (a bare proc.wait would leave the socket unread and blind).
        powered_off = False
        _dl = time.time() + 15
        while time.time() < _dl:
            if proc.poll() is not None:
                powered_off = True
                break
            driver._pump(0.5)
    except Exception:
        driver_error = traceback.format_exc()
        print(driver_error, file=sys.stderr)
    finally:
        if proc.poll() is None:
            monitor_info, vga_text, load_report = probe_guest()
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
        # NOTE: GitHub keeps only the first ~10 titled annotations per
        # check run — emit the most valuable diagnostics first.
        annotate("QemuTermProbeB64", term_probe[-2500:])
        annotate("QemuMonitorB64", monitor_info[-3000:])
        annotate("QemuVgaTextB64", vga_text.encode()[:3000])
        if DEBUG_LOG.exists():
            dbg = DEBUG_LOG.read_bytes().decode("utf-8", "replace").splitlines()
            exc = [ln for ln in dbg if "check_exception" in ln or "Triple fault" in ln
                   or "v=0d" in ln][:24]
            annotate("QemuExceptionsB64", "\n".join(exc).encode())
        annotate("QemuDriverErrorB64", driver_error.encode())
        annotate("QemuSerialLogTailB64", raw[-3000:])
        annotate("QemuSerialLogHeadB64", raw[:2000])
        annotate("QemuDebugTailB64", DEBUG_LOG.read_bytes()[-3000:] if DEBUG_LOG.exists() else b"")
        annotate("QemuDebugSize", str(DEBUG_LOG.stat().st_size if DEBUG_LOG.exists() else -1).encode())
        err_f.close()
        annotate("QemuStderrTailB64", ERR_LOG.read_bytes()[-2000:] if ERR_LOG.exists() else b"")
        annotate("QemuLoadReportB64", load_report.encode())
        annotate("QemuDebugHeadB64", DEBUG_LOG.read_bytes()[:3000] if DEBUG_LOG.exists() else b"")
    else:
        print("QEMU BOOT TEST: PASS — Sky OS boots and the Sky Shell works over serial.")
    return fail


if __name__ == "__main__":
    sys.exit(main())
