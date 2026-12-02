#include "ui.h"
#include "gfx.h"
#include "font.h"
#include "string.h"

const char *ui_app_name(int app)
{
    switch (app) {
    case APP_FILES: return "Файлы";
    case APP_TERM: return "Терминал";
    case APP_CALC: return "Калькулятор";
    case APP_SETTINGS: return "Настройки";
    case APP_ABOUT: return "Об этом компьютере";
    case APP_PKG: return "Пакеты";
    case APP_BROWSER: return "Firefox";
    case APP_EDITOR: return "Текстовый редактор";
    case APP_CALENDAR: return "Календарь";
    case APP_UPDATE: return "Центр обновлений";
    case APP_TASKS: return "Задачи";
    case APP_NOTES: return "Заметки";
    case APP_SNAKE: return "Змея";
    case APP_HELP: return "Справка";
    case APP_RES: return "Ресурсы системы";
    case APP_TRASH: return "Корзина";
    default: return "Приложения";
    }
}

static void icon_base(int x, int y, int s, int radius, uint32_t top, uint32_t bot)
{
    gfx_round(x, y, s, s, radius, bot);
    gfx_round_a(x, y, s, s * 58 / 100, radius, top, 150);
    gfx_round_a(x + s / 14, y + s / 20, s - s / 7, s / 4, radius / 2, 0xFFFFFF, 40);
}

static void draw_folder(int cx, int cy, int s)
{
    int w = s * 74 / 100, h = s * 52 / 100;
    int x = cx - w / 2, y = cy - h / 2 + s / 10;
    gfx_round(x, y - s * 12 / 100, w * 45 / 100, s * 20 / 100, s / 12, 0xFFC64D);
    gfx_round(x, y, w, h, s / 10, 0xFFD65C);
    gfx_round(x + w / 12, y + h / 7, w - w / 6, h - h / 7 - 2, s / 14, 0xFFE58A);
    gfx_fill_a(x + w / 12, y + h / 7 + 4, w - w / 6, 3, 0xFFFFFF, 90);
}

static void draw_terminal_icon(int cx, int cy, int s)
{
    int w = s * 78 / 100, h = s * 64 / 100;
    int x = cx - w / 2, y = cy - h / 2;
    gfx_round(x, y, w, h, s / 8, 0x17181D);
    gfx_round(x, y, w, h * 20 / 100, s / 8, 0x2C2E36);
    gfx_fill(x + 6, y + h * 20 / 100 - 1, w - 12, 2, 0x0B0C10);
    int dot = MAX(3, s / 14);
    gfx_circle(x + dot + 5, y + h / 10, dot / 2 + 1, 0xFF5F57);
    gfx_circle(x + dot * 3 + 8, y + h / 10, dot / 2 + 1, 0xFEBC2E);
    gfx_circle(x + dot * 5 + 11, y + h / 10, dot / 2 + 1, 0x28C840);
    int fs = s * 32 / 100;
    if (fs < 10) fs = 10;
    gfx_text(&font_mono15, x + w / 8, y + h * 42 / 100, 0x7EE787, ">_");
}

static void draw_calc_icon(int cx, int cy, int s)
{
    int w = s * 68 / 100, h = s * 78 / 100;
    int x = cx - w / 2, y = cy - h / 2;
    gfx_round(x, y, w, h, s / 8, 0x2B2B31);
    gfx_round(x + w / 10, y + h / 10, w - w / 5, h / 4, s / 14, 0xE8F0D8);
    int d = MAX(2, s / 12);
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) {
            int bx = x + w / 8 + col * (w - w / 4) / 3;
            int by = y + h / 2 + row * (h / 3) / 2;
            gfx_circle(bx + d, by + d, d / 2 + 1, col == 2 ? 0xFF9F0A : 0x8E8E96);
        }
    }
}

