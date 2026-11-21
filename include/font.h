#ifndef XTX_FONT_H
#define XTX_FONT_H

#include "types.h"

typedef struct glyph {
    uint8_t w, h;      /* bitmap size */
    uint8_t adv;       /* advance in pixels */
    int8_t bx, by;     /* bitmap offset from pen / line top */
} glyph_t;

typedef struct font {
    uint8_t cell_w, cell_h;
    uint8_t ascent;
    uint16_t count;
    const glyph_t *glyphs;
    const uint16_t *cps;
    const uint8_t *pixels; /* 4bpp, cell_w*cell_h per glyph */
} font_t;

extern const font_t font_ui13;
extern const font_t font_ui15;
extern const font_t font_ui15b;
extern const font_t font_ui22b;
extern const font_t font_mono15;
extern const font_t font_retro13;
extern const font_t font_retro15;
extern const font_t font_retro15b;

#endif
