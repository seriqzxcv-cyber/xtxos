#include "gfx.h"
#include "fb.h"
#include "string.h"

uint32_t *g_back;
int g_width = 1280, g_height = 800;
uint32_t *g_wallpaper;

static int g_cx0, g_cy0, g_cx1 = 1280, g_cy1 = 800;
static int g_text_aa = 1;

void gfx_init(int width, int height, uint32_t *back, uint32_t *wallpaper)
{
    g_width = width;
    g_height = height;
    g_back = back;
    g_wallpaper = wallpaper;
    g_cx0 = 0;
    g_cy0 = 0;
    g_cx1 = width;
    g_cy1 = height;
}

void gfx_present(void)
{
    if (g_fb.stride == (uint32_t)g_width) {
        memcpy(g_fb.addr, g_back, (size_t)g_width * (size_t)g_height * 4);
        return;
    }
    for (int y = 0; y < g_height; y++) {
        uint32_t *dst = g_fb.addr + (uint32_t)y * g_fb.stride;
        const uint32_t *src = g_back + (uint32_t)y * g_width;
        memcpy(dst, src, (size_t)g_width * 4);
    }
}

void gfx_present_rect(int x, int y, int w, int h)
{
    int x0 = MAX(x, 0), y0 = MAX(y, 0);
    int x1 = MIN(x + w, g_width), y1 = MIN(y + h, g_height);
    if (x0 >= x1 || y0 >= y1)
        return;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *dst = g_fb.addr + (uint32_t)yy * g_fb.stride + (uint32_t)x0;
        const uint32_t *src = g_back + (uint32_t)yy * g_width + (uint32_t)x0;
        memcpy(dst, src, (size_t)(x1 - x0) * 4);
    }
}

void gfx_set_text_aa(int on)
{
    g_text_aa = on ? 1 : 0;
}

void gfx_set_clip(int x0, int y0, int x1, int y1)
{
    g_cx0 = x0 < 0 ? 0 : x0;
    g_cy0 = y0 < 0 ? 0 : y0;
    g_cx1 = x1 > g_width ? g_width : x1;
    g_cy1 = y1 > g_height ? g_height : y1;
}

void gfx_reset_clip(void)
{
    g_cx0 = 0;
    g_cy0 = 0;
    g_cx1 = g_width;
    g_cy1 = g_height;
}

