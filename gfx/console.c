#include "console.h"
#include "gfx.h"
#include "heap.h"
#include "pit.h"
#include "string.h"

typedef __builtin_va_list va_list;

static void scroll_up(console_t *c)
{
    int n = c->cols;
    memmove(c->cps, c->cps + n, (size_t)(c->rows - 1) * (size_t)n * sizeof(uint32_t));
    memmove(c->fg, c->fg + n, (size_t)(c->rows - 1) * (size_t)n * sizeof(uint32_t));
    memmove(c->bg, c->bg + n, (size_t)(c->rows - 1) * (size_t)n * sizeof(uint32_t));
    uint32_t *row_cps = c->cps + (c->rows - 1) * n;
    uint32_t *row_fg = c->fg + (c->rows - 1) * n;
    uint32_t *row_bg = c->bg + (c->rows - 1) * n;
    for (int i = 0; i < n; i++) {
        row_cps[i] = 0;
        row_fg[i] = c->def_fg;
        row_bg[i] = c->def_bg;
    }
}

void console_init(console_t *c, int x, int y, int w, int h,
                  uint32_t fg, uint32_t bg)
{
    memset(c, 0, sizeof(*c));
    c->font = &font_mono15;
    c->cw = c->font->cell_w;
    c->ch = c->font->cell_h;
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
    c->cols = w / c->cw;
    c->rows = h / c->ch;
    c->def_fg = fg;
    c->def_bg = bg;
    c->cursor = true;
    c->dirty = true;
    size_t n = (size_t)c->cols * (size_t)c->rows;
    c->cps = kzalloc(n * sizeof(uint32_t));
    c->fg = kmalloc(n * sizeof(uint32_t));
    c->bg = kmalloc(n * sizeof(uint32_t));
    for (size_t i = 0; i < n; i++) {
        c->cps[i] = 0;
        c->fg[i] = fg;
        c->bg[i] = bg;
    }
    c->cx = c->cy = 0;
}

void console_clear(console_t *c)
{
    size_t n = (size_t)c->cols * (size_t)c->rows;
    for (size_t i = 0; i < n; i++) {
        c->cps[i] = 0;
        c->fg[i] = c->def_fg;
        c->bg[i] = c->def_bg;
    }
    c->cx = c->cy = 0;
    c->dirty = true;
}

void console_newline(console_t *c)
{
    c->cx = 0;
    c->cy++;
    if (c->cy >= c->rows) {
        scroll_up(c);
        c->cy = c->rows - 1;
    }
    c->dirty = true;
}

void console_putc(console_t *c, uint32_t cp, uint32_t fg, uint32_t bg)
{
    if (cp == '\n') {
        console_newline(c);
        return;
    }
    if (cp == '\r') {
        c->cx = 0;
        return;
    }
    if (cp == '\b') {
        if (c->cx > 0) {
            c->cx--;
            int i = c->cy * c->cols + c->cx;
            c->cps[i] = 0;
            c->fg[i] = c->def_fg;
            c->bg[i] = c->def_bg;
        }
        c->dirty = true;
        return;
    }
    if (cp == '\t') {
        int n = 4 - (c->cx & 3);
        while (n--)
            console_putc(c, ' ', fg, bg);
        return;
    }
    if (cp < 0x20)
        return;
    if (c->cx >= c->cols)
        console_newline(c);
    int i = c->cy * c->cols + c->cx;
    c->cps[i] = cp;
    c->fg[i] = fg;
    c->bg[i] = bg ? bg : c->def_bg;
    c->cx++;
    c->dirty = true;
}

void console_puts(console_t *c, const char *s, uint32_t fg, uint32_t bg)
{
    while (*s) {
        uint32_t cp = utf8_decode(&s);
        console_putc(c, cp, fg, bg);
    }
}

void console_printf(console_t *c, uint32_t fg, uint32_t bg, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    __builtin_va_start(ap, fmt);
    kvsnprintf(buf, sizeof(buf), fmt, ap);
    __builtin_va_end(ap);
    console_puts(c, buf, fg, bg);
}

void console_set_pos(console_t *c, int cx, int cy)
{
    c->cx = cx;
    c->cy = cy;
}

void console_erase_to_eol(console_t *c)
{
    for (int x = c->cx; x < c->cols; x++) {
        int i = c->cy * c->cols + x;
        c->cps[i] = 0;
        c->fg[i] = c->def_fg;
        c->bg[i] = c->def_bg;
    }
    c->dirty = true;
}

void console_cursor(console_t *c, bool on)
{
    c->cursor = on;
}

void console_render(console_t *c)
{
    gfx_set_clip(c->x, c->y, c->x + c->cols * c->cw, c->y + c->rows * c->ch);
    gfx_fill(c->x, c->y, c->cols * c->cw, c->rows * c->ch, c->def_bg);

    for (int row = 0; row < c->rows; row++) {
        for (int col = 0; col < c->cols; col++) {
            int i = row * c->cols + col;
            uint32_t cp = c->cps[i];
            if (!cp)
                continue;
            int px = c->x + col * c->cw;
            int py = c->y + row * c->ch;
            uint32_t bg = c->bg[i];
            if (bg != c->def_bg)
                gfx_fill(px, py, c->cw, c->ch, bg);
            char utf[8];
            int n = utf8_encode(cp, utf);
            utf[n] = 0;
            gfx_text(c->font, px, py, c->fg[i], utf);
        }
    }

    if (c->cursor && ((pit_uptime_ms() / 530) & 1) == 0) {
        int px = c->x + c->cx * c->cw;
        int py = c->y + c->cy * c->ch;
        int i = c->cy * c->cols + c->cx;

        if (c->cps[i]) {
            uint32_t fg = c->fg[i];
            gfx_fill(px, py, c->cw, c->ch, fg);
            char utf[8];
            int n = utf8_encode(c->cps[i], utf);
            utf[n] = 0;
            int fg_old = c->fg[i];
            c->fg[i] = c->bg[i];
            gfx_text(c->font, px, py, c->bg[i], utf);
            c->fg[i] = fg_old;
        } else {
            gfx_fill(px, py + 2, 2, c->ch - 4, c->def_fg);
        }
    }
    gfx_reset_clip();
    c->dirty = false;
}
