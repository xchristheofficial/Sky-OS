.PHONY: serve tree check structure

# Run the Sky OS web build (the runnable reference implementation)
serve:
	python3 -m http.server 5173 --bind 0.0.0.0 --directory web

# Print the full folder tree
tree:
	find . -type d -not -path './.git*' -not -path './node_modules*' | sort

# Syntax-check every JS module in the web build
check:
	@for f in $$(find web/js -name '*.js'); do echo "node --check $$f"; node --input-type=module --check < "$$f" || exit 1; done
	@echo "All Sky OS JS modules OK ✦"

# Regenerate the complete OS folder structure (517 dirs)
structure:
	python3 tools/generate_structure.py

# ── Native kernel + QEMU ──────────────────────────────────────
.PHONY: kernel image qemu qemu-test unicorn-test clean-kernel

kernel:
	$(MAKE) -C kernel

image: kernel

qemu:
	./qemu/run.sh

qemu-test:
	bash qemu/test-boot.sh

unicorn-test:
	python3 qemu/test-unicorn.py

clean-kernel:
	$(MAKE) -C kernel clean
