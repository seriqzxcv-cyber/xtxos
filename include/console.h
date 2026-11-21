#ifndef XTX_CONSOLE_H
#define XTX_CONSOLE_H

#include "types.h"
#include "font.h"

#define C_BG      0x0D1220
#define C_PANEL   0x131A2A
#define C_FG      0xD8E2EE
#define C_DIM     0x8A96A8
#define C_GREEN   0x7EE787
#define C_CYAN    0x79D7FF
#define C_BLUE    0x6EA8FF
#define C_YELLOW  0xF2CC60
#define C_RED     0xFF6B6B
#define C_MAGENTA 0xD2A8FF
#define C_ORANGE  0xFFB86C

typedef struct console {
    int x, y, w, h;
    int cols, rows;
    int cw, ch;
    uint32_t *cps;
    uint32_t *fg;
    uint32_t *bg;
    uint32_t def_fg, def_bg;
    int cx, cy;
    const font_t *font;
    bool cursor;
    bool dirty;
} console_t;

void console_init(console_t *c, int x, int y, int w, int h,
                  uint32_t fg, uint32_t bg);
void console_clear(console_t *c);
void console_putc(console_t *c, uint32_t cp, uint32_t fg, uint32_t bg);
void console_puts(console_t *c, const char *s, uint32_t fg, uint32_t bg);
void console_printf(console_t *c, uint32_t fg, uint32_t bg, const char *fmt, ...);
void console_render(console_t *c);
void console_newline(console_t *c);
void console_cursor(console_t *c, bool on);
void console_set_pos(console_t *c, int cx, int cy);
void console_erase_to_eol(console_t *c);

#endif
