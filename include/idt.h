#ifndef XTX_IDT_H
#define XTX_IDT_H

#include "types.h"

typedef struct registers {
    uint32_t gs, fs, es, ds;
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags;
} registers_t;

typedef void (*irq_handler_t)(registers_t *);

void idt_init(void);
void irq_install_handler(int irq, irq_handler_t handler);
void irq_uninstall_handler(int irq);
void irq_mask(int irq);
void irq_unmask(int irq);

#endif
