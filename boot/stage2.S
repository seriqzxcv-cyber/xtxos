/* ============================================================
 * XTXOS — stage 2 bootloader (real mode)
 *  - enables A20
 *  - collects E820 memory map
 *  - selects and sets a VBE linear framebuffer mode
 *  - loads the kernel at 0x10000
 *  - enters 32-bit protected mode and jumps to the kernel
 * ============================================================ */

.ifndef KERNEL_LBA
.set KERNEL_LBA, 32
.endif
.ifndef KERNEL_SECTORS
.set KERNEL_SECTORS, 64
.endif

.code16
.section .text
.globl _start

.equ VBE_INFO,     0x5000
.equ VBE_MODEINFO, 0x5200
.equ MODE_NUM,     0x5400
.equ E820_BUF,     0x3000
.equ BOOTINFO,     0x4000
.equ KERNEL_ADDR,  0x10000

_start:
    cli
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    movw    $0x7C00, %sp
    sti
    movb    %dl, boot_drive

    movw    $msg_stage2, %si
    call    puts16

    /* ---- enable A20 (fast gate, keyboard controller fallback) ---- */
    cli
    inb     $0x92, %al
    orb     $0x02, %al
    andb    $0xFE, %al
    outb    %al, $0x92
    call    a20_test
    je      a20_ok

    call    kbd_wait
    movb    $0xAD, %al
    outb    %al, $0x64
    call    kbd_wait
    movb    $0xD0, %al
    outb    %al, $0x64
    call    kbd_wait
    inb     $0x60, %al
    movb    %al, %bl
    orb     $0x02, %bl
    call    kbd_wait
    movb    $0xD1, %al
    outb    %al, $0x64
    call    kbd_wait
    movb    %bl, %al
    outb    %al, $0x60
    call    kbd_wait
    call    a20_test
    je      a20_ok

    movw    $msg_a20, %si
    call    puts16
    jmp     fail
a20_ok:
    sti
    jmp     e820_start

/* returns ZF=1 when the A20 line is enabled */
a20_test:
    pushw   %fs
    movw    $0x0000, %ax
    movw    %ax, %fs
    movb    $0xAA, %fs:0x0500
    movw    $0xFFFF, %ax
    movw    %ax, %fs
    movb    $0x55, %fs:0x0510
    movw    $0x0000, %ax
    movw    %ax, %fs
    cmpb    $0xAA, %fs:0x0500
    popw    %fs
    ret

kbd_wait:
    inb     $0x64, %al
    testb   $0x02, %al
    jnz     kbd_wait
    ret


    /* ---- E820 memory map ---- */
e820_start:
e820_start:
    xorw    %ax, %ax
    movw    %ax, %es
    xorl    %ebx, %ebx
    movl    $E820_BUF, %eax
    movl    %eax, e820_ptr
    xorl    %ebp, %ebp
e820_loop:
    movl    $0xE820, %eax
    movl    $0x534D4150, %edx
    movl    $24, %ecx
    movl    e820_ptr, %edi
    int     $0x15
    jc      e820_done
    cmpl    $0x534D4150, %eax
    jne     e820_done
    incl    %ebp
    addl    $24, e820_ptr
    testl   %ebx, %ebx
    jz      e820_done
    cmpl    $32, %ebp
    jge     e820_done
    jmp     e820_loop
e820_done:
    movl    %ebp, BOOTINFO+0x24
    movl    $E820_BUF, BOOTINFO+0x28

    /* ---- VBE controller info ---- */
    xorw    %ax, %ax
    movw    %ax, %es
    movw    $VBE_INFO, %di
    movl    $0x32454256, %es:(%di)   /* 'VBE2' */
    movw    $0x4F00, %ax
    int     $0x10
    cmpw    $0x004F, %ax
    jne     vbe_fail
    cmpl    $0x41534556, VBE_INFO     /* 'VESA' */
    jne     vbe_fail

    movw    $prefs, %ax
    movw    %ax, pref_ptr
next_pref:
    movw    pref_ptr, %si
    movw    (%si), %ax
    testw   %ax, %ax
    jz      vbe_fail
    movw    %ax, pref_w
    movw    2(%si), %ax
    movw    %ax, pref_h
    addw    $4, %si
    movw    %si, pref_ptr

    movw    VBE_INFO+0x0E, %ax
    movw    %ax, list_off
    movw    VBE_INFO+0x10, %ax
    movw    %ax, list_seg

scan_mode:
    movw    list_seg, %ax
    movw    %ax, %es
    movw    list_off, %di
    movw    %es:(%di), %cx
    cmpw    $0xFFFF, %cx
    je      next_pref
    addw    $2, %di
    movw    %di, list_off
    movw    %cx, MODE_NUM

    xorw    %ax, %ax
    movw    %ax, %es
    movw    $VBE_MODEINFO, %di
    movw    $0x4F01, %ax
    movw    MODE_NUM, %cx
    int     $0x10
    cmpw    $0x004F, %ax
    jne     scan_mode

    movw    VBE_MODEINFO+0x00, %ax
    andw    $0x0081, %ax
    cmpw    $0x0081, %ax
    jne     scan_mode
    movw    pref_w, %ax
    cmpw    %ax, VBE_MODEINFO+0x12
    jne     scan_mode
    movw    pref_h, %ax
    cmpw    %ax, VBE_MODEINFO+0x14
    jne     scan_mode
    cmpb    $32, VBE_MODEINFO+0x19
    jne     scan_mode
    jmp     vbe_set

