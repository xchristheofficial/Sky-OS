# Sky Kernel — build rules (host gcc + GNU as, no cross toolchain needed)
#
#   make -C kernel            build build/sky.img (bootable floppy image)
#   make -C kernel kernel.bin build only the flat kernel binary
#   make -C kernel clean
#
# The image is tested in QEMU:  make qemu  /  make qemu-test   (repo root)

CC      ?= gcc
OBJCOPY ?= objcopy

# The bootloader loads this many 512-byte sectors after the boot sector.
# 160 sectors = 80 KiB. The build FAILS loudly if the kernel outgrows it.
LOAD_SECTORS := 200

BUILD   := ../build
KDIR    := $(BUILD)/kernel
BOOTBIN := $(BUILD)/bootloader/boot.bin
KERNEL_BIN := $(KDIR)/sky-kernel.bin
IMAGE   := $(BUILD)/sky.img

CFLAGS := -m32 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic \
          -fno-pie -nostdlib -nostartfiles -std=gnu11 -O2 -Wall -Wextra \
          -mfpmath=387 -mno-sse -mno-sse2 \
          -Iinclude -Ikernel/include -I../kernel/include
ASFLAGS := -m32

SRCS := $(wildcard ../kernel/core/*.c) \
        $(wildcard ../kernel/drivers/*.c) \
        $(wildcard ../kernel/lib/*.c) \
        $(wildcard ../kernel/subsystems/*/*.c)
OBJS := $(patsubst ../kernel/%.c,$(KDIR)/%.o,$(SRCS))

all: $(IMAGE)

$(KDIR)/%.o: ../kernel/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(KDIR)/boot.o: ../kernel/arch/x86_32/boot.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(KDIR)/sky-kernel.elf: $(OBJS) $(KDIR)/boot.o ../kernel/linker.ld
	$(CC) -m32 -nostdlib -nostartfiles -fno-pic -fno-pie -no-pie -Wl,-T,../kernel/linker.ld -o $@ $(KDIR)/boot.o $(OBJS)

$(KERNEL_BIN): $(KDIR)/sky-kernel.elf
	$(OBJCOPY) -O binary $< $@
	@size=$$(stat -c%s $@); limit=$$(( $(LOAD_SECTORS) * 512 )); \
	if [ $$size -gt $$limit ]; then \
	  echo "ERROR: sky-kernel.bin is $$size bytes, bootloader loads only $$limit."; \
	  echo "Raise LOAD_SECTORS in kernel/Makefile AND bootloader load loop."; exit 1; \
	fi; \
	echo "sky-kernel.bin: $$size bytes (limit $$limit)"

# Stage-1 bootloader: exactly 512 bytes, 0xAA55 signature (asserted).
$(BOOTBIN): ../bootloader/sky-boot/loader/boot.S
	@mkdir -p $(dir $@) $(KDIR)
	$(CC) -m32 -c -DLOAD_SECTORS=$(LOAD_SECTORS) $< -o $(KDIR)/boot-stage1.o
	$(CC) -m32 -nostdlib -Wl,-Ttext=0x7c00 -Wl,--oformat=binary -o $@ $(KDIR)/boot-stage1.o
	@python3 -c "d=open('$@','rb').read(); assert len(d)==512, f'boot sector is {len(d)} bytes, expected 512'; assert d[510:]==b'\x55\xaa', 'missing 0xAA55 boot signature'; print('boot.bin: 512 bytes, signature 0xAA55 OK')"

# Raw floppy image: [boot sector][kernel padded to LOAD_SECTORS][pad to 1.44M]
$(IMAGE): $(BOOTBIN) $(KERNEL_BIN)
	@mkdir -p $(BUILD)
	dd if=$(BOOTBIN) of=$@ bs=512 count=1 conv=fsync 2>/dev/null
	dd if=$(KERNEL_BIN) of=$@ bs=512 seek=1 conv=notrunc,fsync 2>/dev/null
	python3 -c "import os; p='$@'; s=os.path.getsize(p); f=open(p,'ab'); f.truncate(max(s, 1474560)); f.close()"
	@echo "sky.img ready: $$(stat -c%s $@) bytes -> boot with: make qemu"

clean:
	rm -rf $(BUILD)
	@echo "cleaned build/"

.PHONY: all clean