static void draw_settings_icon(int cx, int cy, int s)
{
    int r = s * 28 / 100;
    int outer = s * 40 / 100;
    gfx_circle(cx, cy, outer, 0xE6E7EB);
    for (int i = 0; i < 8; i++) {
        static const int dx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
        static const int dy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
        int tx = cx + dx[i] * outer * 3 / 2;
        int ty = cy + dy[i] * outer * 3 / 2;
        gfx_circle(tx, ty, s / 9, 0xE6E7EB);
    }
    gfx_circle(cx, cy, outer, 0xE6E7EB);
    gfx_circle(cx, cy, r, 0x8E8E96);
}

static void draw_about_icon(int cx, int cy, int s)
{
    int w = s * 74 / 100;
    int x = cx - w / 2, y = cy - w / 2;
    gfx_round(x, y, w, w, s / 8, 0xF7F8FC);
    gfx_round_a(x + 4, y + 4, w - 8, w / 2, s / 10, 0xFFFFFF, 120);
    gfx_text_center(UI_F22B, cx, cy - s * 20 / 100, g_accent_color, "X");
    gfx_text_center(UI_F13, cx, cy + s * 18 / 100, 0x8E8E96, "XTXOS");
}

static void draw_launchpad(int cx, int cy, int s)
{
    int w = s * 76 / 100;
    int x = cx - w / 2, y = cy - w / 2;
    gfx_round(x, y, w, w, s / 7, 0xE9EAF0);
    int d = MAX(3, s / 12);
    int gap = (w - d * 3) / 4;
    static const uint32_t cols[9] = {
        0xFF5F57, 0xFEBC2E, 0x28C840, 0x0A84FF, 0xBF5AF2,
        0xFF9F0A, 0x30D158, 0x64D2FF, 0xFF375F,
    };
    for (int i = 0; i < 9; i++) {
        int gx = x + gap + (i % 3) * (d + gap);
        int gy = y + gap + (i / 3) * (d + gap);
        gfx_circle(gx + d / 2, gy + d / 2, d / 2, cols[i]);
    }
}

static void draw_trash(int cx, int cy, int s)
{
    int w = s * 52 / 100, h = s * 58 / 100;
    int x = cx - w / 2, y = cy - h / 2 + s / 12;
    gfx_round(x, y, w, h, s / 9, 0xD7D9E0);
    gfx_round(x - w / 8, y - s / 16, w + w / 4, s / 10, s / 20, 0xC3C6CF);
    gfx_fill(x + w / 2 - s / 20, y - s / 8, s / 10, s / 12, 0xC3C6CF);
    for (int i = 1; i <= 2; i++)
        gfx_fill(x + w * i / 3 - 2, y + h / 5, 3, h / 2, 0xAEB1BB);
}

static void draw_computer(int cx, int cy, int s)
{
    int w = s * 76 / 100, h = s * 52 / 100;
    int x = cx - w / 2, y = cy - h / 2 - s / 14;
    gfx_round(x, y, w, h, s / 12, 0x2E3039);
    gfx_round(x + w / 12, y + h / 10, w - w / 6, h - h / 4, s / 20, 0x5FB4FF);
    gfx_fill(x + w / 3, y + h + s / 24, w / 3, s / 16, 0x9EA1AB);
    gfx_round(x + w / 4, y + h + s / 24 + s / 16, w / 2, s / 14, s / 20, 0xC6C9D2);
}


static void draw_pkg_box(int cx, int cy, int s);
static void draw_browser_globe(int cx, int cy, int s);

static void retro_frame(int x, int y, int s, uint32_t face)
{
    gfx_fill(x, y, s, s, 0x000000);
    gfx_fill(x + 2, y + 2, s - 4, s - 4, face);
    gfx_fill(x + 2, y + 2, s - 4, 2, 0xFFFFFF);
    gfx_fill(x + 2, y + 2, 2, s - 4, 0xFFFFFF);
    gfx_fill(x + 2, y + s - 4, s - 4, 2, 0x808080);
    gfx_fill(x + s - 4, y + 2, 2, s - 4, 0x808080);
}

