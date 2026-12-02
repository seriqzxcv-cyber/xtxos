#include "types.h"
#include "bootinfo.h"
#include "fb.h"
#include "serial.h"
#include "io.h"
#include "gfx.h"
#include "font.h"
#include "heap.h"
#include "gdt.h"
#include "idt.h"
#include "pic.h"
#include "pit.h"
#include "keyboard.h"
#include "mouse.h"
#include "rtc.h"
#include "console.h"
#include "shell.h"
#include "fs.h"
#include "pkg.h"
#include "user.h"
#include "cpuid.h"
#include "string.h"
#include "version.h"

void gui_run(boot_info_t *bi);

#define BACK_ADDR       0x01000000u
#define WALLPAPER_ADDR  0x01400000u
#define HEAP_ADDR       0x00200000u
#define HEAP_SIZE       0x00E00000u

static console_t g_con;
static shell_t g_shell;

static void log_tag(console_t *c, const char *tag, uint32_t color)
{
    console_puts(c, "[ ", C_DIM, 0);
    console_puts(c, tag, color, 0);
    console_puts(c, " ] ", C_DIM, 0);
}


typedef struct __attribute__((packed)) e820_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t acpi;
} e820_entry_t;

static uint32_t total_ram_mb(boot_info_t *bi)
{
    e820_entry_t *e = (e820_entry_t *)(uintptr_t)bi->e820_addr;
    uint32_t mb = 0;
    for (uint32_t i = 0; i < bi->e820_count; i++) {
        if (e[i].type == 1)
            mb += (uint32_t)(e[i].length >> 20);
    }
    return mb ? mb : 256;
}

static void post_text(int x, int y, const char *text, uint32_t color)
{
    gfx_text(&font_mono15, x, y, color, text);
}

/* ---------------------------------------------------------------- */
/* BIOS boot card: XTXOS wordmark + live loading wheel               */
/* ---------------------------------------------------------------- */

static int g_boot_spin_phase;
static int g_boot_card_x, g_boot_card_y, g_boot_card_w, g_boot_card_h;
static int g_boot_spin_cx, g_boot_spin_cy;

static void boot_card_spinner(void)
{
    gfx_fill(g_boot_spin_cx - 40, g_boot_spin_cy - 40, 80, 80, 0x0B1424);
    gfx_spinner(g_boot_spin_cx, g_boot_spin_cy, 30, g_boot_spin_phase, 0x2F6BFF);
}

static void boot_card_draw(void)
{
    int px = g_width - 390, py = 96, pw = 330, ph = 260;
    g_boot_card_x = px;
    g_boot_card_y = py;
    g_boot_card_w = pw;
    g_boot_card_h = ph;
    g_boot_spin_cx = px + pw / 2;
    g_boot_spin_cy = py + 190;

    gfx_round(px, py, pw, ph, 20, 0x0B1424);
    gfx_fill_a(px + 22, py, pw - 44, 1, 0xFFFFFF, 26);

    int mark = 64;
    int mx = px + (pw - mark) / 2, my = py + 24;
    gfx_round(mx, my, mark, mark, 16, 0x2F6BFF);
    gfx_round_a(mx, my, mark, mark / 2, 16, 0x5C8DFF, 160);
    for (int i = -2; i <= 2; i++) {
        gfx_line(mx + 16 + i, my + 16, mx + mark - 16 + i, my + mark - 16, 0xFFFFFF);
        gfx_line(mx + mark - 16 + i, my + 16, mx + 16 + i, my + mark - 16, 0xFFFFFF);
    }

    gfx_text_center(&font_ui22b, px + pw / 2, my + mark + 8, 0xE6EDF8, "XTXOS");
    gfx_text_center(&font_ui13, px + pw / 2, my + mark + 40, 0x8FA3C4, "0.4");
    gfx_text_center(&font_ui13, g_boot_spin_cx, g_boot_spin_cy + 40, 0x5F7090, "загрузка");
    boot_card_spinner();
}

static void boot_wait(uint32_t ms)
{
    uint32_t start = pit_uptime_ms();
    do {
        /* time-based so the wheel keeps a constant speed even when the
         * BIOS steps take different amounts of time */
        g_boot_spin_phase = (int)((pit_uptime_ms() / 45) % 12);
        boot_card_spinner();
        gfx_present_rect(g_boot_card_x, g_boot_card_y, g_boot_card_w, g_boot_card_h);
        pit_sleep_ms(ms > 24 ? 24 : ms);
    } while (pit_uptime_ms() - start < ms);
}

