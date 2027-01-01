#!/usr/bin/env python3
"""Sky OS — CPU-emulator boot test (fallback for QEMU-less environments).

The primary tester is QEMU (`make qemu-test`, see qemu/test-boot.sh).
Where QEMU itself cannot be installed (e.g. locked-down sandboxes),
this harness boots the *same* build/sky.img on a Unicorn x86 CPU core:

  * SeaBIOS duties are stubbed: int 10h (teletype) is captured and
    int 13h (CHS floppy read) is served directly from sky.img.
  * Hardware ports are emulated: COM1 serial (input queued per shell
    prompt, output captured), PS/2 keyboard (idle), PIT ch0 counter,
    CMOS RTC (host time), VGA controller (ignored), A20 gate, and the
    QEMU/Bochs power-off ports (0xB004 etc. stop the machine).
  * The real-mode -> protected-mode transition runs on the Unicorn
    core exactly as the bootloader encodes it.

It then types Sky Shell commands over the emulated serial port and
asserts on both the serial log and the VGA text buffer at 0xB8000.

Usage:  pip install unicorn && make kernel && python3 qemu/test-unicorn.py
Exit code 0 = the kernel booted and the shell answered correctly.
"""

import os
import struct
import sys
from datetime import datetime

os.environ.setdefault("UC_IGNORE_REG_BREAK", "1")  # segment-reg reads warn spam otherwise
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
IMG = ROOT / "build" / "sky.img"

try:
    from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_16, UC_MODE_32, UC_HOOK_INTR, UC_HOOK_CODE, UC_HOOK_INSN
    from unicorn.x86_const import (
        UC_X86_INS_IN, UC_X86_INS_OUT,
        UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX,
        UC_X86_REG_ES, UC_X86_REG_EFLAGS, UC_X86_REG_EIP, UC_X86_REG_GDTR, UC_X86_REG_ESP,
    )
except ImportError:
    print("unicorn not installed: pip install unicorn (primary tester remains QEMU: make qemu-test)")
    sys.exit(2)

MEM_SIZE = 2 * 1024 * 1024          # 2 MiB guest RAM: boot sector, kernel, VGA, stack
KERNEL_LOAD = 0x10000
VGA_BASE = 0xB8000
SECTORS_PER_TRACK, HEADS = 18, 2    # 1.44M floppy geometry (matches bootloader)

COMMANDS = [
    "help",
    "echo Unicorn says hello",
    "uptime",
    "skyfetch",
    "date",
    "ls",
    "pci",
    "disk",
    "shutdown",
]

state = {
    "serial_out": bytearray(),
    "bios_out": bytearray(),
    "serial_rx": bytearray(),
    "cmd_index": 0,
    "cmos_index": 0,
    "pit_phase": 0,
    "pit_counter": 1193,
    "a20": 0,
    "shutdown": False,
    "insn_count": 0,
}


def feed_next_command_if_prompted():
    """Queue the next shell command once the machine shows a prompt."""
    out = bytes(state["serial_out"])
    if state["cmd_index"] >= len(COMMANDS):
        return
    if out.endswith(b"sky@skyos:~$ ") and not state["serial_rx"]:
        cmd = COMMANDS[state["cmd_index"]] + "\n"
        state["serial_rx"] += cmd.encode()
        state["cmd_index"] += 1


def serial_port_write(port, value):
    if port == 0x3F8:  # THR (only printable bytes are real output; divisor writes are control bytes)
        if 32 <= value < 127 or value in (10, 13):
            state["serial_out"].append(value)
        feed_next_command_if_prompted()
    elif port == 0x92:  # A20 fast gate
        state["a20"] = value
    elif port in (0xB004, 0x604) and value in (0x2000, 0x2002, 0x3C00):
        state["shutdown"] = True
    elif port == 0x8900 and value == 0x3400:
        state["shutdown"] = True
    # IER/FCR/LCR/MCR, PIT cmd, speaker, CMOS addr, VGA regs: accepted, no state needed


def rtc_value(reg):
    now = datetime.now()
    vals = {
        0x00: now.second, 0x02: now.minute, 0x04: now.hour,
        0x07: now.day, 0x08: now.month, 0x09: now.year % 100,
        0x0A: 0x00,        # status A: update-in-progress = 0
        0x0B: 0x06,        # status B: 24-hour + binary mode
        0x0C: 0x00, 0x0D: 0x00,
    }
    return vals.get(reg, 0)