static void ui_icon_retro(int app, int x, int y, int s)
{
    int cx = x + s / 2, cy = y + s / 2;
    switch (app) {
    case APP_FILES:
        gfx_fill(x + 2, y + s / 4, s - 4, s * 3 / 4 - 2, 0x000000);
        gfx_fill(x + 3, y + s / 4 + 1, s - 6, s * 3 / 4 - 4, 0xFFD65C);
        gfx_fill(x + 2, y + s / 6, s / 2, s / 4, 0x000000);
        gfx_fill(x + 3, y + s / 6 + 1, s / 2 - 2, s / 4 - 2, 0xFFD65C);
        gfx_fill(x + 3, y + s / 4 + 2, s - 6, 2, 0xFFF2B0);
        gfx_fill(x + 3, y + s / 4 + 4, s - 6, 1, 0xE0A800);
        break;
    case APP_TERM:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 4, y + 4, s - 8, s - 8, 0x000000);
        gfx_fill(x + 4, y + 4, s - 8, 1, 0x404040);
        gfx_line(x + 7, y + s / 2 - 4, x + 10, y + s / 2, 0x30FF30);
        gfx_line(x + 10, y + s / 2, x + 7, y + s / 2 + 4, 0x30FF30);
        gfx_fill(x + 13, y + s / 2 + 4, 4, 1, 0x30FF30);
        break;
    case APP_CALC:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 5, y + 5, s - 10, s / 4, 0xFFFFFF);
        gfx_fill(x + 5, y + 5, s - 10, 1, 0x000000);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) {
                int bx = x + 5 + c * (s - 10) / 3;
                int by = y + s / 2 + r * (s / 3) / 3;
                gfx_fill(bx, by, (s - 12) / 3, (s / 3) / 3 - 1, 0x808080);
                gfx_fill(bx, by, (s - 12) / 3, 1, 0xFFFFFF);
            }
        break;
    case APP_SETTINGS:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 4, y + 4, s - 8, s / 5, 0x000080);
        for (int i = 0; i < 2; i++) {
            int sy = y + s / 2 + i * s / 5;
            gfx_fill(x + 5, sy, s - 10, 2, 0x808080);
            gfx_fill(x + 7 + i * s / 4, sy - 2, 5, 6, 0x000000);
        }
        break;
    case APP_ABOUT:
        retro_frame(x, y, s, 0x0040A0);
        gfx_text_center(UI_F15B, cx, cy - UI_F15B->cell_h / 2, 0xFFFFFF, "i");
        break;
    case APP_PKG:
        draw_pkg_box(cx, cy, s);
        break;
    case APP_BROWSER:
        gfx_circle(cx, cy, s * 3 / 10, 0x000000);
        gfx_circle(cx, cy, s * 3 / 10 - 2, 0xFF7A18);
        gfx_line(cx - s * 3 / 10 + 3, cy, cx + s * 3 / 10 - 3, cy, 0x000000);
        gfx_line(cx, cy - s * 3 / 10 + 3, cx, cy + s * 3 / 10 - 3, 0x000000);
        break;
    case 91:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 5, y + 5, s - 10, s / 2, 0x000000);
        gfx_fill(x + 6, y + 6, s - 12, s / 2 - 2, 0x000080);
        gfx_fill(x + 6, y + 6, s - 12, 2, 0x5A9BD5);
        gfx_fill(cx - s / 8, y + s * 3 / 4, s / 4, s / 8, 0x808080);
        break;
    case APP_EDITOR:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 5, y + 5, s - 10, s - 10, 0xFFFFFF);
        for (int i = 0; i < 4; i++)
            gfx_fill(x + 8, y + 9 + i * 7, s - 16, 1, 0x808080);
        gfx_line(cx - 3, cy + 6, cx + 5, cy - 4, 0x000080);
        break;
    case APP_CALENDAR:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 4, y + 4, s - 8, s / 5, 0x000080);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                gfx_fill(x + 7 + c * (s - 14) / 3, y + s / 3 + r * s / 6, 3, 3, 0x000000);
        break;
    case APP_UPDATE:
        retro_frame(x, y, s, 0x000080);
        gfx_circle(cx, cy, s * 3 / 10, 0x000080);
        gfx_text_center(UI_F15B, cx, cy - UI_F15B->cell_h / 2, 0xFFFFFF, "!");
        break;
    case APP_TASKS:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 5, y + 5, s - 10, s - 10, 0xFFFFFF);
        for (int i = 0; i < 3; i++) {
            int ly = y + 9 + i * s / 5;
            gfx_fill(x + 8, ly, 5, 5, i == 1 ? 0x000080 : 0x808080);
            gfx_fill(x + 16, ly + 2, s - 26, 1, 0x808080);
        }
        break;
    case APP_NOTES:
        retro_frame(x, y, s, 0xC0C0C0);
        gfx_fill(x + 5, y + 5, s - 10, s - 10, 0xFFFFCC);
        for (int i = 0; i < 3; i++)
            gfx_fill(x + 9, y + 11 + i * s / 5, s - 18, 1, 0x808080);
        gfx_fill(x + 5, y + 5, 5, s - 10, 0x000080);
        break;
    case APP_SNAKE:
        retro_frame(x, y, s, 0x000080);
        gfx_fill(x + 5, y + 5, s - 10, s - 10, 0x000000);
        gfx_fill(x + s / 4, y + s / 2, s / 5, s / 9, 0x00FF00);
        gfx_fill(x + s / 2, y + s / 2, s / 5, s / 9, 0x00FF00);
        gfx_fill(x + s * 3 / 4 - 2, y + s / 3, s / 8, s / 8, 0xFF0000);
        break;
    case APP_TRASH:
        gfx_fill(x + s / 4, y + s / 4, s / 2, s * 3 / 5, 0x000000);
        gfx_fill(x + s / 4 + 1, y + s / 4 + 1, s / 2 - 2, s * 3 / 5 - 2, 0xC0C0C0);
        gfx_fill(x + s / 4 - 2, y + s / 5, s / 2 + 4, s / 12, 0x000000);
        gfx_fill(x + s / 4 - 1, y + s / 5 + 1, s / 2 + 2, s / 12 - 2, 0xC0C0C0);
        gfx_fill(cx - 3, y + s / 5, 2, s / 12, 0x808080);
        gfx_fill(cx + 2, y + s / 5, 2, s / 12, 0x808080);
        break;
    default:
        retro_frame(x, y, s, 0xC0C0C0);
        for (int i = 0; i < 4; i++)
            gfx_fill(x + 5 + (i & 1) * s / 2, y + 5 + (i >> 1) * s / 2, s / 3, s / 3,
                     (uint32_t[]){ 0xFF3030, 0x30C030, 0x3060FF, 0xFFD030 }[i]);
        break;
    }
}