static void boot_post(boot_info_t *bi)
{
    gfx_set_text_aa(1);
    gfx_fill(0, 0, g_width, g_height, 0x02060A);

    /* top firmware bar */
    gfx_fill(0, 0, g_width, 34, 0x101A2A);
    gfx_fill(0, 34, g_width, 1, 0x2A3A52);
    gfx_text(&font_ui15b, 24, 8, 0xE6EDF8, "XTXOS Firmware 0.4  ·  POST");
    gfx_text_right(&font_ui13, g_width - 24, 10, 0x8FA3C4, "DEL — Setup    F12 — Boot Menu");

    /* bottom status bar */
    gfx_fill(0, g_height - 34, g_width, 34, 0x101A2A);
    gfx_fill(0, g_height - 35, g_width, 1, 0x2A3A52);
    gfx_text(&font_ui13, 24, g_height - 24, 0x8FA3C4, "XTXOS BIOS v0.4.0  ·  (C) 2026 XTX Lab");
    gfx_text_right(&font_ui13, g_width - 24, g_height - 24, 0x5F7090, "Booting from ATA HDD");

    boot_card_draw();
    gfx_present();

    int x = 60, y = 64;
    char line[200];
    char brand[64] = "";
    cpu_brand(brand, sizeof(brand));
    if (!brand[0])
        strcpy(brand, "XTX Virtual CPU");

    post_text(x, y, "XTXOS BIOS v0.4.0  32-bit x86", 0xD8E2EE);
    y += 26;
    ksnprintf(line, sizeof(line), "CPU: %s", brand);
    post_text(x, y, line, 0xBFD0E4);
    gfx_present();
    boot_wait(90);
    y += 24;
    post_text(x, y, "Memory Test:", 0xD8E2EE);
    uint32_t ram = total_ram_mb(bi);
    uint32_t kb_total = ram * 1024;
    for (uint32_t kb = 0; kb <= kb_total; kb += 8192) {
        ksnprintf(line, sizeof(line), "Memory Test: %u KB", kb);
        gfx_fill(x, y, 420, 22, 0x02060A);
        post_text(x, y, line, 0x7EE787);
        gfx_present();
        boot_wait(8);
    }
    gfx_fill(x, y, 480, 22, 0x02060A);
    ksnprintf(line, sizeof(line), "Memory Test: %u KB  OK", kb_total);
    post_text(x, y, line, 0x7EE787);
    gfx_present();
    boot_wait(120);
    y += 26;

    ksnprintf(line, sizeof(line), "VBE: %ux%ux%u  LFB 0x%x", bi->width, bi->height,
              bi->bpp, bi->fb_addr);
    post_text(x, y, line, 0xBFD0E4); gfx_present(); boot_wait(80);
    y += 24;
    post_text(x, y, "PS/2 keyboard ................ OK", 0xBFD0E4);
    gfx_present(); boot_wait(70);
    y += 22;
    post_text(x, y, "PS/2 mouse ................... OK", 0xBFD0E4);
    gfx_present(); boot_wait(70);
    y += 22;
    post_text(x, y, "RTC / PIT 1000 Hz ............ OK", 0xBFD0E4);
    gfx_present(); boot_wait(70);
    y += 26;
    post_text(x, y, "Boot device: ATA HDD, 8 MB raw image", 0x8FA3C4);
    gfx_present(); boot_wait(80);
    y += 24;
    post_text(x, y, "Loading XTXOS kernel ", 0xD8E2EE);
    for (int i = 0; i < 12; i++) {
        post_text(x + 220 + i * 9, y, ".", 0x7EE787);
        gfx_present();
        boot_wait(25);
    }
    post_text(x + 330, y, " OK", 0x7EE787);
    y += 30;
    post_text(x, y, "Starting XTXOS 0.4 ...", 0xF2CC60);
    gfx_fill(x + 340, y - 2, 10, 20, 0x02060A);
    for (int i = 0; i < 3; i++) {
        gfx_fill(x + 340, y + 2, 9, 14, 0xE6EDF8);
        gfx_present();
        boot_wait(220);
        gfx_fill(x + 340, y + 2, 9, 14, 0x02060A);
        gfx_present();
        boot_wait(160);
    }
}

