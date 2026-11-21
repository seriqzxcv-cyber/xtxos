#ifndef XTX_GFX_H
#define XTX_GFX_H

#include "types.h"
#include "font.h"

#define XTX_MAX_W 1280
#define XTX_MAX_H 800

extern uint32_t *g_back;
extern int g_width, g_height;
extern uint32_t *g_wallpaper;

void gfx_init(int width, int height, uint32_t *back, uint32_t *wallpaper);
void gfx_present(void);
void gfx_present_rect(int x, int y, int w, int h);

void gfx_clear(uint32_t color);
void gfx_set_clip(int x0, int y0, int x1, int y1);
void gfx_reset_clip(void);
void gfx_set_text_aa(int on);

uint32_t gfx_blend(uint32_t dst, uint32_t src, uint8_t a);
void gfx_pixel(int x, int y, uint32_t color);
void gfx_pixel_a(int x, int y, uint32_t color, uint8_t a);
void gfx_fill(int x, int y, int w, int h, uint32_t color);
void gfx_fill_a(int x, int y, int w, int h, uint32_t color, uint8_t a);
void gfx_round(int x, int y, int w, int h, int r, uint32_t color);
void gfx_round_a(int x, int y, int w, int h, int r, uint32_t color, uint8_t a);
void gfx_shadow(int x, int y, int w, int h, int r, int alpha);
void gfx_vgrad(int x, int y, int w, int h, uint32_t top, uint32_t bottom);
void gfx_line(int x0, int y0, int x1, int y1, uint32_t color);
void gfx_circle(int cx, int cy, int r, uint32_t color);
void gfx_circle_a(int cx, int cy, int r, uint32_t color, uint8_t a);
void gfx_spinner(int cx, int cy, int radius, int phase, uint32_t color);
void gfx_bevel(int x, int y, int w, int h, int raised);
void gfx_outline(int x, int y, int w, int h, uint32_t color);

int gfx_text(const font_t *f, int x, int y, uint32_t color, const char *s);
int gfx_text_a(const font_t *f, int x, int y, uint32_t color, uint8_t a, const char *s);
int gfx_text_w(const font_t *f, const char *s);
void gfx_text_right(const font_t *f, int right, int y, uint32_t color, const char *s);
void gfx_text_center(const font_t *f, int cx, int y, uint32_t color, const char *s);
int gfx_char(const font_t *f, int x, int y, uint32_t color, uint32_t cp, uint8_t a);
int gfx_char_w(const font_t *f, uint32_t cp);

uint32_t utf8_decode(const char **s);
int utf8_encode(uint32_t cp, char *out);

#endif
