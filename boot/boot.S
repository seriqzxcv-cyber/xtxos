/* ============================================================
 * XTXOS — stage 1 boot sector (512 bytes, real mode)
 * Loads stage 2 from LBA 1 to 0x0000:8000 and jumps to it.
 * ============================================================ */

.code16
.section .text
.globl _start

_start:
    cli
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    movw    $0x7C00, %sp
    sti
    movb    %dl, boot_drive

    movw    $msg_boot, %si
    call    puts16

    /* read 16 sectors (stage2) from LBA 1 to 0x8000 */
    movw    $4, %bp                 /* retry counter */
read_retry:
    movb    $0x42, %ah
    movb    boot_drive, %dl
    movw    $dap, %si
    int     $0x13
    jnc     read_ok
    xorw    %ax, %ax
    movb    boot_drive, %dl
    int     $0x13                   /* reset disk */
    decw    %bp
    jnz     read_retry
    movw    $msg_err, %si
    call    puts16
    jmp     halt

read_ok:
    movw    $msg_ok, %si
    call    puts16
    ljmp    $0x0000, $0x8000

/* print zero-terminated string at %si via BIOS teletype */
puts16:
    lodsb
    testb   %al, %al
    jz      1f
    movb    $0x0E, %ah
    movw    $0x0007, %bx
    int     $0x10
    jmp     puts16
1:  ret

halt:
    cli
    hlt
    jmp     halt

msg_boot:   .asciz "XTXOS: stage1\r\n"
msg_ok:     .asciz "XTXOS: loading stage2\r\n"
msg_err:    .asciz "XTXOS: disk read error\r\n"

.section .data
boot_drive: .byte 0

.align 4
dap:
    .byte   0x10, 0x00
    .word   16                      /* sector count */
    .word   0x8000                  /* offset */
    .word   0x0000                  /* segment */
    .quad   1                       /* LBA */
