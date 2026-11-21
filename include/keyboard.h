#ifndef XTX_KEYBOARD_H
#define XTX_KEYBOARD_H

#include "types.h"

enum {
    KEY_ESC = 0x100, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_DELETE, KEY_HOME, KEY_END, KEY_PAGEUP, KEY_PAGEDOWN,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
    KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
};

typedef struct key_event {
    uint32_t ch;        /* unicode codepoint for printable keys, 0 otherwise */
    uint16_t code;      /* KEY_* or ASCII control code */
    uint8_t pressed;
    uint8_t shift, ctrl, alt, caps;
} key_event_t;

void keyboard_init(void);
bool keyboard_poll(key_event_t *ev);
int keyboard_layout(void);
void keyboard_set_layout(int layout); /* 0 = US, 1 = RU */

#endif
