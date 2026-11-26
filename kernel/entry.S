/* XTXOS kernel entry point */
.section .text.entry
.globl _start
.extern kmain
.extern __bss_start
.extern __bss_end

_start:
    cli
    movl    (%esp), %ebx          /* bootinfo pointer pushed by stage2 */
    movl    $0x1E0000, %esp   /* 128 КБ стека ниже кучи (0x200000) */
    cld

    /* zero .bss */
    movl    $__bss_start, %edi
    movl    $__bss_end, %ecx
    subl    %edi, %ecx
    xorl    %eax, %eax
    rep stosb

    pushl   %ebx
    call    kmain

1:  cli
    hlt
    jmp     1b
