/* Sky Boot — stage-1 bootloader (GNU assembler, .code16).
 *
 * Contract with SeaBIOS/QEMU: BIOS loads this 512-byte sector at
 * 0x7C00 and jumps to it with DL = boot drive. We then:
 *   1. print a boot message (BIOS int 10h teletype),
 *   2. load LOAD_SECTORS (160) kernel sectors from the floppy
 *      (CHS int 13h AH=02, walking 80/2/18 geometry) to 0x1000:0000
 *      — linear 0x10000, exactly the kernel's link address,
 *   3. enable the A20 line (fast gate, port 0x92),
 *   4. install a flat 32-bit GDT, set CR0.PE, far-jump into
 *      protected mode and jump to the kernel entry at 0x10000.
 *
 * The image layout is: [this sector][kernel.bin padded to sectors]
 * assembled by kernel/Makefile with dd. Boot signature 0xAA55 at
 * offset 510 is mandatory — SeaBIOS refuses to boot without it. */

    .code16
    .text
    .globl _start
_start:
    cli
    cld
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    movw    $0x7C00, %sp
    sti

    movb    %dl, boot_drive

    movw    $msg_boot, %si
    call    print_string

    /* ── Load kernel sectors to ES:BX = 0x1000:0000 ── */
    movw    $0x1000, %ax
    movw    %ax, %es
    xorw    %bx, %bx
    movw    $LOAD_SECTORS, remaining
    movb    $0, cur_head
    movb    $2, cur_sector          /* kernel starts at LBA 1 */
    movb    $0, cur_cyl

read_loop:
    movb    boot_drive, %dl
    movb    cur_head, %dh
    movb    cur_sector, %cl
    movb    cur_cyl, %ch
    movw    $0x0201, %ax            /* AH=02 read sectors, AL=1 */
    int     $0x13
    jc      disk_error

    addw    $512, %bx               /* advance destination by one sector */
    jnc     no_wrap
    movw    %es, %ax
    addw    $0x1000, %ax            /* BX wrapped past 64 KiB: bump segment */
    movw    %ax, %es
no_wrap:
    /* advance CHS (floppy geometry: 80 cyl, 2 heads, 18 sectors) */
    incb    cur_sector
    cmpb    $19, cur_sector
    jb      sector_ok
    movb    $1, cur_sector
    incb    cur_head
    cmpb    $2, cur_head
    jb      sector_ok
    movb    $0, cur_head
    incb    cur_cyl
sector_ok:
    decw    remaining
    jnz     read_loop

    movw    $msg_kernel, %si
    call    print_string

    /* ── Enable A20 via the fast gate (port 0x92, bit 1) ── */
    inb     $0x92, %al
    orb     $0x02, %al
    andb    $0xFE, %al              /* keep bit0 (fast reset) clear */
    outb    %al, $0x92

    /* ── Enter protected mode ── */
    cli
    lgdt    gdt_descriptor
    movl    %cr0, %eax
    orl     $0x01, %eax
    movl    %eax, %cr0

    .code32
    /* Far jump to protected_start via code selector 0x08. Encoded
     * as raw bytes (66 EA <offset32> <selector16>) so it assembles
     * identically regardless of GAS .code16/.code32 rendering.
     * The 0x66 operand-size prefix is ESSENTIAL: at this point CS
     * still carries its real-mode descriptor (D=0), so without the
     * prefix the CPU decodes EA as a 16-bit far jump — offset32's
     * high bytes become the selector (0x0000) and the jump #GPs
     * into a triple fault on real hardware/QEMU. */
    .byte 0x66, 0xEA
    .long protected_start
    .word 0x08

protected_start:
    movw    $0x10, %ax              /* data segment */
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %fs
    movw    %ax, %gs
    movw    %ax, %ss
    movl    $0x90000, %esp          /* temporary stack (kernel sets its own) */
    movl    $0x10000, %eax          /* kernel entry (see linker.ld) */
    jmp     *%eax
    .code16

disk_error:
    movw    $msg_error, %si
    call    print_string
halt_loop:
    cli
    hlt
    jmp     halt_loop

/* BIOS teletype print: SI -> NUL-terminated string (DS=0). */
print_string:
    lodsb
    testb   %al, %al
    jz      print_done
    movb    $0x0E, %ah              /* int10h AH=0Eh */
    movw    $0x0007, %bx            /* page 0, light-grey */
    int     $0x10
    jmp     print_string
print_done:
    ret

msg_boot:   .asciz "Sky Boot: loading SkyKernel...\r\n"
msg_kernel: .asciz "Sky Boot: entering protected mode...\r\n"
msg_error:  .asciz "Sky Boot ERROR: disk read failed - halted.\r\n"

    .align 4
gdt:
    .quad 0x0000000000000000        /* null descriptor */
    .word 0xFFFF, 0x0000            /* code: base 0, limit low */
    .byte 0x00, 0x9A, 0xCF, 0x00    /* exec/read, present, 32-bit, 4KiB gran */
    .word 0xFFFF, 0x0000            /* data: base 0, limit low */
    .byte 0x00, 0x92, 0xCF, 0x00    /* read/write, present, 32-bit */
gdt_descriptor:
    .word 23                        /* sizeof(gdt) - 1 */
    .long gdt

boot_drive:  .byte 0
cur_head:    .byte 0
cur_sector:  .byte 2
cur_cyl:     .byte 0
remaining:   .word 0

    /* Pad to the boot signature: total sector MUST be exactly 512. */
    .org 510
    .word 0xAA55
