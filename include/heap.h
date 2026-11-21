#ifndef XTX_HEAP_H
#define XTX_HEAP_H

#include "types.h"

void heap_init(uintptr_t base, size_t size);
void *kmalloc(size_t size);
void *kzalloc(size_t size);
size_t heap_used(void);
size_t heap_size(void);

#endif
