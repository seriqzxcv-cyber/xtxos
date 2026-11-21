#ifndef XTX_MOUSE_H
#define XTX_MOUSE_H

#include "types.h"

typedef struct mouse_state {
    int x, y;
    int dx, dy;
    bool left, right, middle;
    bool moved;
    bool clicked;      /* left press this frame */
    bool released;
    bool double_click;
} mouse_state_t;

extern mouse_state_t g_mouse;

void mouse_init(void);
void mouse_poll(void);

#endif