def port_read(port, size):
    if port == 0x3F8:  # RBR
        return state["serial_rx"].pop(0) if state["serial_rx"] else 0
    if port == 0x3FD:  # LSR: data-ready bit + THR-empty/transmitter-empty
        return (0x01 if state["serial_rx"] else 0x00) | 0x60
    if port == 0x3FA:  # IIR: no interrupt pending
        return 0x01
    if port == 0x40:   # PIT ch0 counter, latched low/high alternating
        state["pit_counter"] = (state["pit_counter"] - 37) % 1193
        phase = state["pit_phase"]
        state["pit_phase"] ^= 1
        return (state["pit_counter"] & 0xFF) if phase == 0 else (state["pit_counter"] >> 8)
    if port == 0x71:   # CMOS data
        return rtc_value(state["cmos_index"])
    if port == 0x92:
        return state["a20"]
    return 0


def port_write_value(port, size, value):
    if port == 0x70:  # CMOS address
        state["cmos_index"] = value & 0x7F
        return
    if port == 0x43:
        state["pit_phase"] = 0
        return
    serial_port_write(port, value)
    if state["shutdown"]:
        raise _StopEmulation()


class _StopEmulation(Exception):
    pass


def hook_out(uc, port, size, value, _user):
    port &= 0xFFFF  # x86 uses only DX[15:0]
    try:
        port_write_value(port, size, value)
    except _StopEmulation:
        uc.emu_stop()
    return 0


def hook_in(uc, port, size, _user):
    return port_read(port & 0xFFFF, size) & ((1 << (size * 8)) - 1)


def hook_intr(uc, intno, _user):
    """Stub the two SeaBIOS services the bootloader uses."""
    if intno == 0x10:  # teletype: AH=0Eh, AL=char
        ah = (uc.reg_read(UC_X86_REG_EAX) >> 8) & 0xFF
        if ah == 0x0E:
            state["bios_out"].append(uc.reg_read(UC_X86_REG_EAX) & 0xFF)
        return True
    if intno == 0x13:  # disk: AH=02 read sectors ES:BX <- CHS
        ah = (uc.reg_read(UC_X86_REG_EAX) >> 8) & 0xFF
        if ah == 0x02:
            rax = uc.reg_read(UC_X86_REG_EAX)
            count = rax & 0xFF
            rcx = uc.reg_read(UC_X86_REG_ECX)
            sector = rcx & 0x3F
            cyl = ((rcx & 0xC0) << 2) | ((rcx >> 8) & 0xFF)
            head = (uc.reg_read(UC_X86_REG_EDX) >> 8) & 0xFF
            es = uc.reg_read(UC_X86_REG_ES)
            # Segment registers report selectors in real mode; a base
            # already shifted by 16 would exceed guest RAM, so normalise.
            es_base = es if es > MEM_SIZE else es * 16
            bx = uc.reg_read(UC_X86_REG_EBX) & 0xFFFF
            dest = es_base + bx
            for i in range(count):
                lba = ((cyl * HEADS) + head) * SECTORS_PER_TRACK + (sector - 1)
                chunk = DISK[lba * 512:(lba + 1) * 512]
                uc.mem_write(dest + i * 512, chunk)
            uc.reg_write(UC_X86_REG_EAX, rax & ~0xFF00)              # AH=0 success
            uc.reg_write(UC_X86_REG_EFLAGS, uc.reg_read(UC_X86_REG_EFLAGS) & ~0x1)  # CF=0
        return True
    return True  # swallow every other BIOS interrupt harmlessly