static inline uint32_t blend(uint32_t dst, uint32_t src, uint32_t a)
{
    uint32_t ia = 255 - a;
    uint32_t r = (((src >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * ia) >> 8;
    uint32_t g = (((src >> 8) & 0xFF) * a + ((dst >> 8) & 0xFF) * ia) >> 8;
    uint32_t b = ((src & 0xFF) * a + (dst & 0xFF) * ia) >> 8;
    return (r << 16) | (g << 8) | b;
}

uint32_t gfx_blend(uint32_t dst, uint32_t src, uint8_t a)
{
    return blend(dst, src, a);
}

void gfx_outline(int x, int y, int w, int h, uint32_t color)
{
    gfx_fill(x, y, w, 1, color);
    gfx_fill(x, y + h - 1, w, 1, color);
    gfx_fill(x, y, 1, h, color);
    gfx_fill(x + w - 1, y, 1, h, color);
}

void gfx_bevel(int x, int y, int w, int h, int raised)
{
    uint32_t light = 0xFFFFFF;
    uint32_t dark = 0x404040;
    if (raised) {
        gfx_fill(x, y, w, 2, light);
        gfx_fill(x, y, 2, h, light);
        gfx_fill(x, y + h - 2, w, 2, dark);
        gfx_fill(x + w - 2, y, 2, h, dark);
    } else {
        gfx_fill(x, y, w, 2, dark);
        gfx_fill(x, y, 2, h, dark);
        gfx_fill(x, y + h - 2, w, 2, light);
        gfx_fill(x + w - 2, y, 2, h, light);
    }
}

void gfx_pixel(int x, int y, uint32_t color)
{
    if (x < g_cx0 || y < g_cy0 || x >= g_cx1 || y >= g_cy1)
        return;
    g_back[(uint32_t)y * g_width + (uint32_t)x] = color;
}

void gfx_pixel_a(int x, int y, uint32_t color, uint8_t a)
{
    if (a == 0 || x < g_cx0 || y < g_cy0 || x >= g_cx1 || y >= g_cy1)
        return;
    uint32_t *p = &g_back[(uint32_t)y * g_width + (uint32_t)x];
    if (a >= 255)
        *p = color;
    else
        *p = blend(*p, color, a);
}

void gfx_fill(int x, int y, int w, int h, uint32_t color)
{
    gfx_fill_a(x, y, w, h, color, 255);
}

void gfx_fill_a(int x, int y, int w, int h, uint32_t color, uint8_t a)
{
    int x0 = MAX(x, g_cx0), y0 = MAX(y, g_cy0);
    int x1 = MIN(x + w, g_cx1), y1 = MIN(y + h, g_cy1);
    if (x0 >= x1 || y0 >= y1)
        return;

    if (a >= 255) {
        for (int yy = y0; yy < y1; yy++) {
            uint32_t *row = g_back + (uint32_t)yy * g_width;
            for (int xx = x0; xx < x1; xx++)
                row[xx] = color;
        }
    } else {
        for (int yy = y0; yy < y1; yy++) {
            uint32_t *row = g_back + (uint32_t)yy * g_width;
            for (int xx = x0; xx < x1; xx++)
                row[xx] = blend(row[xx], color, a);
        }
    }
}

static int isqrt32(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (int)r;
}

void gfx_round_a(int x, int y, int w, int h, int r, uint32_t color, uint8_t a)
{
    if (w <= 0 || h <= 0)
        return;
    if (r < 0) r = 0;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    if (a >= 255) {
        int y0 = MAX(y, g_cy0), y1 = MIN(y + h, g_cy1);
        for (int py = y0; py < y1; py++) {
            int chord = r;
            int cy = py;
            if (cy < y + r)
                chord = isqrt32((uint32_t)(r * r - (y + r - cy) * (y + r - cy)));
            else if (cy >= y + h - r)
                chord = isqrt32((uint32_t)(r * r - (cy - (y + h - r - 1)) * (cy - (y + h - r - 1))));
            int left = x + r - chord;
            int right = x + w - r + chord;
            if (left < x) left = x;
            if (right > x + w) right = x + w;
            int cx0 = MAX(left, g_cx0), cx1 = MIN(right, g_cx1);
            if (cx0 < cx1)
                gfx_fill(cx0, py, cx1 - cx0, 1, color);
        }
        return;
    }

    int x0 = MAX(x, g_cx0), y0 = MAX(y, g_cy0);
    int x1 = MIN(x + w, g_cx1), y1 = MIN(y + h, g_cy1);
    if (x0 >= x1 || y0 >= y1)
        return;

    int rr = r * r;
    int rin = (r - 1) * (r - 1);
    int r_in_x0 = x + r, r_in_x1 = x + w - r - 1;
    int r_in_y0 = y + r, r_in_y1 = y + h - r - 1;

    for (int py = y0; py < y1; py++) {
        uint32_t *row = g_back + (uint32_t)py * g_width;
        int cy = py;
        if (cy < r_in_y0) cy = r_in_y0;
        else if (cy > r_in_y1) cy = r_in_y1;
        for (int px = x0; px < x1; px++) {
            int cx = px;
            if (cx < r_in_x0) cx = r_in_x0;
            else if (cx > r_in_x1) cx = r_in_x1;
            int dx = px - cx, dy = py - cy;
            int d2 = dx * dx + dy * dy;
            if (d2 <= rin) {
                if (a)
                    row[px] = blend(row[px], color, a);
            } else if (d2 < rr) {
                int d = isqrt32((uint32_t)d2);
                int cov = r - d;
                if (cov <= 0)
                    continue;
                int alpha = cov > 1 ? 255 : cov * 255;
                alpha = alpha * a / 255;
                row[px] = blend(row[px], color, (uint32_t)alpha);
            }
        }
    }
}

void gfx_round(int x, int y, int w, int h, int r, uint32_t color)
{
    gfx_round_a(x, y, w, h, r, color, 255);
}

void gfx_shadow(int x, int y, int w, int h, int r, int alpha)
{
    for (int i = 4; i >= 1; i--) {
        int grow = i * 3;
        gfx_round_a(x - grow, y - grow + 9, w + grow * 2, h + grow * 2,
                    r + grow, 0x000000, (uint8_t)(alpha / 8));
    }
    gfx_round_a(x - 1, y + 7, w + 2, h + 2, r + 1, 0x000000, (uint8_t)(alpha / 3));
}

void gfx_vgrad(int x, int y, int w, int h, uint32_t top, uint32_t bottom)
{
    if (w <= 0 || h <= 0)
        return;
    for (int i = 0; i < h; i++) {
        int t = h > 1 ? (i * 255) / (h - 1) : 0;
        int r = (int)((top >> 16) & 0xFF) + (((int)((bottom >> 16) & 0xFF) - (int)((top >> 16) & 0xFF)) * t) / 255;
        int g = (int)((top >> 8) & 0xFF) + (((int)((bottom >> 8) & 0xFF) - (int)((top >> 8) & 0xFF)) * t) / 255;
        int b = (int)(top & 0xFF) + (((int)(bottom & 0xFF) - (int)(top & 0xFF)) * t) / 255;
        gfx_fill(x, y + i, w, 1, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
    }
}

void gfx_line(int x0, int y0, int x1, int y1, uint32_t color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        gfx_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
    }
}

void gfx_circle_a(int cx, int cy, int r, uint32_t color, uint8_t a)
{
    for (int y = -r; y <= r; y++) {
        for (int x = -r; x <= r; x++) {
            int d2 = x * x + y * y;
            if (d2 <= r * r)
                gfx_pixel_a(cx + x, cy + y, color, a);
        }
    }
}

void gfx_circle(int cx, int cy, int r, uint32_t color)
{
    gfx_circle_a(cx, cy, r, color, 255);
}

/* A twelve-dot loading wheel.  phase advances one dot per frame, which
 * makes the bright trail rotate clockwise. */
void gfx_spinner(int cx, int cy, int radius, int phase, uint32_t color)
{
    static const int sx[12] = {
        0, 50, 87, 100, 87, 50, 0, -50, -87, -100, -87, -50
    };
    static const int sy[12] = {
        -100, -87, -50, 0, 50, 87, 100, 87, 50, 0, -50, -87
    };
    int dot = radius / 7;
    if (dot < 2)
        dot = 2;
    if (dot > 5)
        dot = 5;

    for (int i = 0; i < 12; i++) {
        int idx = (i + phase) % 12;
        if (idx < 0)
            idx += 12;
        int alpha = 40 + (idx * 215) / 11;
        int px = cx + sx[i] * radius / 100;
        int py = cy + sy[i] * radius / 100;
        gfx_circle_a(px, py, dot, color, (uint8_t)alpha);
    }
}

static const glyph_t *font_glyph(const font_t *f, uint32_t cp, int *index)
{
    int lo = 0, hi = f->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t v = f->cps[mid];
        if (v == cp) {
            *index = mid;
            return &f->glyphs[mid];
        }
        if (v < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    *index = -1;
    if (cp != '?') {
        return font_glyph(f, '?', index);
    }
    return NULL;
}

int gfx_char(const font_t *f, int x, int y, uint32_t color, uint32_t cp, uint8_t a)
{
    int idx = 0;
    const glyph_t *g = font_glyph(f, cp, &idx);
    if (!g)
        return 0;
    int bytes_per = (f->cell_w * f->cell_h + 1) / 2;
    const uint8_t *data = f->pixels + (size_t)idx * bytes_per;
    int gx = x + g->bx;
    int gy = y + g->by;
    uint8_t ga = a;

    for (int py = 0; py < g->h; py++) {
        int yy = gy + py;
        if (yy < g_cy0 || yy >= g_cy1)
            continue;
        uint32_t *row = g_back + (uint32_t)yy * g_width;
        for (int px = 0; px < g->w; px++) {
            int xx = gx + px;
            if (xx < g_cx0 || xx >= g_cx1)
                continue;
            int bit = py * f->cell_w + px;
            uint8_t v = data[bit / 2];
            v = (bit & 1) ? (v & 0x0F) : (v >> 4);
            if (!v)
                continue;
            uint32_t alpha = (uint32_t)v * 17;
            if (!g_text_aa)
                alpha = v >= 8 ? 255 : 0;
            if (!alpha)
                continue;
            if (ga < 255)
                alpha = alpha * ga / 255;
            row[xx] = blend(row[xx], color, alpha);
        }
    }
    return g->adv;
}

int gfx_char_w(const font_t *f, uint32_t cp)
{
    int idx = 0;
    const glyph_t *g = font_glyph(f, cp, &idx);
    return g ? g->adv : 0;
}

uint32_t utf8_decode(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = *p;
    if (c < 0x80) {
        *s += 1;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && p[1]) {
        *s += 2;
        return ((c & 0x1F) << 6) | (p[1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && p[1] && p[2]) {
        *s += 3;
        return ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    }
    if ((c & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
        *s += 4;
        return ((c & 0x07) << 18) | ((p[1] & 0x3F) << 12) |
               ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    }
    *s += 1;
    return '?';
}

int utf8_encode(uint32_t cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

int gfx_text(const font_t *f, int x, int y, uint32_t color, const char *s)
{
    return gfx_text_a(f, x, y, color, 255, s);
}

int gfx_text_a(const font_t *f, int x, int y, uint32_t color, uint8_t a, const char *s)
{
    int start = x;
    while (*s) {
        uint32_t cp = utf8_decode(&s);
        if (cp == '\n') {
            x = start;
            y += f->cell_h;
            continue;
        }
        x += gfx_char(f, x, y, color, cp, a);
    }
    return x - start;
}

int gfx_text_w(const font_t *f, const char *s)
{
    int w = 0;
    while (*s) {
        uint32_t cp = utf8_decode(&s);
        if (cp == '\n')
            continue;
        w += gfx_char_w(f, cp);
    }
    return w;
}

void gfx_text_right(const font_t *f, int right, int y, uint32_t color, const char *s)
{
    gfx_text(f, right - gfx_text_w(f, s), y, color, s);
}

void gfx_text_center(const font_t *f, int cx, int y, uint32_t color, const char *s)
{
    gfx_text(f, cx - gfx_text_w(f, s) / 2, y, color, s);
}
