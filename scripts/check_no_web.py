#!/usr/bin/env python3
"""Sky OS native-only guard.

Sky OS is a real operating system: it boots on hardware/QEMU from
build/sky.img. There is deliberately NO browser build — this script
fails CI if anyone reintroduces one (a web/ tree, a dev-server
command, a JS package manifest, or an HTML entry point).

Run:  python3 scripts/check_no_web.py     (also: make check-no-web)
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SELF = Path(__file__).resolve()

FORBIDDEN_DIRS = ("web/", "generated-tree/")
FORBIDDEN_FILES = {"package.json", "vite.config.js", "vite.config.ts", "webpack.config.js"}
# Assembled from fragments so this file does not trip its own scan.
FORBIDDEN_STRINGS = [
    "make " + "serve",
    "http" + ".server",
    "local" + "host:5173",
    "vite" + " dev",
]


def tracked_files():
    out = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True, text=True)
    if out.returncode == 0 and out.stdout.strip():
        return [ROOT / line for line in out.stdout.splitlines()]
    return [p for p in ROOT.rglob("*") if p.is_file() and ".git" not in p.parts]


def main() -> int:
    problems = []

    if (ROOT / "web").is_dir():
        problems.append("web/ directory exists — Sky OS is native-only (boot it with QEMU: make qemu)")

    files = tracked_files()
    for path in files:
        rel = path.relative_to(ROOT).as_posix()
        if any(rel.startswith(d) for d in FORBIDDEN_DIRS):
            problems.append(f"forbidden path tracked: {rel}")
            continue
        if path.name in FORBIDDEN_FILES:
            problems.append(f"browser toolchain file tracked: {rel}")
            continue
        if path.name == "index.html" and "docs" not in rel.split("/"):
            problems.append(f"browser entry point tracked: {rel}")
            continue
        if path.resolve() == SELF or path.suffix not in {".md", ".yml", ".yaml", ".toml", ".sh", ".py", ".txt"}:
            continue
        try:
            text = path.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        for needle in FORBIDDEN_STRINGS:
            if needle in text:
                problems.append(f"{rel}: contains forbidden browser-build reference {needle!r}")

    if problems:
        print("SKY OS NATIVE-ONLY CHECK: FAIL")
        for problem in problems:
            print(f"  ✗ {problem}")
        return 1
    print(f"SKY OS NATIVE-ONLY CHECK: PASS — {len(files)} tracked files scanned, no browser build exists "
          "(run it with: make qemu)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