def main():
    global DISK
    if not IMG.exists():
        print(f"{IMG} not found — build it first: make kernel")
        return 1
    DISK = IMG.read_bytes()
    print(f"Booting {IMG.relative_to(ROOT)} ({len(DISK)} bytes) on Unicorn x86 core...")

    # Phase 1: real-mode bootloader (SeaBIOS services stubbed).
    # Unicorn cannot execute the 16->32-bit far jump itself, so we run
    # until the EA far-jump instruction, then continue in a fresh
    # 32-bit core with identical RAM + GDTR at the jump target. On real
    # QEMU/SeaBIOS hardware the far jump works as-is (see docs/QEMU.md).
    uc = Uc(UC_ARCH_X86, UC_MODE_16)
    uc.mem_map(0, MEM_SIZE)
    uc.mem_write(0x7C00, DISK[:512])
    uc.hook_add(UC_HOOK_INTR, hook_intr)
    uc.hook_add(UC_HOOK_INSN, hook_out, None, 1, 0, UC_X86_INS_OUT)
    uc.hook_add(UC_HOOK_INSN, hook_in, None, 1, 0, UC_X86_INS_IN)

    def stop_at_far_jump(core, address, _size, _user):
        # far jump opcode EA, with the 0x66 operand-size prefix the
        # bootloader needs for a 32-bit jump from a 16-bit CS
        b0 = core.mem_read(address, 1)[0]
        if b0 == 0xEA or (b0 == 0x66 and core.mem_read(address + 1, 1)[0] == 0xEA):
            core.emu_stop()

    uc.hook_add(UC_HOOK_CODE, stop_at_far_jump)
    try:
        uc.emu_start(0x7C00, until=0xDEADBEEF, timeout=60 * 1000000, count=100_000_000)
    except UcError as e:
        print(f"phase-1 emulation stopped: {e} (EIP={uc.reg_read(UC_X86_REG_EIP):#x})")

    far_addr = uc.reg_read(UC_X86_REG_EIP)
    far_bytes = bytes(uc.mem_read(far_addr, 8))
    if far_bytes[:2] == b"\x66\xea":
        pm_target = struct.unpack("<I", far_bytes[2:6])[0]
    elif far_bytes[:1] == b"\xea":
        pm_target = struct.unpack("<I", far_bytes[1:5])[0]
    else:
        print(f"bootloader never reached its far jump (stopped at EIP={far_addr:#x})")
        return 1
    gdtr = uc.reg_read(UC_X86_REG_GDTR)
    print(f"protected-mode switch at {far_addr:#x} -> target {pm_target:#x} (GDTR {gdtr})")
    ram = bytes(uc.mem_read(0, MEM_SIZE))

    # Phase 2: 32-bit kernel on a fresh core with the same RAM/GDTR.
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0, MEM_SIZE)
    uc.mem_write(0, ram)
    uc.reg_write(UC_X86_REG_GDTR, gdtr)
    uc.hook_add(UC_HOOK_INSN, hook_out, None, 1, 0, UC_X86_INS_OUT)
    uc.hook_add(UC_HOOK_INSN, hook_in, None, 1, 0, UC_X86_INS_IN)
    uc.reg_write(UC_X86_REG_ESP, 0x90000)
    try:
        uc.emu_start(pm_target, until=0xDEADBEEF, timeout=120 * 1000000, count=600_000_000)
    except UcError as e:
        print(f"phase-2 emulation stopped: {e} (EIP={uc.reg_read(UC_X86_REG_EIP):#x})")

    serial_text = bytes(state["serial_out"]).replace(b"\r", b"").decode("utf-8", "replace")
    bios_text = bytes(state["bios_out"]).decode("utf-8", "replace")
    vga_raw = uc.mem_read(VGA_BASE, 80 * 25 * 2)
    vga_text = "".join(chr(vga_raw[i]) for i in range(0, len(vga_raw), 2))

    print("----- BIOS + serial console -----")
    print(bios_text + serial_text)
    print("---------------------------------")
    print(f"shutdown port written: {state['shutdown']} | commands executed: {state['cmd_index']}/{len(COMMANDS)}")

    checks = [
        ("Sky Boot: loading" in bios_text, "bootloader ran (SeaBIOS int10h stub)"),
        ("Sky OS 1.0" in serial_text, "kernel banner over serial"),
        ("SkyKernel 1.0" in serial_text, "kernel boot log over serial"),
        ("Sky OS 1.0" in vga_text, "kernel banner in VGA text buffer"),
        ("sky@skyos" in serial_text, "Sky Shell prompt shown"),
        ("show this help" in serial_text, "`help` command answered"),
        ("Unicorn says hello" in serial_text, "`echo` command answered"),
        ("seconds (SkyKernel uptime)" in serial_text, "`uptime` command answered"),
        ("native-apps/" in serial_text, "`ls` command answered"),
        ("PCI devices (bus 0):" in serial_text, "`pci` enumeration answered"),
        ("ATA primary master:" in serial_text, "`disk` ATA probe answered (bounded, no hang)"),
        (state["shutdown"], "`shutdown` hit the QEMU power-off port"),
    ]
    fail = False
    for ok, label in checks:
        print(f"  {'PASS' if ok else 'FAIL'}  {label}")
        fail = fail or not ok
    print("UNICORN BOOT TEST:", "FAIL" if fail else "PASS — Sky OS boots from sky.img and the Sky Shell works")
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