static void draw_pkg_box(int cx, int cy, int s)
{
    int w = s * 64 / 100, h = s * 52 / 100;
    int x = cx - w / 2, y = cy - h / 2 + s / 12;
    gfx_fill(x + w / 8, y, w * 3 / 4, h / 5, 0xD9B77A);
    gfx_fill(x, y + h / 5, w, h - h / 5, 0xE8C98E);
    gfx_fill(x + w * 5 / 12, y, w / 6, h, 0xB98D4E);
    gfx_fill(x, y + h / 5, w, 3, 0xF6E3BB);
    gfx_fill(x + w / 8, y + h / 2, w / 4, h / 4, 0xFFFFFF);
}

static void draw_browser_globe(int cx, int cy, int s)
{
    int r = s * 30 / 100;
    gfx_circle(cx, cy, r, 0xFF7A18);
    gfx_circle(cx, cy, r - 2, 0xFF9A3D);
    gfx_line(cx - r + 3, cy, cx + r - 3, cy, 0xFFFFFF);
    gfx_line(cx, cy - r + 3, cx, cy + r - 3, 0xFFFFFF);
    for (int i = -1; i <= 1; i++) {
        int yy = cy + i * r / 2;
        int dx = r * 3 / 4;
        gfx_line(cx - dx, yy, cx + dx, yy, 0xFFFFFF);
    }
}

