#include "gdt.h"
#include "types.h"

typedef struct __attribute__((packed)) gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_mid;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high;
} gdt_entry_t;

typedef struct __attribute__((packed)) gdt_ptr {
    uint16_t limit;
    uint32_t base;
} gdt_ptr_t;

static gdt_entry_t g_gdt[3];
static gdt_ptr_t g_gp;

extern void gdt_flush(uint32_t ptr);

static void gdt_set(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran)
{
    g_gdt[i].base_low = (uint16_t)(base & 0xFFFF);
    g_gdt[i].base_mid = (uint8_t)((base >> 16) & 0xFF);
    g_gdt[i].base_high = (uint8_t)((base >> 24) & 0xFF);
    g_gdt[i].limit_low = (uint16_t)(limit & 0xFFFF);
    g_gdt[i].granularity = (uint8_t)(((limit >> 16) & 0x0F) | (gran & 0xF0));
    g_gdt[i].access = access;
}

void gdt_init(void)
{
    gdt_set(0, 0, 0, 0, 0);
    gdt_set(1, 0, 0xFFFFF, 0x9A, 0xCF); /* ring0 code, flat 4 GiB */
    gdt_set(2, 0, 0xFFFFF, 0x92, 0xCF); /* ring0 data, flat 4 GiB */
    g_gp.limit = sizeof(g_gdt) - 1;
    g_gp.base = (uint32_t)(uintptr_t)&g_gdt;
    gdt_flush((uint32_t)(uintptr_t)&g_gp);
}
