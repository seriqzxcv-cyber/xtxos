#include "idt.h"
#include "pic.h"
#include "io.h"
#include "serial.h"
#include "types.h"

typedef struct __attribute__((packed)) idt_entry {
    uint16_t base_low;
    uint16_t sel;
    uint8_t zero;
    uint8_t flags;
    uint16_t base_high;
} idt_entry_t;

typedef struct __attribute__((packed)) idt_ptr {
    uint16_t limit;
    uint32_t base;
} idt_ptr_t;

static idt_entry_t g_idt[256];
static idt_ptr_t g_idtp;
static irq_handler_t g_irq_handlers[16];

extern void isr0(void);  extern void isr1(void);  extern void isr2(void);  extern void isr3(void);
extern void isr4(void);  extern void isr5(void);  extern void isr6(void);  extern void isr7(void);
extern void isr8(void);  extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void); extern void isr15(void);
extern void isr16(void); extern void isr17(void); extern void isr18(void); extern void isr19(void);
extern void isr20(void); extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void); extern void isr27(void);
extern void isr28(void); extern void isr29(void); extern void isr30(void); extern void isr31(void);
extern void irq0(void);  extern void irq1(void);  extern void irq2(void);  extern void irq3(void);
extern void irq4(void);  extern void irq5(void);  extern void irq6(void);  extern void irq7(void);
extern void irq8(void);  extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void); extern void irq15(void);

static void idt_set_gate(int n, uint32_t handler)
{
    g_idt[n].base_low = (uint16_t)(handler & 0xFFFF);
    g_idt[n].base_high = (uint16_t)((handler >> 16) & 0xFFFF);
    g_idt[n].sel = 0x08;
    g_idt[n].zero = 0;
    g_idt[n].flags = 0x8E;
}

void idt_init(void)
{
    uint32_t isrs[32] = {
        (uint32_t)isr0,  (uint32_t)isr1,  (uint32_t)isr2,  (uint32_t)isr3,
        (uint32_t)isr4,  (uint32_t)isr5,  (uint32_t)isr6,  (uint32_t)isr7,
        (uint32_t)isr8,  (uint32_t)isr9,  (uint32_t)isr10, (uint32_t)isr11,
        (uint32_t)isr12, (uint32_t)isr13, (uint32_t)isr14, (uint32_t)isr15,
        (uint32_t)isr16, (uint32_t)isr17, (uint32_t)isr18, (uint32_t)isr19,
        (uint32_t)isr20, (uint32_t)isr21, (uint32_t)isr22, (uint32_t)isr23,
        (uint32_t)isr24, (uint32_t)isr25, (uint32_t)isr26, (uint32_t)isr27,
        (uint32_t)isr28, (uint32_t)isr29, (uint32_t)isr30, (uint32_t)isr31,
    };
    uint32_t irqs[16] = {
        (uint32_t)irq0,  (uint32_t)irq1,  (uint32_t)irq2,  (uint32_t)irq3,
        (uint32_t)irq4,  (uint32_t)irq5,  (uint32_t)irq6,  (uint32_t)irq7,
        (uint32_t)irq8,  (uint32_t)irq9,  (uint32_t)irq10, (uint32_t)irq11,
        (uint32_t)irq12, (uint32_t)irq13, (uint32_t)irq14, (uint32_t)irq15,
    };

    for (int i = 0; i < 32; i++)
        idt_set_gate(i, isrs[i]);
    for (int i = 0; i < 16; i++)
        idt_set_gate(32 + i, irqs[i]);

    for (int i = 0; i < 16; i++)
        g_irq_handlers[i] = NULL;

    g_idtp.limit = sizeof(g_idt) - 1;
    g_idtp.base = (uint32_t)(uintptr_t)&g_idt;
    __asm__ volatile("lidt (%0)" : : "r"(&g_idtp));
}

void irq_install_handler(int irq, irq_handler_t handler)
{
    if (irq >= 0 && irq < 16)
        g_irq_handlers[irq] = handler;
}

void irq_uninstall_handler(int irq)
{
    if (irq >= 0 && irq < 16)
        g_irq_handlers[irq] = NULL;
}

void isr_handler(registers_t *r)
{
    static const char *names[32] = {
        "division by zero", "debug", "NMI", "breakpoint", "overflow",
        "bound range", "invalid opcode", "device not available",
        "double fault", "coprocessor overrun", "invalid TSS", "segment not present",
        "stack fault", "general protection fault", "page fault", "reserved",
        "x87 floating point", "alignment check", "machine check", "SIMD floating point",
        "virtualization", "control protection", "reserved", "reserved",
        "reserved", "reserved", "reserved", "reserved",
        "hypervisor", "VMM communication", "security", "reserved",
    };

    if (r->int_no < 32) {
        cli();
        serial_printf("\n[FATAL] exception %u: %s  err=%x eip=%x\n",
                      r->int_no, names[r->int_no], r->err_code, r->eip);
        serial_printf("eax=%x ebx=%x ecx=%x edx=%x\n", r->eax, r->ebx, r->ecx, r->edx);
        serial_printf("edi=%x esi=%x ebp=%x\n", r->edi, r->esi, r->ebp);
        for (;;)
            hlt();
    }

    if (r->int_no >= 32 && r->int_no < 48) {
        int irq = (int)r->int_no - 32;
        if (g_irq_handlers[irq])
            g_irq_handlers[irq](r);
        pic_send_eoi(irq);
    }
}