vbe_fail:
    movw    $msg_vbe, %si
    call    puts16
    jmp     fail

vbe_set:
    movw    MODE_NUM, %bx
    orw     $0x4000, %bx
    movw    $0x4F02, %ax
    int     $0x10
    cmpw    $0x004F, %ax
    jne     vbe_fail

    /* re-read mode info for final geometry */
    xorw    %ax, %ax
    movw    %ax, %es
    movw    $VBE_MODEINFO, %di
    movw    $0x4F01, %ax
    movw    MODE_NUM, %cx
    int     $0x10
    cmpw    $0x004F, %ax
    jne     vbe_fail

    movl    $0x4F585458, BOOTINFO+0x00     /* 'XTXO' */
    movl    VBE_MODEINFO+0x28, %eax
    testl   %eax, %eax
    jz      vbe_fail
    movl    %eax, BOOTINFO+0x04
    movzwl  VBE_MODEINFO+0x12, %eax
    movl    %eax, BOOTINFO+0x08
    movzwl  VBE_MODEINFO+0x14, %eax
    movl    %eax, BOOTINFO+0x0C
    movzwl  VBE_MODEINFO+0x10, %eax
    movl    %eax, BOOTINFO+0x10
    movzbl  VBE_MODEINFO+0x19, %eax
    movl    %eax, BOOTINFO+0x14
    movzwl  MODE_NUM, %eax
    movl    %eax, BOOTINFO+0x18
    movl    $KERNEL_SECTORS, BOOTINFO+0x1C

    /* ---- load kernel at 0x10000 ---- */
    movl    $KERNEL_SECTORS, %ebp
    movl    $KERNEL_ADDR, %eax
    movl    %eax, kload_addr
    movl    $KERNEL_LBA, %eax
    movl    %eax, kdap_lba
load_loop:
    testl   %ebp, %ebp
    jz      load_done
    movl    %ebp, %eax
    cmpl    $32, %eax
    jbe     1f
    movl    $32, %eax
1:  movw    %ax, kdap_count
    movl    kload_addr, %eax
    movl    %eax, %edx
    andl    $0x000F, %edx
    movw    %dx, kdap_off
    shrl    $4, %eax
    movw    %ax, kdap_seg
    movb    $0x42, %ah
    movb    boot_drive, %dl
    movw    $kdap, %si
    int     $0x13
    jc      load_fail

    movzwl  kdap_count, %eax
    subl    %eax, %ebp
    addl    %eax, kdap_lba
    shll    $9, %eax
    addl    %eax, kload_addr
    jmp     load_loop

load_fail:
    movw    $msg_kern, %si
    call    puts16
    jmp     fail

load_done:
    movw    $msg_go, %si
    call    puts16

    /* ---- enter protected mode ---- */
    cli
    lgdt    gdt_desc
    movl    %cr0, %eax
    orl     $0x00000001, %eax
    movl    %eax, %cr0
    ljmp    $0x08, $pm_entry

.code32
pm_entry:
    movw    $0x10, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %fs
    movw    %ax, %gs
    movw    %ax, %ss
    movl    $0x90000, %esp
    pushl   $BOOTINFO
    ljmp    $0x08, $KERNEL_ADDR

.code16
puts16:
    lodsb
    testb   %al, %al
    jz      1f
    movb    $0x0E, %ah
    movw    $0x0007, %bx
    int     $0x10
    jmp     puts16
1:  ret

fail:
    movw    $msg_fail, %si
    call    puts16
halt:
    cli
    hlt
    jmp     halt

msg_stage2: .asciz "XTXOS: stage2\r\n"
msg_a20:    .asciz "XTXOS: A20 failed\r\n"
msg_vbe:    .asciz "XTXOS: VBE mode failed\r\n"
msg_kern:   .asciz "XTXOS: kernel read failed\r\n"
msg_go:     .asciz "XTXOS: entering protected mode\r\n"
msg_fail:   .asciz "XTXOS: boot halted\r\n"

.section .data
boot_drive: .byte 0
pref_ptr:   .word 0
pref_w:     .word 0
pref_h:     .word 0
list_off:   .word 0
list_seg:   .word 0
kload_addr: .long 0
e820_ptr:   .long 0

.align 4
prefs:
    .word 1280, 800
    .word 1280, 720
    .word 1024, 768
    .word 800, 600
    .word 640, 480
    .word 0, 0

.align 4
kdap:
    .byte   0x10, 0x00
kdap_count: .word 32
kdap_off:   .word 0
kdap_seg:   .word 0x1000
kdap_lba:   .quad KERNEL_LBA

.align 8
gdt:
    .quad 0x0000000000000000
    .quad 0x00CF9A000000FFFF
    .quad 0x00CF92000000FFFF
gdt_end:
gdt_desc:
    .word gdt_end - gdt - 1
    .long gdt
