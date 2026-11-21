#include "keyboard.h"
#include "idt.h"
#include "io.h"
#include "serial.h"

#define KBD_BUF 256

static volatile key_event_t g_queue[KBD_BUF];
static volatile int g_head, g_tail;

static bool g_shift, g_ctrl, g_alt, g_caps;
static bool g_ext;
static int g_layout; /* 0 = US, 1 = RU */

static const uint16_t us_norm[0x3A] = {
    [0x01] = 27, [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9',
    [0x0B] = '0', [0x0C] = '-', [0x0D] = '=', [0x0E] = 8, [0x0F] = 9,
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '[', [0x1B] = ']', [0x1C] = 10,
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l',
    [0x27] = ';', [0x28] = '\'', [0x29] = '`', [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x39] = ' ',
};

static const uint16_t us_shift[0x3A] = {
    [0x01] = 27, [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$',
    [0x06] = '%', [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0A] = '(',
    [0x0B] = ')', [0x0C] = '_', [0x0D] = '+', [0x0E] = 8, [0x0F] = 9,
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R', [0x14] = 'T',
    [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I', [0x18] = 'O', [0x19] = 'P',
    [0x1A] = '{', [0x1B] = '}', [0x1C] = 10,
    [0x1E] = 'A', [0x1F] = 'S', [0x20] = 'D', [0x21] = 'F', [0x22] = 'G',
    [0x23] = 'H', [0x24] = 'J', [0x25] = 'K', [0x26] = 'L',
    [0x27] = ':', [0x28] = '"', [0x29] = '~', [0x2B] = '|',
    [0x2C] = 'Z', [0x2D] = 'X', [0x2E] = 'C', [0x2F] = 'V', [0x30] = 'B',
    [0x31] = 'N', [0x32] = 'M', [0x33] = '<', [0x34] = '>', [0x35] = '?',
    [0x39] = ' ',
};

/* Russian ЙЦУКЕН layout, lowercase */
static const uint16_t ru_norm[0x3A] = {
    [0x01] = 27, [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9',
    [0x0B] = '0', [0x0C] = '-', [0x0D] = '=', [0x0E] = 8, [0x0F] = 9,
    [0x10] = 0x439, [0x11] = 0x446, [0x12] = 0x443, [0x13] = 0x43A, [0x14] = 0x435,
    [0x15] = 0x43D, [0x16] = 0x433, [0x17] = 0x448, [0x18] = 0x449, [0x19] = 0x437,
    [0x1A] = 0x445, [0x1B] = 0x44A, [0x1C] = 10,
    [0x1E] = 0x444, [0x1F] = 0x44B, [0x20] = 0x432, [0x21] = 0x430, [0x22] = 0x43F,
    [0x23] = 0x440, [0x24] = 0x43E, [0x25] = 0x43B, [0x26] = 0x434,
    [0x27] = 0x436, [0x28] = 0x44D, [0x29] = 0x451, [0x2B] = '\\',
    [0x2C] = 0x44F, [0x2D] = 0x447, [0x2E] = 0x441, [0x2F] = 0x43C, [0x30] = 0x438,
    [0x31] = 0x442, [0x32] = 0x44C, [0x33] = 0x431, [0x34] = 0x44E, [0x35] = '.',
    [0x39] = ' ',
};

static const uint16_t ru_shift[0x3A] = {
    [0x01] = 27, [0x02] = '!', [0x03] = '"', [0x04] = 0x2116, [0x05] = ';',
    [0x06] = '%', [0x07] = ':', [0x08] = '?', [0x09] = '*', [0x0A] = '(',
    [0x0B] = ')', [0x0C] = '_', [0x0D] = '+', [0x0E] = 8, [0x0F] = 9,
    [0x10] = 0x419, [0x11] = 0x426, [0x12] = 0x423, [0x13] = 0x41A, [0x14] = 0x415,
    [0x15] = 0x41D, [0x16] = 0x413, [0x17] = 0x428, [0x18] = 0x429, [0x19] = 0x417,
    [0x1A] = 0x425, [0x1B] = 0x42A, [0x1C] = 10,
    [0x1E] = 0x424, [0x1F] = 0x42B, [0x20] = 0x412, [0x21] = 0x410, [0x22] = 0x41F,
    [0x23] = 0x420, [0x24] = 0x41E, [0x25] = 0x41B, [0x26] = 0x414,
    [0x27] = 0x416, [0x28] = 0x42D, [0x29] = 0x401, [0x2B] = '/',
    [0x2C] = 0x42F, [0x2D] = 0x427, [0x2E] = 0x421, [0x2F] = 0x41C, [0x30] = 0x418,
    [0x31] = 0x422, [0x32] = 0x42C, [0x33] = 0x411, [0x34] = 0x42E, [0x35] = ',',
    [0x39] = ' ',
};

static bool is_letter(uint32_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0x430 && c <= 0x44F) || c == 0x451;
}

static uint32_t to_upper(uint32_t c)
{
    if (c >= 'a' && c <= 'z')
        return c - 0x20;
    if (c >= 0x430 && c <= 0x44F)
        return c - 0x20;
    if (c == 0x451)
        return 0x401;
    return c;
}

static void push_event(key_event_t ev)
{
    int next = (g_head + 1) % KBD_BUF;
    if (next == g_tail)
        return;
    g_queue[g_head] = ev;
    g_head = next;
}

static void emit_char(uint32_t ch)
{
    key_event_t ev;
    ev.ch = ch;
    ev.code = (ch < 0x100) ? (uint16_t)ch : 0;
    ev.pressed = 1;
    ev.shift = g_shift;
    ev.ctrl = g_ctrl;
    ev.alt = g_alt;
    ev.caps = g_caps;
    push_event(ev);
}

static void emit_special(uint16_t code)
{
    key_event_t ev;
    ev.ch = 0;
    ev.code = code;
    ev.pressed = 1;
    ev.shift = g_shift;
    ev.ctrl = g_ctrl;
    ev.alt = g_alt;
    ev.caps = g_caps;
    push_event(ev);
}

static void handle_extended(uint8_t code)
{
    switch (code) {
    case 0x48: emit_special(KEY_UP); break;
    case 0x50: emit_special(KEY_DOWN); break;
    case 0x4B: emit_special(KEY_LEFT); break;
    case 0x4D: emit_special(KEY_RIGHT); break;
    case 0x53: emit_special(KEY_DELETE); break;
    case 0x47: emit_special(KEY_HOME); break;
    case 0x4F: emit_special(KEY_END); break;
    case 0x49: emit_special(KEY_PAGEUP); break;
    case 0x51: emit_special(KEY_PAGEDOWN); break;
    default: break;
    }
}

static void keyboard_irq(registers_t *r)
{
    (void)r;
    uint8_t sc = inb(0x60);

    if (sc == 0xE0) {
        g_ext = true;
        return;
    }
    if (sc == 0xE1) {
        g_ext = false;
        return;
    }

    bool release = (sc & 0x80) != 0;
    uint8_t code = sc & 0x7F;

    if (g_ext) {
        g_ext = false;
        if (code == 0x1D)
            g_ctrl = !release;
        else if (code == 0x38)
            g_alt = !release;
        else if (!release)
            handle_extended(code);
        return;
    }

    if (code == 0x2A || code == 0x36) {
        g_shift = !release;
        return;
    }
    if (code == 0x1D) {
        g_ctrl = !release;
        return;
    }
    if (code == 0x38) {
        g_alt = !release;
        return;
    }
    if (release)
        return;

    if (code == 0x3A) {
        g_caps = !g_caps;
        return;
    }
    if (code == 0x39 && g_ctrl) {
        g_layout = !g_layout;
        return;
    }

    if (code >= 0x3A)
        return;

    const uint16_t *norm = g_layout ? ru_norm : us_norm;
    const uint16_t *shift = g_layout ? ru_shift : us_shift;
    uint32_t ch = g_shift ? shift[code] : norm[code];
    if (!ch)
        return;

    if (is_letter(ch) && (g_caps != g_shift))
        ch = to_upper(ch);
    emit_char(ch);
}

void keyboard_init(void)
{
    g_head = g_tail = 0;
    g_shift = g_ctrl = g_alt = g_caps = false;
    g_ext = false;
    g_layout = 0;
    while (inb(0x64) & 0x01)
        inb(0x60);
    outb(0x64, 0xAE);
    irq_install_handler(1, keyboard_irq);
}

bool keyboard_poll(key_event_t *ev)
{
    if (g_tail == g_head)
        return false;
    *ev = g_queue[g_tail];
    g_tail = (g_tail + 1) % KBD_BUF;
    return true;
}

int keyboard_layout(void) { return g_layout; }

void keyboard_set_layout(int layout)
{
    g_layout = layout ? 1 : 0;
}
