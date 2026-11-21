#include "ui.h"
#include "gfx.h"
#include "rtc.h"
#include "string.h"
#include "heap.h"

ui_theme_t g_theme;
ui_state_t g_ui;
int g_theme_mode = 0; /* 0 light, 1 dark, 2 retro */
int g_light_theme = 1;
int g_accent_index = 0;
int g_wallpaper_id = 0;
uint32_t g_accent_color = 0x0A84FF;
boot_info_t *g_ui_boot;

static const uint32_t accents[] = {
    0x0A84FF, /* blue */
    0xBF5AF2, /* purple */
    0xFF375F, /* pink */
    0xFF9F0A, /* orange */
    0x30D158, /* green */
    0x8E8E93, /* graphite */
};
#define ACCENT_COUNT ((int)(sizeof(accents) / sizeof(accents[0])))

void theme_apply(void)
{
    ui_theme_t *t = &g_theme;
    t->retro = (g_theme_mode == 2);
    t->light = (g_theme_mode == 0);
    t->accent = t->retro ? 0x000080 : g_accent_color;
    gfx_set_text_aa(t->retro ? 0 : 1);

    if (t->retro) {
        t->menu_bg = 0xC0C0C0;
        t->menu_fg = 0x000000;
        t->menu_dim = 0x808080;
        t->win_bg = 0xC0C0C0;
        t->win_fg = 0x000000;
        t->win_dim = 0x808080;
        t->content_bg = 0xFFFFFF;
        t->title_bg = 0x000080;
        t->panel_bg = 0xC0C0C0;
        t->border = 0x000000;
        t->dock_bg = 0xC0C0C0;
        t->dock_border = 0xFFFFFF;
        t->button_bg = 0xC0C0C0;
        t->hover_bg = 0x000080;
        t->active_bg = 0x000080;
    } else if (t->light) {
        t->menu_bg = 0xEDEFF5;
        t->menu_fg = 0x1C1C1E;
        t->menu_dim = 0x6E6E76;
        t->win_bg = 0xFBFBFD;
        t->win_fg = 0x1C1C1E;
        t->win_dim = 0x86868B;
        t->content_bg = 0xFFFFFF;
        t->title_bg = 0xF2F2F6;
        t->panel_bg = 0xF4F4F7;
        t->border = 0x000000;
        t->dock_bg = 0xFFFFFF;
        t->dock_border = 0x000000;
        t->button_bg = 0xF0F1F6;
        t->hover_bg = 0x000000;
        t->active_bg = 0xE8E8ED;
    } else {
        t->menu_bg = 0x1C1C22;
        t->menu_fg = 0xF2F2F7;
        t->menu_dim = 0x9B9BA6;
        t->win_bg = 0x24242B;
        t->win_fg = 0xF2F2F7;
        t->win_dim = 0x9B9BA6;
        t->content_bg = 0x1B1B21;
        t->title_bg = 0x2C2C35;
        t->panel_bg = 0x202027;
        t->border = 0xFFFFFF;
        t->dock_bg = 0x2A2A33;
        t->dock_border = 0xFFFFFF;
        t->button_bg = 0x2C2C35;
        t->hover_bg = 0xFFFFFF;
        t->active_bg = 0x3A3A45;
    }
}

void theme_set_mode(int mode)
{
    if (mode < 0 || mode > 2)
        mode = 0;
    g_theme_mode = mode;
    g_light_theme = (mode == 0);

    if (mode == 2) {
        wallpaper_generate_retro();
    } else {
        if (mode == 0 && g_wallpaper_id == 1)
            g_wallpaper_id = 0;
        if (mode == 1 && g_wallpaper_id == 0)
            g_wallpaper_id = 1;
        wallpaper_generate(g_wallpaper_id);
    }
    theme_apply();
    for (int i = 0; i < g_ui.count; i++) {
        if (g_ui.win[i].open && g_ui.win[i].maximized) {
            g_ui.win[i].maximized = false;
            g_ui.win[i].x = g_ui.win[i].rx;
            g_ui.win[i].y = g_ui.win[i].ry;
            g_ui.win[i].w = g_ui.win[i].rw;
            g_ui.win[i].h = g_ui.win[i].rh;
            app_resize(g_ui.win[i].app, &g_ui.win[i]);
        }
    }
    g_ui.dirty = true;
}

