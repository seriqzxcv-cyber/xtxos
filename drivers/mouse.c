#include "mouse.h"
#include "idt.h"
#include "io.h"
#include "pit.h"

mouse_state_t g_mouse;

static uint8_t g_packet[3];
static int g_index;
static int g_acc_dx, g_acc_dy;
static uint8_t g_buttons;
static uint8_t g_last_buttons;
static uint32_t g_last_click_ms;
static int g_last_click_x, g_last_click_y;

static void mouse_wait_write(void)
{
    for (int i = 0; i < 100000; i++)
        if (!(inb(0x64) & 0x02))
            return;
}

static void mouse_wait_read(void)
{
    for (int i = 0; i < 100000; i++)
        if (inb(0x64) & 0x01)
            return;
}

static void mouse_write(uint8_t v)
{
    mouse_wait_write();
    outb(0x64, 0xD4);
    mouse_wait_write();
    outb(0x60, v);
    mouse_wait_read();
    inb(0x60);
}

static void mouse_irq(registers_t *r)
{
    (void)r;
    uint8_t b = inb(0x60);
    if (g_index == 0) {
        if (b == 0xFA || b == 0xAA || b == 0xFC || b == 0xFE)
            return; /* late ACK / self-test / error bytes */
        if (!(b & 0x08))
            return;
    }
    g_packet[g_index++] = b;
    if (g_index < 3)
        return;
    g_index = 0;

    int dx = (int8_t)g_packet[1];
    int dy = (int8_t)g_packet[2];
    g_buttons = g_packet[0] & 0x07;
    g_acc_dx += dx;
    g_acc_dy -= dy;
}

void mouse_init(void)
{
    g_index = 0;
    g_acc_dx = g_acc_dy = 0;
    g_buttons = 0;
    g_mouse.x = 640;
    g_mouse.y = 400;
    g_mouse.left = g_mouse.right = g_mouse.middle = false;
    g_mouse.moved = false;
    g_mouse.clicked = g_mouse.released = g_mouse.double_click = false;

    mouse_wait_write();
    outb(0x64, 0xA8);
    mouse_wait_write();
    outb(0x64, 0x20);
    mouse_wait_read();
    uint8_t status = inb(0x60);
    status |= 0x02;
    status &= (uint8_t)~0x20;
    mouse_wait_write();
    outb(0x64, 0x60);
    mouse_wait_write();
    outb(0x60, status);

    mouse_write(0xF6);
    mouse_write(0xF4);
    for (int i = 0; i < 32 && (inb(0x64) & 0x01); i++)
        inb(0x60);

    irq_install_handler(12, mouse_irq);
}

void mouse_poll(void)
{
    g_mouse.moved = false;
    g_mouse.clicked = false;
    g_mouse.released = false;
    g_mouse.double_click = false;

    if (g_acc_dx || g_acc_dy) {
        int dx = g_acc_dx;
        int dy = g_acc_dy;
        g_acc_dx = g_acc_dy = 0;
        g_mouse.x += dx;
        g_mouse.y += dy;
        if (g_mouse.x < 0) g_mouse.x = 0;
        if (g_mouse.y < 0) g_mouse.y = 0;
        if (g_mouse.x > 1279) g_mouse.x = 1279;
        if (g_mouse.y > 799) g_mouse.y = 799;
        g_mouse.moved = true;
    }

    bool left = (g_buttons & 1) != 0;
    bool right = (g_buttons & 2) != 0;
    bool middle = (g_buttons & 4) != 0;
    if (left != g_mouse.left) {
        if (left) {
            g_mouse.clicked = true;
            uint32_t now = pit_uptime_ms();
            int dx = g_mouse.x - g_last_click_x;
            int dy = g_mouse.y - g_last_click_y;
            if (now - g_last_click_ms < 400 && dx * dx + dy * dy < 100)
                g_mouse.double_click = true;
            g_last_click_ms = now;
            g_last_click_x = g_mouse.x;
            g_last_click_y = g_mouse.y;
        } else {
            g_mouse.released = true;
        }
    }
    g_mouse.left = left;
    g_mouse.right = right;
    g_mouse.middle = middle;
    g_last_buttons = g_buttons;
}
