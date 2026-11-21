#include "fb.h"
#include "bootinfo.h"
#include "types.h"

framebuffer_t g_fb;

void fb_init(const struct boot_info *bi)
{
    g_fb.addr = (uint32_t *)(uintptr_t)bi->fb_addr;
    g_fb.width = bi->width;
    g_fb.height = bi->height;
    g_fb.pitch = bi->pitch;
    g_fb.stride = bi->pitch / 4;
    g_fb.bpp = bi->bpp;
}

void fb_clear(uint32_t color)
{
    for (uint32_t y = 0; y < g_fb.height; y++) {
        uint32_t *row = g_fb.addr + y * g_fb.stride;
        for (uint32_t x = 0; x < g_fb.width; x++)
            row[x] = color;
    }
}

void fb_fill(int x, int y, int w, int h, uint32_t color)
{
    int x0 = MAX(0, x), y0 = MAX(0, y);
    int x1 = MIN((int)g_fb.width, x + w), y1 = MIN((int)g_fb.height, y + h);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = g_fb.addr + (uint32_t)yy * g_fb.stride;
        for (int xx = x0; xx < x1; xx++)
            row[xx] = color;
    }
}

void fb_blend(int x, int y, uint32_t color, uint8_t alpha)
{
    if ((unsigned)x >= g_fb.width || (unsigned)y >= g_fb.height)
        return;
    uint32_t *p = &g_fb.addr[(uint32_t)y * g_fb.stride + (uint32_t)x];
    uint32_t dst = *p;
    uint32_t a = alpha;
    uint32_t ia = 255 - a;
    uint32_t r = (((color >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * ia) / 255;
    uint32_t g = (((color >> 8) & 0xFF) * a + ((dst >> 8) & 0xFF) * ia) / 255;
    uint32_t b = ((color & 0xFF) * a + (dst & 0xFF) * ia) / 255;
    *p = (r << 16) | (g << 8) | b;
}
