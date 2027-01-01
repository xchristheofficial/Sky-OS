/* Sky Kernel — x86_32 entry stub.
 *
 * The Sky Boot bootloader (bootloader/sky-boot/loader/boot.S) has
 * already: loaded this kernel at linear 0x10000, installed a flat
 * 32-bit GDT, set up data segments and jumped here in protected
 * mode. Our job is minimal and contractual:
 *   1. give ourselves a private stack (128 KiB BSS reservation),
 *   2. zero the BSS segment the linker marked,
 *   3. call kernel_main() — which never returns.
 *
 * Assembled by the host gcc (`-m32`); linked by kernel/linker.ld at
 * VMA 0x10000 so the raw binary produced by objcopy is byte-identical
 * to its load address — the bootloader can simply memcpy-by-sector. */

    .text
    .globl _start
    .type _start, @function
_start:
    /* Segment registers were set by the bootloader (flat data 0x10);
     * reload defensively in case of an alternative loader (GRUB). */
    movw    $0x10, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %fs
    movw    %ax, %gs
    movw    %ax, %ss

    /* Our own stack, top of the 128 KiB BSS reservation. */
    movl    $stack_top, %esp
    xorl    %ebp, %ebp
    andl    $-16, %esp              /* ABI requires 16-byte alignment */

    /* Zero .bss (linker symbols bracketing the segment). cld first:
     * DF state is the caller's business and a foreign loader might
     * leave it set, which would store backwards and zero nothing. */
    movl    $__bss_start, %edi
    movl    $__bss_end, %ecx
    subl    %edi, %ecx
    xorl    %eax, %eax
    cld
    rep stosb

    /* Hand over to C. kernel_main() runs the Sky Shell forever. */
    call    kernel_main

    /* kernel_main returned (should not happen): park safely. */
.hang:
    cli
    hlt
    jmp     .hang

    .section .bss
    .align 16
    .space 131072                   /* 128 KiB stack + scratch */
stack_top:

    .section .note.GNU-stack,"",%progbits
