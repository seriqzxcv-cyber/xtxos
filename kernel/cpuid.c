#include "cpuid.h"
#include "string.h"

void cpuid(uint32_t leaf, uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx)
{
    __asm__ volatile("cpuid"
                     : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
                     : "a"(leaf), "c"(0));
}

void cpu_vendor(char *out, size_t size)
{
    uint32_t a, b, c, d;
    cpuid(0, &a, &b, &c, &d);
    char v[13];
    memcpy(v + 0, &b, 4);
    memcpy(v + 4, &d, 4);
    memcpy(v + 8, &c, 4);
    v[12] = 0;
    strncpy(out, v, size - 1);
    out[size - 1] = 0;
}

void cpu_brand(char *out, size_t size)
{
    uint32_t a, b, c, d;
    cpuid(0x80000000u, &a, &b, &c, &d);
    if (a < 0x80000004u) {
        out[0] = 0;
        return;
    }
    uint32_t regs[12];
    for (int i = 0; i < 3; i++) {
        cpuid(0x80000002u + (uint32_t)i, &a, &b, &c, &d);
        regs[i * 4 + 0] = a;
        regs[i * 4 + 1] = b;
        regs[i * 4 + 2] = c;
        regs[i * 4 + 3] = d;
    }
    char buf[49];
    memcpy(buf, regs, 48);
    buf[48] = 0;
    int start = 0;
    while (buf[start] == ' ')
        start++;
    strncpy(out, buf + start, size - 1);
    out[size - 1] = 0;
}
