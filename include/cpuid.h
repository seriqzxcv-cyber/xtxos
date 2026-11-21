#ifndef XTX_CPUID_H
#define XTX_CPUID_H

#include "types.h"

void cpuid(uint32_t leaf, uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx);
void cpu_brand(char *out, size_t size);
void cpu_vendor(char *out, size_t size);

#endif