static void boot_splash(boot_info_t *bi)
{
    uint32_t accent = 0x2F6BFF;
    int cx = g_width / 2;

    gfx_set_text_aa(1);
    gfx_vgrad(0, 0, g_width, g_height, 0x060A14, 0x101A2E);
    gfx_circle_a(cx - 260, 200, 240, 0x1E4FA8, 45);
    gfx_circle_a(cx + 280, 340, 260, 0x6B3FA8, 35);

    int mark = 92;
    int mx = cx - mark / 2, my = 150;
    gfx_round(mx, my, mark, mark, 22, 0x2F6BFF);
    gfx_round_a(mx, my, mark, mark / 2, 22, 0x5C8DFF, 160);
    for (int i = -2; i <= 2; i++) {
        gfx_line(mx + 22 + i, my + 22, mx + mark - 22 + i, my + mark - 22, 0xFFFFFF);
        gfx_line(mx + mark - 22 + i, my + 22, mx + 22 + i, my + mark - 22, 0xFFFFFF);
    }

    gfx_text_center(&font_ui22b, cx, my + mark + 26, 0xF2F5FA, "XTXOS");
    gfx_text_center(&font_ui13, cx, my + mark + 62, 0x8FA3C4, "0.4  ·  32-bit x86  ·  no libc");
    char hw[96];
    ksnprintf(hw, sizeof(hw), "%ux%u · VBE 0x%x · %u MB RAM", bi->width, bi->height,
              bi->vbe_mode, total_ram_mb(bi));
    gfx_text_center(&font_ui13, cx, my + mark + 84, 0x5F7090, hw);

    int panel_x = cx - 300, panel_y = 470, panel_w = 600, panel_h = 210;
    gfx_round(panel_x, panel_y, panel_w, panel_h, 20, 0x0D1524);
    gfx_round(panel_x, panel_y, panel_w, panel_h, 20, 0x0D1524);
    gfx_fill_a(panel_x + 24, panel_y, panel_w - 48, 1, 0xFFFFFF, 25);

    for (int pct = 0; pct <= 100; pct += 2) {
        gfx_fill(panel_x + 2, panel_y + 2, panel_w - 4, panel_h - 4, 0x0D1524);
        int phase = pct / 4;
        gfx_spinner(cx, panel_y + 58, 34, phase, accent);

        int bx = cx - 210, by = panel_y + 116, bw = 420, bh = 8;
        gfx_round(bx, by, bw, bh, 4, 0x1B2740);
        int fill = bw * pct / 100;
        if (fill > 4)
            gfx_round(bx, by, fill, bh, 4, accent);
        gfx_text_center(&font_ui13, cx, panel_y + 138, 0x8FA3C4, "загрузка XTXOS");
        char pbuf[32];
        ksnprintf(pbuf, sizeof(pbuf), "%d%%", pct);
        gfx_text_center(&font_ui15b, cx, panel_y + 162, 0xF2F5FA, pbuf);
        const char *status = "проверка памяти";
        if (pct > 25) status = "инициализация драйверов";
        if (pct > 55) status = "графическая подсистема";
        if (pct > 80) status = "запуск оболочки";
        if (pct >= 100) status = "готово";
        gfx_text_center(&font_ui13, cx, panel_y + 184, 0x5F7090, status);
        gfx_present();
        pit_sleep_ms(16);
    }
    pit_sleep_ms(320);
}

