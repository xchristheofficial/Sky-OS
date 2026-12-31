/* Sky Kernel — linker script (x86_32).
 * The kernel is linked at VMA 0x10000 (64 KiB) — the address the
 * Sky Boot bootloader loads it to — so `objcopy -O binary` yields a
 * flat image that matches memory exactly. Keep the kernel under
 * LOAD_SECTORS*512 bytes (see bootloader) or the build fails loudly
 * in kernel/Makefile instead of truncating silently at boot. */

OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)

SECTIONS
{
    . = 0x10000;

    .text : {
        __text_start = .;
        *(.text.unlikely .text.*_exit .text.*)
        *(.text .text.*)
        __text_end = .;
    }

    .rodata : {
        __rodata_start = .;
        *(.rodata .rodata.*)
        __rodata_end = .;
    }

    .data : {
        __data_start = .;
        *(.data .data.*)
        *(.got .got.*)
        __data_end = .;
    }

    .bss : {
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end = .;
    }

    /DISCARD/ : {
        *(.eh_frame .eh_frame_hdr .comment .note*)
    }
}

ASSERT(__bss_end < 0x1F0000, "SkyKernel BSS exceeds the 2 MiB low-RAM budget (stack lives at its base)")
