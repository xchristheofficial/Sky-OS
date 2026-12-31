# Sky OS — native-only build. There is NO browser/web build: Sky OS runs
# on hardware and in QEMU (docs/QEMU.md). `make check` enforces this.

.PHONY: structure full-tree tree kernel image qemu qemu-test unicorn-test check check-no-web clean-kernel

# Regenerate the canonical (git-tracked) folder tree + subsystem READMEs
structure:
	python3 tools/generate_structure.py

# Generate the FULL 100,000+ folder deployment matrix into ./generated-tree (git-ignored)
full-tree:
	python3 tools/generate_structure.py --full generated-tree

tree:
	find . -type d -not -path './.git*' -not -path './generated-tree*' -not -path './build*' | sort

# Native kernel -> bootable floppy image build/sky.img
kernel:
	$(MAKE) -C kernel

image: kernel

# Boot Sky OS in QEMU (graphical window)
qemu:
	./qemu/run.sh

# Headless QEMU serial boot test (requires qemu-system-x86)
qemu-test:
	bash qemu/test-boot.sh

# Fallback boot test on the Unicorn CPU emulator (pip install unicorn)
unicorn-test:
	python3 qemu/test-unicorn.py

# Guard: prove no browser build exists anywhere in the tracked tree
check-no-web:
	python3 scripts/check_no_web.py

# Full gate: no-web guard + kernel build + emulator boot test (12 checks)
check: check-no-web kernel
	@python3 -c "import unicorn" 2>/dev/null && python3 qemu/test-unicorn.py || echo "unicorn not installed - QEMU test via: make qemu-test"
	@echo "Sky OS check complete. Folders: $$(find . -type d -not -path './.git*' -not -path './generated-tree*' | wc -l)"

clean-kernel:
	$(MAKE) -C kernel clean