static void draw_editor_icon(int cx, int cy, int s)
{
    int w = s * 62 / 100, h = s * 72 / 100;
    int x = cx - w / 2, y = cy - h / 2 + s / 16;
    gfx_round(x, y, w, h, s / 12, 0xFFFFFF);
    gfx_round(x + 2, y + 2, w - 4, h - 4, s / 14, 0xF7F8FC);
    for (int i = 0; i < 4; i++)
        gfx_fill(x + w / 6, y + h / 5 + i * h / 8, w - w / 3, 2, 0xB9C2D4);
    gfx_line(cx + s / 12, cy + s / 8, cx + s / 3, cy - s / 8, 0x2F6BFF);
    gfx_line(cx + s / 12 + 2, cy + s / 8, cx + s / 3 + 2, cy - s / 8, 0x2F6BFF);
    gfx_fill(cx + s / 3 - 2, cy - s / 8 - 2, 4, 4, 0xF2CC60);
}

static void draw_calendar_icon(int cx, int cy, int s)
{
    int w = s * 70 / 100, h = s * 64 / 100;
    int x = cx - w / 2, y = cy - h / 2 + s / 14;
    gfx_round(x, y, w, h, s / 12, 0xFFFFFF);
    gfx_round(x, y, w, h / 4, s / 12, 0xE8544A);
    gfx_fill(x, y + h / 5, w, h / 10, 0xE8544A);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            gfx_fill(x + w / 7 + c * w / 5, y + h / 3 + r * h / 6, 3, 3, 0x7C879B);
}

static void draw_update_icon(int cx, int cy, int s)
{
    gfx_circle(cx, cy, s * 32 / 100, 0x2F6BFF);
    gfx_circle(cx, cy, s * 32 / 100 - 3, 0x5C8DFF);
    gfx_line(cx - s / 8, cy + s / 10, cx + s / 8, cy + s / 10, 0xFFFFFF);
    gfx_line(cx + s / 8, cy + s / 10, cx + s / 16, cy + s / 24, 0xFFFFFF);
    gfx_line(cx + s / 8, cy + s / 10, cx + s / 16, cy + s / 7, 0xFFFFFF);
    gfx_text_center(UI_F15B, cx, cy - s / 12, 0xFFFFFF, "1");
}

static void draw_tasks_icon(int cx, int cy, int s)
{
    int w = s * 70 / 100, h = s * 70 / 100;
    int x = cx - w / 2, y = cy - h / 2;
    gfx_round(x, y, w, h, s / 10, 0xFFFFFF);
    for (int i = 0; i < 3; i++) {
        int ly = y + h / 6 + i * h / 4;
        gfx_round(x + w / 8, ly, 6, 6, 2, i == 1 ? 0x30C060 : 0xC4CAD6);
        gfx_fill(x + w / 4, ly + 1, w / 2, 2, 0xAEB6C6);
    }
}

static void draw_notes_icon(int cx, int cy, int s)
{
    int w = s * 70 / 100, h = s * 74 / 100;
    int x = cx - w / 2, y = cy - h / 2;
    gfx_round(x, y, w, h, s / 12, 0xFFE27A);
    gfx_round(x + s / 8, y - s / 14, w - s / 4, s / 10, s / 16, 0xFFB93D);
    gfx_fill(x + s / 9, y + h / 5, w - s / 5, 2, 0xC9972C);
    for (int i = 0; i < 3; i++)
        gfx_fill(x + s / 9, y + h * 4 / 10 + i * h / 6,
                 w - s / 5, 2, 0xB98B2B);
    gfx_fill(x, y, s / 10, h, 0xE8752F);
}

