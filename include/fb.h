#ifndef XTX_FB_H
#define XTX_FB_H

#include "types.h"

typedef struct framebuffer {
    uint32_t *addr;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;      /* bytes per scanline */
    uint32_t stride;     /* pixels per scanline */
    uint32_t bpp;
    uint32_t back;       /* back buffer physical ptr (allocated by kmain) */
} framebuffer_t;

extern framebuffer_t g_fb;

struct boot_info;
void fb_init(const struct boot_info *bi);

static inline void fb_put(int x, int y, uint32_t color)
{
    if ((unsigned)x < g_fb.width && (unsigned)y < g_fb.height)
        g_fb.addr[(uint32_t)y * g_fb.stride + (uint32_t)x] = color;
}

static inline uint32_t fb_get(int x, int y)
{
    if ((unsigned)x < g_fb.width && (unsigned)y < g_fb.height)
        return g_fb.addr[(uint32_t)y * g_fb.stride + (uint32_t)x];
    return 0;
}

void fb_clear(uint32_t color);
void fb_fill(int x, int y, int w, int h, uint32_t color);
void fb_blend(int x, int y, uint32_t color, uint8_t alpha);

#endif
