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

/* BSS must live entirely in plain RAM below 0x9FC00. Above it lie the
 * EBDA (~0x9FC00), the VGA aperture (0xA0000-0xBFFFF) and the BIOS ROM
 * alias (0xF0000-0xFFFFF) -- read-only or device memory where BSS
 * writes silently vanish on real hardware (this was the "terminal
 * input garbled under QEMU but fine under Unicorn" bug: term_input_len
 * sat at 0xF2520 inside SeaBIOS's ROM strings). Fail the build loudly
 * rather than boot a kernel whose top-of-BSS variables are frozen. */
ASSERT(__bss_end <= 0x9FC00, "SkyKernel BSS must end at or below 0x9FC00 (plain RAM ends there; above is EBDA/VGA/BIOS-ROM)")
ASSERT(_start == 0x10000, "kernel entry _start must be the first bytes of the image (the bootloader jumps to 0x10000)")
