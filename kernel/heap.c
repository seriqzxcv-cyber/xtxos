#include "heap.h"
#include "types.h"

static uintptr_t g_base;
static size_t g_size;
static size_t g_used;

void heap_init(uintptr_t base, size_t size)
{
    g_base = (base + 15u) & ~15u;
    g_size = size;
    g_used = 0;
}

void *kmalloc(size_t size)
{
    size = (size + 15u) & ~15u;
    if (g_used + size > g_size)
        return NULL;
    void *p = (void *)(g_base + g_used);
    g_used += size;
    return p;
}

void *kzalloc(size_t size)
{
    void *p = kmalloc(size);
    if (!p)
        return NULL;
    uint8_t *b = p;
    for (size_t i = 0; i < size; i++)
        b[i] = 0;
    return p;
}

size_t heap_used(void) { return g_used; }
size_t heap_size(void) { return g_size; }