void theme_set_light(int light)
{
    theme_set_mode(light ? 0 : 1);
}

void theme_set_accent(int idx)
{
    if (idx < 0)
        idx = 0;
    if (idx >= ACCENT_COUNT)
        idx = ACCENT_COUNT - 1;
    g_accent_index = idx;
    g_accent_color = accents[idx];
    theme_apply();
    g_ui.dirty = true;
}

static int clamp255(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

static int wave(int t)
{
    t %= 512;
    if (t < 0)
        t += 512;
    int v = t < 256 ? t : 512 - t;
    return v - 128; /* -128..127 */
}

typedef struct blob {
    int cx, cy, r, color, strength;
} blob_t;

void wallpaper_generate(int id)
{
    enum { LW = 320, LH = 200 };
    uint32_t *low = kmalloc((size_t)LW * LH * sizeof(uint32_t));
    if (!low)
        return;
    const int W = g_width, H = g_height;

    int top, bot;
    blob_t blobs[4];
    int blob_count = 0;
    int ribbons = 0;

    switch (id & 3) {
    case 0: /* Sunrise */
        top = 0x6FA8FF; bot = 0xFFC3A8;
        blobs[blob_count++] = (blob_t){ 55, 25, 140, 0xFFE08A, 85 };
        blobs[blob_count++] = (blob_t){ 275, 75, 150, 0xFF8FB8, 70 };
        blobs[blob_count++] = (blob_t){ 160, 215, 170, 0x7FB0FF, 55 };
        break;
    case 1: /* синий */
        top = 0x070B1E; bot = 0x1B0B3A;
        blobs[blob_count++] = (blob_t){ 40, 40, 160, 0x1DE0C0, 95 };
        blobs[blob_count++] = (blob_t){ 280, 90, 180, 0x8A5CFF, 105 };
        blobs[blob_count++] = (blob_t){ 160, 210, 180, 0xFF6A3D, 70 };
        ribbons = 1;
        break;
    case 2: /* Monterey */
        top = 0x062238; bot = 0x0B4E5C;
        blobs[blob_count++] = (blob_t){ 90, 150, 190, 0x1FA8C9, 95 };
        blobs[blob_count++] = (blob_t){ 260, 40, 170, 0x3D6BFF, 95 };
        blobs[blob_count++] = (blob_t){ 20, 220, 150, 0x7CE0D3, 60 };
        ribbons = 1;
        break;
    default: /* Bloom */
        top = 0x080617; bot = 0x2C0A33;
        blobs[blob_count++] = (blob_t){ 160, 100, 150, 0xB14CFF, 100 };
        blobs[blob_count++] = (blob_t){ 80, 60, 120, 0x3D6BFF, 80 };
        blobs[blob_count++] = (blob_t){ 250, 150, 140, 0xFF4D9E, 90 };
        blobs[blob_count++] = (blob_t){ 160, 220, 170, 0x2A1A6B, 70 };
        break;
    }

    int tr = (top >> 16) & 0xFF, tg = (top >> 8) & 0xFF, tb = top & 0xFF;
    int br = (bot >> 16) & 0xFF, bg = (bot >> 8) & 0xFF, bb = bot & 0xFF;

    for (int y = 0; y < LH; y++) {
        int t = y * 255 / (LH - 1);
        int r = tr + (br - tr) * t / 255;
        int g = tg + (bg - tg) * t / 255;
        int b = tb + (bb - tb) * t / 255;

        for (int x = 0; x < LW; x++) {
            int rr = r, gg = g, bb2 = b;

            for (int i = 0; i < blob_count; i++) {
                int dx = x - blobs[i].cx;
                int dy = (y - blobs[i].cy) * 3 / 2;
                int d2 = dx * dx + dy * dy;
                int r2 = blobs[i].r * blobs[i].r;
                if (r2 == 0)
                    continue;
                if (d2 >= r2)
                    continue;
                int f = (r2 - d2) * 255 / r2;
                f = f * blobs[i].strength / 255;
                rr += ((blobs[i].color >> 16) & 0xFF) * f / 255;
                gg += ((blobs[i].color >> 8) & 0xFF) * f / 255;
                bb2 += (blobs[i].color & 0xFF) * f / 255;
            }

            if (ribbons) {
                int yl = 80 + 30 * wave(x * 2 + 40) / 128 + 14 * wave(x * 5 + 210) / 128;
                int dy = y - yl;
                if (dy < 0) dy = -dy;
                if (dy < 42) {
                    int f = (42 - dy) * 255 / 42;
                    rr += 24 * f / 255;
                    gg += 180 * f / 255;
                    bb2 += 160 * f / 255;
                }
                int yl2 = 130 + 22 * wave(x * 3 + 180) / 128;
                int dy2 = y - yl2;
                if (dy2 < 0) dy2 = -dy2;
                if (dy2 < 26) {
                    int f = (26 - dy2) * 255 / 26;
                    rr += 90 * f / 255;
                    gg += 60 * f / 255;
                    bb2 += 200 * f / 255;
                }
            }

            low[y * LW + x] = ((uint32_t)clamp255(rr) << 16) |
                              ((uint32_t)clamp255(gg) << 8) |
                              (uint32_t)clamp255(bb2);
        }
    }

    /* 4x bilinear upscale into the wallpaper buffer */
    uint32_t *dst = g_wallpaper;
    int sx_scale = W / LW;
    int sy_scale = H / LH;
    if (sx_scale < 1) sx_scale = 1;
    if (sy_scale < 1) sy_scale = 1;
    int shift = 0;
    int denom = sx_scale * sy_scale;
    while ((1 << shift) < denom)
        shift++;

    for (int y = 0; y < H; y++) {
        int sy = y / sy_scale;
        int fy = y % sy_scale;
        int sy2 = sy + 1 < LH ? sy + 1 : sy;
        for (int x = 0; x < W; x++) {
            int sx = x / sx_scale;
            int fx = x % sx_scale;
            int sx2 = sx + 1 < LW ? sx + 1 : sx;
            uint32_t p00 = low[sy * LW + sx], p10 = low[sy * LW + sx2];
            uint32_t p01 = low[sy2 * LW + sx], p11 = low[sy2 * LW + sx2];
            uint32_t w00 = (uint32_t)(sx_scale - fx) * (uint32_t)(sy_scale - fy);
            uint32_t w10 = (uint32_t)fx * (uint32_t)(sy_scale - fy);
            uint32_t w01 = (uint32_t)(sx_scale - fx) * (uint32_t)fy;
            uint32_t w11 = (uint32_t)fx * (uint32_t)fy;
            uint32_t r = (((p00 >> 16) & 0xFF) * w00 + ((p10 >> 16) & 0xFF) * w10 +
                          ((p01 >> 16) & 0xFF) * w01 + ((p11 >> 16) & 0xFF) * w11) >> shift;
            uint32_t g = (((p00 >> 8) & 0xFF) * w00 + ((p10 >> 8) & 0xFF) * w10 +
                          ((p01 >> 8) & 0xFF) * w01 + ((p11 >> 8) & 0xFF) * w11) >> shift;
            uint32_t b = ((p00 & 0xFF) * w00 + (p10 & 0xFF) * w10 +
                          (p01 & 0xFF) * w01 + (p11 & 0xFF) * w11) >> shift;
            dst[y * W + x] = (r << 16) | (g << 8) | b;
        }
    }
}

void wallpaper_generate_retro(void)
{
    for (int y = 0; y < g_height; y++) {
        uint32_t *row = g_wallpaper + (uint32_t)y * g_width;
        for (int x = 0; x < g_width; x++) {
            uint32_t c = 0x008080;
            if (((x >> 1) + (y >> 1)) & 1)
                c = 0x008484;
            row[x] = c;
        }
    }
}

void ui_time_string(char *buf, size_t size)
{
    datetime_t dt;
    rtc_read(&dt);
    static const char *mon_short[] = {
        "янв", "фев", "мар", "апр", "мая", "июн",
        "июл", "авг", "сен", "окт", "ноя", "дек",
    };
    const char *m = (dt.month >= 1 && dt.month <= 12) ? mon_short[dt.month - 1] : "";
    ksnprintf(buf, size, "%d %s  %02d:%02d", dt.day, m, dt.hour, dt.minute);
}