static void draw_header(void)
{
    /* background */
    gfx_vgrad(0, 0, g_width, g_height, 0x0A1020, 0x121B2E);

    /* logo mark */
    gfx_round(48, 40, 46, 46, 12, 0x2F6BFF);
    gfx_round(48, 40, 46, 23, 12, 0x4C86FF);
    gfx_text_center(&font_ui22b, 71, 48, 0xFFFFFF, "X");

    gfx_text(&font_ui22b, 110, 46, 0xF2F5FA, "XTXOS");
    gfx_text(&font_ui13, 112, 78, 0x8FA3C4, "kernel console  ·  v0.4");

    char info[96];
    ksnprintf(info, sizeof(info), "%ux%u  ·  32-bit x86  ·  no libc", g_width, g_height);
    gfx_text_right(&font_ui13, g_width - 48, 52, 0x7D8FAD, info);
    char build[48];
    ksnprintf(build, sizeof(build), "build %s", XTX_BUILD_DATE);
    gfx_text_right(&font_ui13, g_width - 48, 74, 0x5F7090, build);

    /* accent line */
    for (int x = 0; x < g_width; x++) {
        int t = x * 255 / g_width;
        int r = 47 + (110 - 47) * t / 255;
        int g = 107 + (60 - 107) * t / 255;
        int b = 255 + (200 - 255) * t / 255;
        gfx_fill(x, 118, 1, 3, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
    }

    /* console panel */
    gfx_round(26, 138, g_width - 52, g_height - 176, 16, 0x0B1120);
    gfx_round(26, 138, g_width - 52, 1, 1, 0x1B2942);

    gfx_text(&font_ui13, 48, g_height - 32, 0x5E7190, "PS/2  ·  VBE LFB  ·  PIT 1000 Hz");
    gfx_text_right(&font_ui13, g_width - 48, g_height - 32, 0x5E7190,
                   "Ctrl+Space — раскладка  ·  gui — рабочий стол");
}

static void boot_banner(console_t *c, boot_info_t *bi)
{
    console_puts(c, "\n", 0, 0);
    console_puts(c, "  XTXOS 0.4", 0xF2F5FA, 0);
    console_puts(c, "  —  ядро загружено, консоль готова\n\n", 0x7D8FAD, 0);

    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Загрузчик: stage1 → stage2, A20, VBE %ux%ux%u\n",
                   bi->width, bi->height, bi->bpp);
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Ядро: защищённый режим, GDT, IDT, 256 векторов\n");
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Таймер: PIT 1000 Гц, PIC переведён на 0x20/0x28\n");
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Ввод: PS/2 клавиатура (US/RU), мышь, CMOS RTC\n");
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Память: %u записей E820, куча %u КБ\n",
                   bi->e820_count, heap_size() / 1024);
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Шрифты: Adwaita Sans/Mono, кириллица, 4bpp AA\n");
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Буферы: back + wallpaper %ux%ux32\n", g_width, g_height);
    log_tag(c, "OK", C_GREEN);
    console_printf(c, C_FG, 0, "Файловая система: RAM-дерево /home/user\n\n");

    console_puts(c, "  Введите ", C_DIM, 0);
    console_puts(c, "help", C_GREEN, 0);
    console_puts(c, " для списка команд, ", C_DIM, 0);
    console_puts(c, "gui", C_GREEN, 0);
    console_puts(c, " — графическая оболочка.\n\n", C_DIM, 0);
}

void kmain(boot_info_t *bi)
{
    serial_init();
    serial_puts("\nXTXOS kernel 0.4\n");
    serial_printf("bootinfo: magic=%x fb=%x %ux%u pitch=%u bpp=%u mode=%x ksect=%u e820=%u@%x\n",
                  bi->magic, bi->fb_addr, bi->width, bi->height, bi->pitch,
                  bi->bpp, bi->vbe_mode, bi->kernel_sectors, bi->e820_count,
                  bi->e820_addr);

    if (bi->magic != BOOTINFO_MAGIC || bi->bpp != 32) {
        serial_puts("fatal: bad boot info\n");
        for (;;)
            hlt();
    }

    fb_init(bi);
    heap_init(HEAP_ADDR, HEAP_SIZE);
    gfx_init((int)bi->width, (int)bi->height, (uint32_t *)(uintptr_t)BACK_ADDR,
             (uint32_t *)(uintptr_t)WALLPAPER_ADDR);

    gdt_init();
    idt_init();
    pic_remap();
    pit_init(1000);
    keyboard_init();
    mouse_init();
    fs_init();
    user_init();
    pkg_init();

    sti();
    boot_post(bi);
    boot_splash(bi);

    draw_header();
    console_init(&g_con, 48, 160, g_width - 96, g_height - 216, C_FG, C_BG);
    boot_banner(&g_con, bi);
    console_render(&g_con);
    gfx_present();

    shell_init(&g_shell, &g_con, bi);
    console_render(&g_con);
    gfx_present();

    uint32_t last_blink = (pit_uptime_ms() / 530) & 1;
    for (;;) {
        bool did = false;
        key_event_t ev;
        while (keyboard_poll(&ev)) {
            shell_key(&g_shell, &ev);
            did = true;
        }

        if (g_shell.gui_request) {
            g_shell.gui_request = false;
            gui_run(bi);
            gfx_set_text_aa(1);
            draw_header();
            console_render(&g_con);
            gfx_present();
            shell_prompt(&g_shell);
            did = true;
        }

        uint32_t blink = (pit_uptime_ms() / 530) & 1;
        if (did || blink != last_blink || g_con.dirty) {
            console_render(&g_con);
            gfx_present();
            last_blink = blink;
        }

        hlt();
    }
}