static void draw_snake_icon(int cx, int cy, int s)
{
    int w = s * 72 / 100, h = s * 72 / 100;
    int x = cx - w / 2, y = cy - h / 2;
    gfx_round(x, y, w, h, s / 10, 0x14311F);
    int cell = MAX(4, s / 9);
    for (int i = 0; i < 3; i++)
        gfx_round(x + w / 5 + i * cell, y + h / 2, cell - 1, cell - 1,
                  2, i == 2 ? 0x8BE05A : 0x35C46A);
    gfx_circle(x + w * 3 / 4, y + h / 3, cell / 2 + 1, 0xFF5B5B);
}

void ui_icon(int app, int x, int y, int s)
{
    if (g_theme.retro) {
        ui_icon_retro(app, x, y, s);
        return;
    }
    int cx = x + s / 2, cy = y + s / 2;
    switch (app) {
    case APP_FILES:
        icon_base(x, y, s, s / 6, 0x3E9BFF, 0x1E6DE8);
        draw_folder(cx, cy, s);
        break;
    case APP_TERM:
        icon_base(x, y, s, s / 6, 0x3A3D47, 0x20222A);
        draw_terminal_icon(cx, cy, s);
        break;
    case APP_CALC:
        icon_base(x, y, s, s / 6, 0xFFB14D, 0xF57C1B);
        draw_calc_icon(cx, cy, s);
        break;
    case APP_SETTINGS:
        icon_base(x, y, s, s / 6, 0xA8ABB6, 0x737682);
        draw_settings_icon(cx, cy, s);
        break;
    case APP_ABOUT:
        icon_base(x, y, s, s / 6, 0x6E9BFF, 0x2F5CE0);
        draw_about_icon(cx, cy, s);
        break;
    case APP_PKG:
        icon_base(x, y, s, s / 6, 0x8E7BFF, 0x5B3FD6);
        draw_pkg_box(cx, cy, s);
        break;
    case APP_BROWSER:
        icon_base(x, y, s, s / 6, 0xFF9A3D, 0xE8541A);
        draw_browser_globe(cx, cy, s);
        break;
    case APP_EDITOR:
        icon_base(x, y, s, s / 6, 0x4CAF9B, 0x2E8B76);
        draw_editor_icon(cx, cy, s);
        break;
    case APP_CALENDAR:
        icon_base(x, y, s, s / 6, 0xE86C5E, 0xC84536);
        draw_calendar_icon(cx, cy, s);
        break;
    case APP_UPDATE:
        icon_base(x, y, s, s / 6, 0x3E9BFF, 0x1E6DE8);
        draw_update_icon(cx, cy, s);
        break;
    case APP_TASKS:
        icon_base(x, y, s, s / 6, 0x63B7A8, 0x2E8B76);
        draw_tasks_icon(cx, cy, s);
        break;
    case APP_NOTES:
        icon_base(x, y, s, s / 6, 0xF7C948, 0xE09B21);
        draw_notes_icon(cx, cy, s);
        break;
    case APP_SNAKE:
        icon_base(x, y, s, s / 6, 0x4CC96E, 0x1F9A4A);
        draw_snake_icon(cx, cy, s);
        break;
    case APP_TRASH:
        draw_trash(cx, cy, s);
        break;
    case 91: /* computer */
        icon_base(x, y, s, s / 6, 0xE9EBF2, 0xC3C6D2);
        draw_computer(cx, cy, s);
        break;
    default:
        draw_launchpad(cx, cy, s);
        break;
    }
}
