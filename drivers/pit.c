#include "pit.h"
#include "idt.h"
#include "io.h"

#define PIT_FREQ 1193182u

static volatile uint32_t g_ticks;
static uint32_t g_hz = 1000;

static void pit_irq(registers_t *r)
{
    (void)r;
    g_ticks++;
}

void pit_init(uint32_t hz)
{
    g_hz = hz ? hz : 1000;
    uint32_t div = PIT_FREQ / g_hz;
    if (div > 65535)
        div = 65535;
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(div & 0xFF));
    outb(0x40, (uint8_t)((div >> 8) & 0xFF));
    g_ticks = 0;
    irq_install_handler(0, pit_irq);
}

uint32_t pit_ticks(void)
{
    return g_ticks;
}

uint32_t pit_uptime_ms(void)
{
    if (g_hz >= 1000)
        return g_ticks / (g_hz / 1000);
    return g_ticks * (1000 / g_hz);
}

void pit_sleep_ms(uint32_t ms)
{
    uint32_t target = pit_uptime_ms() + ms;
    while (pit_uptime_ms() < target)
        hlt();
}
