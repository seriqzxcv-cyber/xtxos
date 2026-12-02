#include "ui.h"
#include "gfx.h"
#include "font.h"
#include "string.h"
#include "mouse.h"
#include "keyboard.h"
#include "pit.h"
#include "rtc.h"
#include "fs.h"
#include "serial.h"
#include "io.h"

static void render_frame(void);
static void draw_loading_overlay(int x, int y, int w, int h, ui_window_t *win);

static bool g_gui_exit;
static char g_clock[32];
static uint32_t g_last_clock_sec;

static int g_menu_rect[5][4];
static int g_clock_rect[4];
static int g_snap_side[UI_MAX_WINDOWS]; /* 0 — нет, 1 — слева, 2 — справа */

static int g_dock_bar_x, g_dock_bar_y = 716, g_dock_step = 52, g_dock_n = 11;
static int g_dock_apps[11] = {
    -1, APP_FILES, APP_TERM, APP_EDITOR, APP_CALC, APP_SETTINGS,
    APP_PKG, APP_UPDATE, APP_CALENDAR, APP_BROWSER, APP_ABOUT
};
static int g_dock_hover = -1;

static int g_start_app_rect[6][4];
static int g_start_power_rect[4];
static int g_start_rec_rect[2][4];

static int g_desk_rect[4][4];
static int g_desk_apps[4] = { 91, APP_TERM, APP_TRASH, APP_BROWSER };
static const char *g_desk_names[4] = { "Компьютер", "Терминал", "Корзина", "Firefox" };
static int g_desk_sel = -1;

static int g_task_start_rect[4];
static int g_task_btn_rect[8][4];
static int g_task_btn_win[8];
static int g_task_btn_count;
static int g_retro_start_rect[6][4];
static int g_retro_power_rect[4];

enum {
    ACT_NONE = 0,
    ACT_NEW_TERM,
    ACT_CLOSE,
    ACT_EXIT_CONSOLE,
    ACT_LIGHT,
    ACT_DARK,
    ACT_WALLPAPER,
    ACT_MINIMIZE,
    ACT_MAXIMIZE,
    ACT_ABOUT,
    ACT_HELP,
};

static const char *g_menu_titles[5] = { "Файл", "Правка", "Вид", "Окно", "Справка" };

static const char *g_menu_items[5][3] = {
    { "Новое окно терминала", "Закрыть окно", "Выйти в консоль" },
    { "Отменить", "Копировать", "Вставить" },
    { "Светлая тема", "Тёмная тема", "Сменить обои" },
    { "Свернуть", "Развернуть", NULL },
    { "О системе", "Горячие клавиши", NULL },
};

static const int g_menu_actions[5][3] = {
    { ACT_NEW_TERM, ACT_CLOSE, ACT_EXIT_CONSOLE },
    { ACT_NONE, ACT_NONE, ACT_NONE },
    { ACT_LIGHT, ACT_DARK, ACT_WALLPAPER },
    { ACT_MINIMIZE, ACT_MAXIMIZE, ACT_NONE },
    { ACT_ABOUT, ACT_HELP, ACT_NONE },
};

static const bool g_menu_disabled[5][3] = {
    { false, false, false },
    { true, true, true },
    { false, false, false },
    { false, false, true },
    { false, false, true },
};

static const int g_def_w[APP_COUNT] = { 860, 760, 340, 860, 500, 920, 940,
                                        780, 640, 780, 660, 700, 560, 640, 680 };
static const int g_def_h[APP_COUNT] = { 540, 460, 520, 560, 430, 600, 620,
                                        540, 560, 600, 520, 540, 580, 620, 560 };

static bool in_rect(int mx, int my, int x, int y, int w, int h)
{
    return mx >= x && my >= y && mx < x + w && my < y + h;
}

/* ---------------------------------------------------------------- */
/* window management                                                 */
/* ---------------------------------------------------------------- */

static ui_window_t *focused_window(void)
{
    if (g_ui.focus < 0 || g_ui.focus >= g_ui.count)
        return NULL;
    ui_window_t *w = &g_ui.win[g_ui.focus];
    return (w->open && !w->minimized) ? w : NULL;
}

static void win_raise(int idx)
{
    if (idx < 0 || idx >= g_ui.count || idx == g_ui.count - 1)
        return;
    ui_window_t tmp = g_ui.win[idx];
    for (int i = idx; i < g_ui.count - 1; i++)
        g_ui.win[i] = g_ui.win[i + 1];
    g_ui.win[g_ui.count - 1] = tmp;
    g_ui.focus = g_ui.count - 1;
    g_ui.dirty = true;
}

static int find_window(int app)
{
    for (int i = 0; i < g_ui.count; i++) {
        if (g_ui.win[i].open && g_ui.win[i].app == app)
            return i;
    }
    return -1;
}

void ui_open_app(int app);

static void win_anim_start(ui_window_t *w, int tx, int ty, int tw, int th)
{
    w->from_x = w->x;
    w->from_y = w->y;
    w->from_w = w->w;
    w->from_h = w->h;
    w->to_x = tx;
    w->to_y = ty;
    w->to_w = tw;
    w->to_h = th;
    w->moving = false;
    w->animating = true;
    w->anim_t0 = pit_uptime_ms();
}

static void win_finish_anim(ui_window_t *w)
{
    if (!w->animating)
        return;
    w->x = w->to_x;
    w->y = w->to_y;
    w->w = w->to_w;
    w->h = w->to_h;
    w->animating = false;
    app_resize(w->app, w);
}

/* Ease-out with a gentle overshoot: feels springy without using the FPU.
 * Returns a value in roughly [-0, 270]; 256 means "at the target". */
static int ease_out_spring(uint32_t el)
{
    uint32_t t = el * 256 / WIN_ANIM_MS;
    if (t > 256)
        t = 256;
    uint32_t inv = 256 - t;
    uint32_t e = 256 - inv * inv * inv / (256 * 256);
    /* small bell-shaped overshoot, peaking in the middle of the animation */
    e += 13 * (t * (256 - t)) / 16384;
    return (int)e;
}

static void ui_animate_tick(void)
{
    uint32_t now = pit_uptime_ms();
    bool any = false;
    for (int i = 0; i < g_ui.count; i++) {
        ui_window_t *w = &g_ui.win[i];
        if (!w->open)
            continue;

        /* app-open loading overlay */
        if (w->loading) {
            if (now - w->load_t0 >= WIN_LOAD_MS)
                w->loading = false;
            any = true;
        }

        /* open / maximize / restore animation */
        if (w->animating) {
            uint32_t el = now - w->anim_t0;
            if (el >= WIN_ANIM_MS) {
                win_finish_anim(w);
            } else {
                int e = ease_out_spring(el);
                w->x = w->from_x + (w->to_x - w->from_x) * e / 256;
                w->y = w->from_y + (w->to_y - w->from_y) * e / 256;
                w->w = w->from_w + (w->to_w - w->from_w) * e / 256;
                w->h = w->from_h + (w->to_h - w->from_h) * e / 256;
                if (w->w < 80) w->w = 80;
                if (w->h < 80) w->h = 80;
            }
            any = true;
        }

        /* Eased window dragging in 16.16 fixed point.  The window chases
         * the mouse with an exponential falloff; sub-pixel remainders are
         * carried between frames so slow movement stays smooth. */
        if (w->moving && !w->animating) {
            int dx = w->move_tx16 - w->move_px16;
            int dy = w->move_ty16 - w->move_py16;
            int snap = 0x10000 / WIN_MOVE_EASE;
            if (dx > -snap && dx < snap && dy > -snap && dy < snap) {
                w->move_px16 = w->move_tx16;
                w->move_py16 = w->move_ty16;
                w->moving = false;
            } else {
                w->move_px16 += dx / WIN_MOVE_EASE;
                w->move_py16 += dy / WIN_MOVE_EASE;
            }
            w->x = w->move_px16 >> 16;
            w->y = w->move_py16 >> 16;
            any = true;
        }

        /* apps may animate their own progress (e.g. package installation) */
        if (app_tick(w->app, w))
            any = true;
    }
    if (any)
        g_ui.dirty = true;
}

static void win_open(int app)
{
    int existing = find_window(app);
    if (existing >= 0) {
        g_ui.win[existing].minimized = false;
        win_raise(existing);
        g_ui.dirty = true;
        return;
    }

    int idx = g_ui.count;
    if (idx >= UI_MAX_WINDOWS) {
        for (int i = 0; i < g_ui.count; i++)
            if (!g_ui.win[i].open) {
                idx = i;
                break;
            }
        if (idx >= UI_MAX_WINDOWS)
            return;
    } else {
        g_ui.count++;
    }

    ui_window_t *w = &g_ui.win[idx];
    memset(w, 0, sizeof(*w));
    w->app = app;
    w->open = true;
    w->focused = true;
    w->w = g_def_w[app];
    w->h = g_def_h[app];
    w->x = 100 + idx * 26;
    w->y = 80 + idx * 22;
    if (app == APP_ABOUT) {
        w->x = (g_width - w->w) / 2;
        w->y = (g_height - w->h) / 2 - 20;
    }
    if (app == APP_CALC) {
        w->x = g_width - w->w - 70;
        w->y = 110;
    }
    w->rx = w->x;
    w->ry = w->y;
    w->rw = w->w;
    w->rh = w->h;

    app_open(app, w);
    g_ui.focus = idx;

    /* Open with a small zoom + slide, then reveal the app behind a
     * short loading spinner. */
    int nw = w->w * 92 / 100;
    int nh = w->h * 92 / 100;
    w->from_x = w->x + (w->w - nw) / 2;
    w->from_y = w->y + (w->h - nh) / 2 + 24;
    w->from_w = nw;
    w->from_h = nh;
    w->to_x = w->x;
    w->to_y = w->y;
    w->to_w = w->w;
    w->to_h = w->h;
    w->x = w->from_x;
    w->y = w->from_y;
    w->w = nw;
    w->h = nh;
    w->animating = true;
    w->anim_t0 = pit_uptime_ms();
    w->loading = true;
    w->load_t0 = w->anim_t0;
    g_ui.dirty = true;
}

void ui_open_app(int app)
{
    win_open(app);
}

static void win_close(int idx)
{
    if (idx < 0 || idx >= g_ui.count || !g_ui.win[idx].open)
        return;
    app_close(g_ui.win[idx].app, &g_ui.win[idx]);
    g_snap_side[idx] = 0;
    g_ui.win[idx].open = false;
    g_ui.win[idx].focused = false;

    g_ui.focus = -1;
    for (int i = g_ui.count - 1; i >= 0; i--) {
        if (g_ui.win[i].open && !g_ui.win[i].minimized) {
            g_ui.focus = i;
            break;
        }
    }
    g_ui.dirty = true;
}

static void win_minimize(int idx)
{
    if (idx < 0 || idx >= g_ui.count)
        return;
    g_ui.win[idx].minimized = true;
    g_ui.focus = -1;
    for (int i = g_ui.count - 1; i >= 0; i--) {
        if (g_ui.win[i].open && !g_ui.win[i].minimized) {
            g_ui.focus = i;
            break;
        }
    }
    g_ui.dirty = true;
}

static void win_toggle_max(int idx)
{
    if (idx < 0 || idx >= g_ui.count)
        return;
    ui_window_t *w = &g_ui.win[idx];
    if (w->maximized) {
        w->maximized = false;
        win_anim_start(w, w->rx, w->ry, w->rw, w->rh);
    } else {
        w->rx = w->x;
        w->ry = w->y;
        w->rw = w->w;
        w->rh = w->h;
        w->maximized = true;
        if (g_theme.retro)
            win_anim_start(w, 0, 0, g_width, g_height - 36);
        else
            win_anim_start(w, 0, UI_MENUBAR_H, g_width, g_height - UI_MENUBAR_H);
    }
    g_ui.dirty = true;
}

/* Snap the focused window to one half of the screen; pressing the same
 * shortcut again restores its previous geometry. */
static void win_snap(int idx, int side)
{
    if (idx < 0 || idx >= g_ui.count || !g_ui.win[idx].open)
        return;
    ui_window_t *w = &g_ui.win[idx];
    int tag = side + 1;

    if (g_snap_side[idx] == tag) {
        g_snap_side[idx] = 0;
        w->maximized = false;
        win_anim_start(w, w->rx, w->ry, w->rw, w->rh);
        g_ui.dirty = true;
        return;
    }

    if (g_snap_side[idx] == 0 && !w->maximized) {
        w->rx = w->x;
        w->ry = w->y;
        w->rw = w->w;
        w->rh = w->h;
    }
    w->maximized = false;
    g_snap_side[idx] = tag;

    int y = g_theme.retro ? 0 : UI_MENUBAR_H;
    int h = g_height - y - (g_theme.retro ? ui_taskbar_h() : 0);
    int half = g_width / 2;
    int x = side == 0 ? 0 : half;
    win_anim_start(w, x, y, half, h);
    g_ui.dirty = true;
}

/* ---------------------------------------------------------------- */
/* primitives                                                        */
/* ---------------------------------------------------------------- */

static bool inside_round(int px, int py, int x, int y, int w, int h, int r)
{
    int cx = px, cy = py;
    if (cx < x + r) cx = x + r;
    else if (cx > x + w - r - 1) cx = x + w - r - 1;
    if (cy < y + r) cy = y + r;
    else if (cy > y + h - r - 1) cy = y + h - r - 1;
    int dx = px - cx, dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

typedef struct corner {
    int x, y, size;
    uint32_t pix[20 * 20];
} corner_t;

static void corner_save(corner_t *c, int x, int y, int size)
{
    c->x = x;
    c->y = y;
    c->size = size;
    for (int py = 0; py < size; py++)
        for (int px = 0; px < size; px++)
            c->pix[py * size + px] = g_back[(uint32_t)(y + py) * g_width + (x + px)];
}

static void corner_restore(corner_t *c, int wx, int wy, int ww, int wh, int r)
{
    for (int py = 0; py < c->size; py++) {
        for (int px = 0; px < c->size; px++) {
            int gx = c->x + px, gy = c->y + py;
            if (gx < 0 || gy < 0 || gx >= g_width || gy >= g_height)
                continue;
            if (!inside_round(gx, gy, wx, wy, ww, wh, r))
                g_back[(uint32_t)gy * g_width + (uint32_t)gx] = c->pix[py * c->size + px];
        }
    }
}

/* ---------------------------------------------------------------- */
/* menu bar                                                          */
/* ---------------------------------------------------------------- */

static void draw_wifi(int x, int y, uint32_t color)
{
    for (int i = 0; i < 4; i++) {
        int h = 3 + i * 3;
        gfx_fill(x + i * 4, y + 12 - h, 2, h, color);
    }
}

static void draw_battery(int x, int y, uint32_t color)
{
    gfx_round(x, y, 24, 12, 3, color);
    gfx_fill(x + 24, y + 3, 2, 6, color);
    gfx_fill(x + 2, y + 2, 15, 8, 0x30D158);
}

static void draw_volume(int x, int y, uint32_t color)
{
    gfx_fill(x, y + 4, 5, 5, color);
    gfx_line(x + 5, y + 6, x + 9, y + 2, color);
    gfx_line(x + 5, y + 6, x + 9, y + 10, color);
    gfx_line(x + 9, y + 2, x + 9, y + 10, color);
    gfx_fill(x + 11, y + 3, 1, 7, color);
}

static void draw_menubar(void)
{
    gfx_fill_a(0, 0, g_width, UI_MENUBAR_H, g_theme.menu_bg, 225);
    gfx_fill_a(0, UI_MENUBAR_H - 1, g_width, 1, g_theme.border, 18);

    /* logo */
    gfx_round(12, 5, 20, 20, 6, g_accent_color);
    gfx_text_center(UI_F15B, 22, 6, 0xFFFFFF, "X");
    gfx_text(UI_F15B, 40, 5, g_theme.menu_fg, "XTXOS");

    ui_window_t *fw = focused_window();
    const char *appname = fw ? ui_app_name(fw->app) : "Рабочий стол";
    int appx = 40 + gfx_text_w(UI_F15B, "XTXOS") + 16;
    gfx_text(UI_F15B, appx, 5, g_theme.menu_fg, appname);

    int mx = appx + gfx_text_w(UI_F15B, appname) + 26;
    for (int i = 0; i < 5; i++) {
        int tw = gfx_text_w(UI_F13, g_menu_titles[i]);
        int w = tw + 20;
        g_menu_rect[i][0] = mx;
        g_menu_rect[i][1] = 2;
        g_menu_rect[i][2] = w;
        g_menu_rect[i][3] = 26;
        int active = (g_ui.dropdown == i);
        if (active)
            gfx_round(mx, 2, w, 26, 7, g_theme.active_bg);
        gfx_text(UI_F13, mx + 10, 7, g_theme.menu_fg, g_menu_titles[i]);
        mx += w + 4;
    }

    /* right side */
    int xr = g_width - 16;
    int tw = gfx_text_w(UI_F13, g_clock);
    gfx_text(UI_F13, xr - tw, 7, g_theme.menu_fg, g_clock);
    g_clock_rect[0] = xr - tw - 6;
    g_clock_rect[1] = 0;
    g_clock_rect[2] = tw + 12;
    g_clock_rect[3] = 30;
    xr -= tw + 24;

    gfx_text(UI_F13, xr - 22, 7, g_theme.menu_dim, keyboard_layout() ? "RU" : "US");
    xr -= 44;
    draw_battery(xr - 26, 9, g_theme.menu_fg);
    xr -= 42;
    draw_wifi(xr - 18, 8, g_theme.menu_fg);
    xr -= 34;
    draw_volume(xr - 12, 9, g_theme.menu_fg);
}

static void draw_dropdown(void)
{
    if (g_ui.dropdown < 0 || g_ui.dropdown > 4)
        return;
    int idx = g_ui.dropdown;
    int x = g_menu_rect[idx][0];
    int y = UI_MENUBAR_H;
    int w = 248;

    int rows = 0;
    for (int i = 0; i < 3; i++)
        if (g_menu_items[idx][i])
            rows++;
    int h = rows * 32 + 10;

    gfx_round(x - 1, y - 1, w + 2, h + 2, 12, g_theme.border);
    gfx_round_a(x, y, w, h, 11, g_theme.menu_bg, 246);
    for (int i = 0; i < 3; i++) {
        if (!g_menu_items[idx][i])
            continue;
        int iy = y + 5 + i * 32;
        bool dis = g_menu_disabled[idx][i];
        uint32_t fg = dis ? g_theme.menu_dim : g_theme.menu_fg;
        bool hov = in_rect(g_mouse.x, g_mouse.y, x, iy, w, 30);
        if (hov && !dis)
            gfx_round(x + 4, iy, w - 8, 30, 7, g_theme.accent);
        gfx_text(UI_F13, x + 14, iy + 6, hov && !dis ? 0xFFFFFF : fg, g_menu_items[idx][i]);
    }
}

/* ---------------------------------------------------------------- */
/* dock                                                              */
/* ---------------------------------------------------------------- */

static void draw_dock(void)
{
    int n = g_dock_n;
    int step = g_dock_step;
    int bar_w = n * step + 20;
    int x = (g_width - bar_w) / 2;
    int y = g_dock_bar_y;
    int h = 70;
    g_dock_bar_x = x;

    gfx_round_a(x - 2, y + 6, bar_w + 4, h + 4, 24, 0x000000, 30);
    gfx_round_a(x - 1, y - 1, bar_w + 2, h + 2, 22, g_theme.dock_border, 30);
    gfx_round_a(x, y, bar_w, h, 21, g_theme.dock_bg, g_theme.light ? 195 : 210);
    gfx_round_a(x + 6, y + 3, bar_w - 12, 1, 1, 0xFFFFFF, 55);

    g_dock_hover = -1;
    for (int i = 0; i < n; i++) {
        int cx = x + 10 + step * i + step / 2;
        int app = g_dock_apps[i];
        int extra = 0;
        int d = g_mouse.x - cx;
        if (d < 0) d = -d;
        if (g_mouse.y > y - 26 && g_mouse.y < y + h + 10) {
            if (d < 90)
                extra = (90 - d) * 12 / 90;
            if (d < 32)
                g_dock_hover = i;
        }
        int size = 48 + extra;
        int iy = y + h - size - 7;
        ui_icon(app, cx - size / 2, iy, size);

        bool open = false;
        if (app >= 0)
            open = find_window(app) >= 0;
        if (open)
            gfx_circle(cx, y + h - 5, 2, g_theme.win_dim);
    }

    if (g_dock_hover >= 0) {
        const char *name = g_dock_hover == 0 ? "Launchpad" : ui_app_name(g_dock_apps[g_dock_hover]);
        int tw = gfx_text_w(UI_F13, name);
        int bx = g_mouse.x - tw / 2 - 10;
        int by = y - 34;
        if (bx < 6) bx = 6;
        if (bx + tw + 20 > g_width - 6) bx = g_width - tw - 26;
        gfx_round(bx, by, tw + 20, 26, 8, 0x000000);
        gfx_text(UI_F13, bx + 10, by + 4, 0xFFFFFF, name);
    }
}

/* ---------------------------------------------------------------- */
/* start menu                                                        */
/* ---------------------------------------------------------------- */

static void start_app_rect(int i, int *x, int *y)
{
    int sx = (g_width - 600) / 2;
    int sy = g_height - 70 - 14 - 560 - 18;
    *x = sx + 30 + (i % 3) * 185;
    *y = sy + 108 + (i / 3) * 96;
}

static void draw_start_menu(void)
{
    if (!g_ui.start_menu)
        return;
    int w = 600, h = 560;
    int x = (g_width - w) / 2;
    int y = g_height - 70 - 14 - h - 18;

    gfx_round_a(x - 6, y + 10, w + 12, h + 8, 18, 0x000000, 40);
    gfx_round(x - 1, y - 1, w + 2, h + 2, 17, g_theme.light ? 0xD7DAE2 : 0x3D3D48);
    gfx_round_a(x, y, w, h, 16, g_theme.menu_bg, 248);
    gfx_fill_a(x + 16, y + 1, w - 32, 1, 0xFFFFFF, 40);

    gfx_round(x + 24, y + 20, w - 48, 40, 10, g_theme.active_bg);
    gfx_text(UI_F13, x + 48, y + 30, g_theme.menu_dim, "Поиск приложений");

    gfx_text(UI_F15B, x + 30, y + 74, g_theme.menu_fg, "Закреплено");

    static const int apps[6] = { APP_FILES, APP_TERM, APP_EDITOR, APP_CALENDAR, APP_PKG, APP_UPDATE };
    for (int i = 0; i < 6; i++) {
        int ax, ay;
        start_app_rect(i, &ax, &ay);
        g_start_app_rect[i][0] = ax;
        g_start_app_rect[i][1] = ay;
        g_start_app_rect[i][2] = 160;
        g_start_app_rect[i][3] = 88;
        bool hov = in_rect(g_mouse.x, g_mouse.y, ax, ay, 160, 88);
        if (hov)
            gfx_round(ax + 2, ay + 2, 156, 84, 10, g_theme.active_bg);
        ui_icon(apps[i], ax + 64, ay + 6, 44);
        gfx_text_center(UI_F13, ax + 80, ay + 56, g_theme.menu_fg, ui_app_name(apps[i]));
    }

    gfx_text(UI_F15B, x + 30, y + 300, g_theme.menu_fg, "Рекомендуем");
    const char *recs[2] = { "Заметки.txt", "readme.md" };
    const char *recs_sub[2] = { "Документы · недавно", "Домашняя папка · недавно" };
    for (int i = 0; i < 2; i++) {
        int ry = y + 330 + i * 58;
        g_start_rec_rect[i][0] = x + 24;
        g_start_rec_rect[i][1] = ry;
        g_start_rec_rect[i][2] = w - 48;
        g_start_rec_rect[i][3] = 52;
        bool hov = in_rect(g_mouse.x, g_mouse.y, x + 24, ry, w - 48, 52);
        if (hov)
            gfx_round(x + 24, ry, w - 48, 52, 8, g_theme.active_bg);
        gfx_round(x + 40, ry + 8, 34, 36, 5, 0xFFFFFF);
        gfx_fill(x + 46, ry + 16, 22, 3, g_accent_color);
        gfx_fill(x + 46, ry + 24, 16, 2, 0xD0D3DB);
        gfx_text(UI_F15, x + 88, ry + 5, g_theme.menu_fg, recs[i]);
        gfx_text(UI_F13, x + 88, ry + 28, g_theme.menu_dim, recs_sub[i]);
    }

    gfx_fill_a(x + 16, y + h - 68, w - 32, 1, g_theme.border, 18);
    gfx_circle(x + 42, y + h - 34, 16, g_accent_color);
    gfx_text_center(UI_F15B, x + 42, y + h - 42, 0xFFFFFF, "x");
    gfx_text(UI_F15, x + 68, y + h - 46, g_theme.menu_fg, "xtx");
    gfx_text(UI_F13, x + 68, y + h - 26, g_theme.menu_dim, "Локальная учётная запись");

    g_start_power_rect[0] = x + w - 74;
    g_start_power_rect[1] = y + h - 56;
    g_start_power_rect[2] = 48;
    g_start_power_rect[3] = 40;
    bool ph = in_rect(g_mouse.x, g_mouse.y, g_start_power_rect[0], g_start_power_rect[1], 48, 40);
    if (ph)
        gfx_round(g_start_power_rect[0], g_start_power_rect[1], 48, 40, 9, g_theme.active_bg);
    int pcx = g_start_power_rect[0] + 24, pcy = g_start_power_rect[1] + 20;
    gfx_circle(pcx, pcy, 9, g_theme.menu_fg);
    gfx_circle(pcx, pcy, 7, g_theme.menu_bg);
    gfx_fill(pcx - 1, pcy - 11, 3, 8, g_theme.menu_bg);
    gfx_fill(pcx - 1, pcy - 11, 3, 4, g_theme.menu_fg);
}

/* ---------------------------------------------------------------- */
/* desktop                                                           */
/* ---------------------------------------------------------------- */

static void draw_desktop_icons(void)
{
    int retro = g_theme.retro;
    int icon = retro ? 40 : 48;
    for (int i = 0; i < 4; i++) {
        int x = retro ? 24 : g_width - 104;
        int y = retro ? 20 + i * 82 : 52 + i * 108;
        g_desk_rect[i][0] = x - 14;
        g_desk_rect[i][1] = y - 6;
        g_desk_rect[i][2] = retro ? 76 : 92;
        g_desk_rect[i][3] = retro ? 74 : 94;
        if (g_desk_sel == i) {
            if (retro)
                gfx_fill(x - 10, y - 8, 64, 66, 0x000080);
            else
                gfx_round_a(x - 14, y - 6, 76, 92, 10, g_accent_color, 90);
        }
        ui_icon(g_desk_apps[i], x, y, icon);
        int tw = gfx_text_w(UI_F13, g_desk_names[i]);
        int tx = x + icon / 2 - tw / 2;
        if (retro) {
            if (g_desk_sel == i)
                gfx_fill(tx - 4, y + icon + 6, tw + 8, 17, 0x000080);
            else
                gfx_text(UI_F13, tx + 1, y + icon + 7, 0x000000, g_desk_names[i]);
            gfx_text(UI_F13, tx, y + icon + 6, 0xFFFFFF, g_desk_names[i]);
        } else {
            gfx_round_a(tx - 4, y + 54, tw + 8, 20, 5, 0x000000, 100);
            gfx_text(UI_F13, tx, y + 56, 0xFFFFFF, g_desk_names[i]);
        }
    }
}

/* ---------------------------------------------------------------- */
/* window rendering                                                  */
/* ---------------------------------------------------------------- */

static void retro_buttons(ui_window_t *w, int r[3][4])
{
    int tx = w->x + 4, tw = w->w - 8, ty = w->y + 4;
    for (int k = 0; k < 3; k++) {
        r[k][0] = tx + tw - 3 * 18 - 2 + k * 18;
        r[k][1] = ty + 3;
        r[k][2] = 16;
        r[k][3] = 16;
    }
}

static void draw_window_retro(ui_window_t *w)
{
    int x = w->x, y = w->y, ww = w->w, hh = w->h;
    int th = 22;
    gfx_fill(x, y, ww, hh, 0xC0C0C0);
    gfx_outline(x, y, ww, hh, 0x000000);
    gfx_bevel(x + 1, y + 1, ww - 2, hh - 2, 1);

    int tx = x + 4, ty = y + 4, tw = ww - 8;
    uint32_t c0 = w->focused ? 0x000080 : 0x808080;
    uint32_t c1 = w->focused ? 0x1084D0 : 0xB0B0B0;
    gfx_vgrad(tx, ty, tw, th, c0, c1);

    int r[3][4];
    retro_buttons(w, r);
    static const char *glyphs[3] = { "–", "□", "×" };
    for (int k = 0; k < 3; k++) {
        gfx_fill(r[k][0], r[k][1], r[k][2], r[k][3], 0xC0C0C0);
        gfx_bevel(r[k][0], r[k][1], r[k][2], r[k][3], 1);
        gfx_outline(r[k][0], r[k][1], r[k][2], r[k][3], 0x000000);
        gfx_text_center(UI_F13, r[k][0] + r[k][2] / 2,
                        r[k][1] + (r[k][3] - UI_F13->cell_h) / 2, 0x000000, glyphs[k]);
    }

    gfx_set_clip(tx + 2, ty, r[0][0] - 4, ty + th);
    gfx_text(UI_TITLE_F, tx + 6, ty + 2, 0xFFFFFF, w->title);
    gfx_reset_clip();

    int cx = x + 4, cy = y + 4 + th + 3, cw = ww - 8, ch = hh - (th + 11);
    gfx_fill(cx, cy, cw, ch, g_theme.content_bg);
    gfx_bevel(cx - 1, cy - 1, cw + 2, ch + 2, 0);
    gfx_set_clip(cx, cy, cx + cw, cy + ch);
    app_draw(w->app, w);
    if (w->loading)
        draw_loading_overlay(cx, cy, cw, ch, w);
    gfx_reset_clip();
}

static void draw_taskbar(void)
{
    int h = 36, y = g_height - h;
    gfx_fill(0, y, g_width, h, 0xC0C0C0);
    gfx_fill(0, y, g_width, 2, 0xFFFFFF);
    gfx_fill(0, y + 2, g_width, 1, 0x808080);

    int sx = 4, sy = y + 4, sw = 78, sh = 28;
    g_task_start_rect[0] = sx;
    g_task_start_rect[1] = sy;
    g_task_start_rect[2] = sw;
    g_task_start_rect[3] = sh;
    gfx_fill(sx, sy, sw, sh, 0xC0C0C0);
    gfx_bevel(sx, sy, sw, sh, !g_ui.start_menu);
    gfx_outline(sx, sy, sw, sh, 0x000000);

    static const uint32_t flag[4] = { 0xFF3030, 0x30C030, 0x3060FF, 0xFFD030 };
    for (int i = 0; i < 4; i++)
        gfx_fill(sx + 6 + (i & 1) * 7, sy + 7 + (i >> 1) * 7, 6, 6, flag[i]);
    gfx_text(UI_PIXEL_F, sx + 26, sy + 4, 0x000000, "Пуск");

    g_task_btn_count = 0;
    int bx = sx + sw + 8;
    for (int i = 0; i < g_ui.count && g_task_btn_count < 8; i++) {
        if (!g_ui.win[i].open)
            continue;
        int bw = 154;
        if (bx + bw > g_width - 110)
            break;
        ui_window_t *w = &g_ui.win[i];
        int pressed = (g_ui.focus == i && !w->minimized);
        gfx_fill(bx, y + 5, bw, 26, 0xC0C0C0);
        gfx_bevel(bx, y + 5, bw, 26, !pressed);
        gfx_outline(bx, y + 5, bw, 26, 0x000000);
        ui_icon(w->app, bx + 5, y + 9, 18);
        gfx_set_clip(bx + 27, y + 7, bx + bw - 4, y + 29);
        gfx_text(UI_F13, bx + 29, y + 8, 0x000000, ui_app_name(w->app));
        gfx_reset_clip();
        g_task_btn_rect[g_task_btn_count][0] = bx;
        g_task_btn_rect[g_task_btn_count][1] = y + 5;
        g_task_btn_rect[g_task_btn_count][2] = bw;
        g_task_btn_rect[g_task_btn_count][3] = 26;
        g_task_btn_win[g_task_btn_count] = i;
        g_task_btn_count++;
        bx += bw + 4;
    }

    int tw = 92, tx = g_width - tw - 4, ty = y + 4;
    gfx_fill(tx, ty, tw, 28, 0xC0C0C0);
    gfx_bevel(tx, ty, tw, 28, 0);
    gfx_outline(tx, ty, tw, 28, 0x000000);
    gfx_fill(tx + 6, ty + 16, 2, 4, 0x000000);
    gfx_fill(tx + 9, ty + 13, 2, 7, 0x000000);
    gfx_fill(tx + 12, ty + 10, 2, 10, 0x000000);
    const char *clock = g_clock;
    int len = (int)strlen(clock);
    if (len > 5)
        clock += len - 5;
    gfx_text(UI_F13, tx + 30, ty + 5, 0x000000, clock);
}

static void draw_start_menu_retro(void)
{
    if (!g_ui.start_menu)
        return;
    int w = 300, h = 400;
    int x = 4, y = g_height - 36 - h;
    gfx_fill(x, y, w, h, 0xC0C0C0);
    gfx_bevel(x, y, w, h, 1);
    gfx_outline(x, y, w, h, 0x000000);
    gfx_vgrad(x + 3, y + 3, 26, h - 6, 0x000080, 0x1084D0);

    const char *letters = "XTXOS";
    for (int i = 0; letters[i]; i++) {
        char ch[2] = { letters[i], 0 };
        gfx_text_center(UI_PIXEL_F, x + 16, y + 14 + i * 20, 0xFFFFFF, ch);
    }

    static const int apps[6] = { APP_FILES, APP_TERM, APP_EDITOR, APP_CALENDAR, APP_PKG, APP_UPDATE };
    int iy = y + 10;
    for (int i = 0; i < 6; i++) {
        int rx = x + 34, rw = w - 42;
        bool hov = in_rect(g_mouse.x, g_mouse.y, rx, iy, rw, 30);
        if (hov)
            gfx_fill(rx, iy, rw, 30, 0x000080);
        ui_icon(apps[i], rx + 3, iy + 4, 20);
        gfx_text(UI_F15, rx + 30, iy + 3, hov ? 0xFFFFFF : 0x000000, ui_app_name(apps[i]));
        g_retro_start_rect[i][0] = rx;
        g_retro_start_rect[i][1] = iy;
        g_retro_start_rect[i][2] = rw;
        g_retro_start_rect[i][3] = 30;
        iy += 32;
    }
    gfx_fill(x + 36, iy + 4, w - 48, 1, 0x808080);
    gfx_fill(x + 36, iy + 5, w - 48, 1, 0xFFFFFF);

    int py = y + h - 36;
    bool ph = in_rect(g_mouse.x, g_mouse.y, x + 34, py, w - 42, 30);
    if (ph)
        gfx_fill(x + 34, py, w - 42, 30, 0x000080);
    gfx_text(UI_F15, x + 64, py + 3, ph ? 0xFFFFFF : 0x000000, "Завершение сеанса");
    g_retro_power_rect[0] = x + 34;
    g_retro_power_rect[1] = py;
    g_retro_power_rect[2] = w - 42;
    g_retro_power_rect[3] = 30;
}

static void draw_loading_overlay(int x, int y, int w, int h, ui_window_t *win)
{
    if (w <= 40 || h <= 40)
        return;

    uint32_t now = pit_uptime_ms();
    uint32_t el = now - win->load_t0;
    int alpha = 235;
    if (el < 90)
        alpha = (int)(el * 235 / 90);
    else if (el < WIN_LOAD_MS && WIN_LOAD_MS - el < 120)
        alpha = (int)((WIN_LOAD_MS - el) * 235 / 120);
    if (alpha < 0)
        alpha = 0;

    uint32_t bg = g_theme.retro ? 0xFFFFFF : g_theme.content_bg;
    if (g_theme.retro)
        gfx_fill(x, y, w, h, bg);
    else
        gfx_fill_a(x, y, w, h, bg, (uint8_t)alpha);

    int cx = x + w / 2;
    int cy = y + h / 2;
    uint32_t accent = g_theme.retro ? 0x000080 : g_theme.accent;
    uint32_t fg = g_theme.retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = g_theme.retro ? 0x606060 : g_theme.win_dim;
    uint32_t track = g_theme.retro ? 0xC0C0C0 : g_theme.button_bg;
    int phase = (int)((now / 55) % 12);

    if (h > 220)
        ui_icon(win->app, cx - 20, cy - 94, 40);
    gfx_spinner(cx, cy - 30, 24, phase, accent);
    gfx_text_center(UI_F15B, cx, cy + 4, fg, "Загрузка...");

    int prog = (int)(el * 100 / WIN_LOAD_MS);
    if (prog < 0) prog = 0;
    if (prog > 100) prog = 100;
    int bw = w - 80;
    if (bw > 220) bw = 220;
    int bx = cx - bw / 2, by = cy + 30;
    gfx_round(bx, by, bw, 8, 4, track);
    if (prog > 0)
        gfx_round(bx, by, bw * prog / 100, 8, 4, accent);

    const char *stage = prog < 25 ? "Подготовка" :
                        prog < 65 ? "Запуск приложения" : "Отображение интерфейса";
    gfx_text_center(UI_F13, cx, cy + 47, dim, stage);
    gfx_text_center(UI_F13, cx, cy + 65, dim, win->title);
}

static void draw_window(ui_window_t *w)
{
    if (g_theme.retro) {
        if (!w->open || w->minimized)
            return;
        draw_window_retro(w);
        return;
    }
    if (!w->open || w->minimized)
        return;
    int x = w->x, y = w->y, ww = w->w, hh = w->h;
    int r = w->maximized ? 0 : UI_RADIUS;

    if (!w->maximized)
        gfx_shadow(x, y, ww, hh, r, 120);

    corner_t c_tl, c_tr, c_bl, c_br;
    int cs = r + 2;
    if (r > 0) {
        corner_save(&c_tl, x, y, cs);
        corner_save(&c_tr, x + ww - cs, y, cs);
        corner_save(&c_bl, x, y + hh - cs, cs);
        corner_save(&c_br, x + ww - cs, y + hh - cs, cs);
    }

    uint32_t border = g_theme.light ? 0xD7DAE2 : 0x3D3D48;
    if (r > 0)
        gfx_round(x - 1, y - 1, ww + 2, hh + 2, r + 1, border);
    gfx_round(x, y, ww, hh, r, g_theme.win_bg);

    gfx_round(x, y, ww, UI_TITLE_H + r, r, g_theme.title_bg);
    gfx_fill(x + 1, y + UI_TITLE_H, ww - 2, hh - UI_TITLE_H - 1, g_theme.content_bg);

    /* traffic lights */
    int ly = y + UI_TITLE_H / 2;
    static const uint32_t lights[3] = { 0xFF5F57, 0xFEBC2E, 0x28C840 };
    for (int i = 0; i < 3; i++) {
        int lx = x + 18 + i * 20;
        gfx_circle(lx, ly, 6, w->focused ? lights[i] : 0xC8CBD4);
    }

    /* title */
    uint32_t tc = w->focused ? g_theme.win_fg : g_theme.win_dim;
    gfx_text_center(UI_F15B, x + ww / 2, y + (UI_TITLE_H - UI_F15B->cell_h) / 2 + 1,
                    tc, w->title);

    /* content */
    gfx_set_clip(x + 1, y + UI_TITLE_H, x + ww - 1, y + hh - 1);
    app_draw(w->app, w);
    if (w->loading)
        draw_loading_overlay(x + 1, y + UI_TITLE_H, ww - 2, hh - UI_TITLE_H - 1, w);
    gfx_reset_clip();

    if (r > 0) {
        corner_restore(&c_tl, x, y, ww, hh, r);
        corner_restore(&c_tr, x, y, ww, hh, r);
        corner_restore(&c_bl, x, y, ww, hh, r);
        corner_restore(&c_br, x, y, ww, hh, r);
    }
}

/* ---------------------------------------------------------------- */
/* cursor                                                           */
/* ---------------------------------------------------------------- */

static uint32_t g_cs_pixels[32 * 32];
static int g_cs_x, g_cs_y, g_cs_w, g_cs_h;
static bool g_cs_valid;

static const char *g_cursor_rows[18] = {
    "X", "XX", "XWX", "XWWX", "XWWWX", "XWWWWX", "XWWWWWX",
    "XWWWWWWX", "XWWWWWWWX", "XWWWWWWWWX", "XWWWWWWX", "XWWWWX",
    "XWWX", "XWWX", "XWWX", "XWWX", "XWX", "XX",
};

static void draw_cursor(void)
{
    int mx = g_mouse.x, my = g_mouse.y;
    for (int py = 0; py < 18; py++) {
        const char *row = g_cursor_rows[py];
        for (int px = 0; row[px]; px++) {
            if (row[px] == 'X' || row[px] == 'W')
                gfx_pixel_a(mx + px + 1, my + py + 2, 0x000000, 80);
        }
    }
    for (int py = 0; py < 18; py++) {
        const char *row = g_cursor_rows[py];
        for (int px = 0; row[px]; px++) {
            if (row[px] == 'X')
                gfx_pixel(mx + px, my + py, 0x111111);
            else if (row[px] == 'W')
                gfx_pixel(mx + px, my + py, 0xFFFFFF);
        }
    }
}

static void cursor_save(void)
{
    int x = g_mouse.x - 2, y = g_mouse.y - 2;
    int w = 18, h = 24;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g_width) w = g_width - x;
    if (y + h > g_height) h = g_height - y;
    if (w <= 0 || h <= 0) {
        g_cs_valid = false;
        return;
    }
    g_cs_x = x;
    g_cs_y = y;
    g_cs_w = w;
    g_cs_h = h;
    for (int py = 0; py < h; py++) {
        uint32_t *src = g_back + (uint32_t)(y + py) * g_width + (uint32_t)x;
        memcpy(&g_cs_pixels[py * 32], src, (size_t)w * 4);
    }
    g_cs_valid = true;
}

static void cursor_restore(void)
{
    if (!g_cs_valid)
        return;
    for (int py = 0; py < g_cs_h; py++) {
        uint32_t *dst = g_back + (uint32_t)(g_cs_y + py) * g_width + (uint32_t)g_cs_x;
        memcpy(dst, &g_cs_pixels[py * 32], (size_t)g_cs_w * 4);
    }
    g_cs_valid = false;
}

static void cursor_frame(void)
{
    if (!g_cs_valid) {
        render_frame();
        return;
    }
    int ox = g_cs_x, oy = g_cs_y, ow = g_cs_w, oh = g_cs_h;
    cursor_restore();
    cursor_save();
    draw_cursor();
    int x0 = MIN(ox, g_cs_x), y0 = MIN(oy, g_cs_y);
    int x1 = MAX(ox + ow, g_cs_x + g_cs_w);
    int y1 = MAX(oy + oh, g_cs_y + g_cs_h);
    gfx_present_rect(x0, y0, x1 - x0, y1 - y0);
}

/* ---------------------------------------------------------------- */
/* frame                                                             */
/* ---------------------------------------------------------------- */

static void render_frame(void)
{
    memcpy(g_back, g_wallpaper, (size_t)g_width * g_height * 4);
    gfx_set_clip(0, 0, g_width, g_height);

    draw_desktop_icons();
    for (int i = 0; i < g_ui.count; i++)
        draw_window(&g_ui.win[i]);

    gfx_reset_clip();
    if (g_theme.retro) {
        draw_taskbar();
        draw_start_menu_retro();
    } else {
        draw_menubar();
        draw_dropdown();
        draw_dock();
        draw_start_menu();
    }
    cursor_save();
    draw_cursor();

    gfx_present();

    g_ui.dirty = false;
}

/* ---------------------------------------------------------------- */
/* actions                                                           */
/* ---------------------------------------------------------------- */

static void do_action(int act)
{
    switch (act) {
    case ACT_NEW_TERM:
        win_open(APP_TERM);
        break;
    case ACT_CLOSE:
        if (g_ui.focus >= 0)
            win_close(g_ui.focus);
        break;
    case ACT_EXIT_CONSOLE:
        g_gui_exit = true;
        break;
    case ACT_LIGHT:
        theme_set_light(1);
        break;
    case ACT_DARK:
        theme_set_light(0);
        break;
    case ACT_WALLPAPER:
        g_wallpaper_id = (g_wallpaper_id + 1) & 3;
        wallpaper_generate(g_wallpaper_id);
        g_ui.dirty = true;
        break;
    case ACT_MINIMIZE:
        if (g_ui.focus >= 0)
            win_minimize(g_ui.focus);
        break;
    case ACT_MAXIMIZE:
        if (g_ui.focus >= 0)
            win_toggle_max(g_ui.focus);
        break;
    case ACT_ABOUT:
        win_open(APP_ABOUT);
        break;
    case ACT_HELP:
        win_open(APP_ABOUT);
        break;
    default:
        break;
    }
}

static bool handle_dropdown_click(int mx, int my)
{
    if (g_ui.dropdown < 0)
        return false;
    int idx = g_ui.dropdown;
    int x = g_menu_rect[idx][0];
    int y = UI_MENUBAR_H;
    int w = 248;
    for (int i = 0; i < 3; i++) {
        if (!g_menu_items[idx][i])
            continue;
        int iy = y + 5 + i * 32;
        if (in_rect(mx, my, x, iy, w, 30)) {
            if (!g_menu_disabled[idx][i]) {
                g_ui.dropdown = -1;
                do_action(g_menu_actions[idx][i]);
            }
            return true;
        }
    }
    if (!in_rect(mx, my, x, y, w, 3 * 32 + 10)) {
        g_ui.dropdown = -1;
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------- */
/* input                                                             */
/* ---------------------------------------------------------------- */

static void handle_mouse(void)
{
    int mx = g_mouse.x, my = g_mouse.y;

    if (g_ui.dragging && g_mouse.left) {
        ui_window_t *w = &g_ui.win[g_ui.drag_index];
        int tx = mx - g_ui.drag_dx;
        int ty = my - g_ui.drag_dy;
        if (ty < ui_top_offset())
            ty = ui_top_offset();
        if (tx < -w->w + 60)
            tx = -w->w + 60;
        if (tx > g_width - 60)
            tx = g_width - 60;
        w->move_tx16 = tx << 16;
        w->move_ty16 = ty << 16;
        w->moving = true;
        g_ui.dirty = true;
    }

    if (g_mouse.clicked) {
        /* start menu */
        if (g_ui.start_menu && g_theme.retro) {
            int sx = 4, sy = g_height - 36 - 400;
            if (in_rect(mx, my, sx, sy, 300, 400)) {
                static const int apps[6] = { APP_FILES, APP_TERM, APP_EDITOR, APP_CALENDAR, APP_PKG, APP_UPDATE };
                for (int i = 0; i < 6; i++) {
                    if (in_rect(mx, my, g_retro_start_rect[i][0], g_retro_start_rect[i][1],
                                g_retro_start_rect[i][2], g_retro_start_rect[i][3])) {
                        g_ui.start_menu = 0;
                        win_open(apps[i]);
                        return;
                    }
                }
                if (in_rect(mx, my, g_retro_power_rect[0], g_retro_power_rect[1],
                            g_retro_power_rect[2], g_retro_power_rect[3])) {
                    g_ui.start_menu = 0;
                    g_gui_exit = true;
                    return;
                }
                return;
            }
            if (my < g_height - 36) {
                g_ui.start_menu = 0;
                g_ui.dirty = true;
            }
        }
        if (g_ui.start_menu && !g_theme.retro) {
            int sx = (g_width - 600) / 2;
            int sy = g_height - 70 - 14 - 560 - 18;
            if (in_rect(mx, my, sx, sy, 600, 560)) {
                for (int i = 0; i < 6; i++) {
                    if (in_rect(mx, my, g_start_app_rect[i][0], g_start_app_rect[i][1],
                                g_start_app_rect[i][2], g_start_app_rect[i][3])) {
                        static const int apps[6] = { APP_FILES, APP_TERM, APP_EDITOR, APP_CALENDAR, APP_PKG, APP_UPDATE };
                        g_ui.start_menu = 0;
                        win_open(apps[i]);
                        return;
                    }
                }
                for (int i = 0; i < 2; i++) {
                    if (in_rect(mx, my, g_start_rec_rect[i][0], g_start_rec_rect[i][1],
                                g_start_rec_rect[i][2], g_start_rec_rect[i][3])) {
                        g_ui.start_menu = 0;
                        win_open(APP_FILES);
                        return;
                    }
                }
                if (in_rect(mx, my, g_start_power_rect[0], g_start_power_rect[1],
                            g_start_power_rect[2], g_start_power_rect[3])) {
                    g_gui_exit = true;
                    return;
                }
                return;
            }
            g_ui.start_menu = 0;
            g_ui.dirty = true;
        }

        /* dropdown */
        if (g_ui.dropdown >= 0) {
            if (handle_dropdown_click(mx, my))
                return;
        }

        /* menu bar */
        if (!g_theme.retro && my < UI_MENUBAR_H) {
            if (in_rect(mx, my, 8, 2, 70, 26)) {
                g_ui.dropdown = -1;
                g_ui.start_menu = !g_ui.start_menu;
                g_ui.dirty = true;
                return;
            }
            for (int i = 0; i < 5; i++) {
                if (in_rect(mx, my, g_menu_rect[i][0], g_menu_rect[i][1],
                            g_menu_rect[i][2], g_menu_rect[i][3])) {
                    g_ui.dropdown = (g_ui.dropdown == i) ? -1 : i;
                    g_ui.start_menu = 0;
                    g_ui.dirty = true;
                    return;
                }
            }
            if (in_rect(mx, my, g_clock_rect[0], g_clock_rect[1],
                        g_clock_rect[2], g_clock_rect[3])) {
                win_open(APP_SETTINGS);
                return;
            }
            return;
        }

        /* taskbar */
        if (g_theme.retro && my >= g_height - 36) {
            if (in_rect(mx, my, g_task_start_rect[0], g_task_start_rect[1],
                        g_task_start_rect[2], g_task_start_rect[3])) {
                g_ui.start_menu = !g_ui.start_menu;
                g_ui.dirty = true;
                return;
            }
            for (int i = 0; i < g_task_btn_count; i++) {
                if (in_rect(mx, my, g_task_btn_rect[i][0], g_task_btn_rect[i][1],
                            g_task_btn_rect[i][2], g_task_btn_rect[i][3])) {
                    int wi = g_task_btn_win[i];
                    if (g_ui.focus == wi && !g_ui.win[wi].minimized)
                        win_minimize(wi);
                    else {
                        g_ui.win[wi].minimized = false;
                        win_raise(wi);
                    }
                    return;
                }
            }
            return;
        }

        /* dock */
        if (!g_theme.retro && my > g_dock_bar_y - 20 && my < g_dock_bar_y + 78) {
            for (int i = 0; i < g_dock_n; i++) {
                int sx = g_dock_bar_x + 10 + i * g_dock_step;
                if (mx >= sx && mx < sx + g_dock_step) {
                    if (i == 0) {
                        g_ui.start_menu = !g_ui.start_menu;
                    } else {
                        win_open(g_dock_apps[i]);
                    }
                    g_ui.dirty = true;
                    return;
                }
            }
        }

        /* windows, front to back */
        for (int i = g_ui.count - 1; i >= 0; i--) {
            ui_window_t *w = &g_ui.win[i];
            if (!w->open || w->minimized)
                continue;
            if (!in_rect(mx, my, w->x, w->y, w->w, w->h))
                continue;

            if (g_ui.focus != i)
                win_raise(i);
            w = &g_ui.win[g_ui.focus];
            if (my < w->y + ui_title_h()) {
                if (g_theme.retro) {
                    int rb[3][4];
                    retro_buttons(w, rb);
                    for (int k = 0; k < 3; k++) {
                        if (in_rect(mx, my, rb[k][0], rb[k][1], rb[k][2], rb[k][3])) {
                            if (k == 0)
                                win_minimize(g_ui.focus);
                            else if (k == 1)
                                win_toggle_max(g_ui.focus);
                            else
                                win_close(g_ui.focus);
                            return;
                        }
                    }
                } else {
                    int ly = w->y + ui_title_h() / 2;
                    if (my > ly - 12 && my < ly + 12) {
                        for (int k = 0; k < 3; k++) {
                            int lx = w->x + 18 + k * 20;
                            if (mx > lx - 12 && mx < lx + 12) {
                                if (k == 0)
                                    win_close(g_ui.focus);
                                else if (k == 1)
                                    win_minimize(g_ui.focus);
                                else
                                    win_toggle_max(g_ui.focus);
                                return;
                            }
                        }
                    }
                    if (mx < w->x + 78)
                        return; /* avoid dragging by the lights */
                }
                if (g_mouse.double_click) {
                    win_toggle_max(g_ui.focus);
                    return;
                }
                win_finish_anim(w);
                g_ui.dragging = true;
                g_ui.drag_index = g_ui.focus;
                g_ui.drag_dx = mx - w->x;
                g_ui.drag_dy = my - w->y;
                w->move_px16 = w->x << 16;
                w->move_py16 = w->y << 16;
                w->move_tx16 = w->move_px16;
                w->move_ty16 = w->move_py16;
                w->moving = false;
                g_ui.dirty = true;
                return;
            }

            if (w->loading) {
                g_ui.dirty = true;
                return;
            }
            app_click(w->app, w, mx, my, g_mouse.double_click);
            g_ui.dirty = true;
            return;
        }

        /* desktop icons */
        for (int i = 0; i < 4; i++) {
            if (in_rect(mx, my, g_desk_rect[i][0], g_desk_rect[i][1],
                        g_desk_rect[i][2], g_desk_rect[i][3])) {
                g_desk_sel = i;
                if (g_mouse.double_click) {
                    if (g_desk_apps[i] == 91)
                        win_open(APP_ABOUT);
                    else if (g_desk_apps[i] == APP_TERM)
                        win_open(APP_TERM);
                    else if (g_desk_apps[i] == APP_BROWSER)
                        win_open(APP_BROWSER);
                    else
                        win_open(APP_FILES);
                }
                g_ui.dirty = true;
                return;
            }
        }
        g_desk_sel = -1;
        g_ui.dirty = true;
    }

    if (g_mouse.released && g_ui.dragging) {
        g_ui.dragging = false;
        ui_window_t *w = &g_ui.win[g_ui.drag_index];
        if ((g_mouse.y <= 6 || g_mouse.x <= 6 || g_mouse.x >= g_width - 6) && !w->maximized)
            win_toggle_max(g_ui.drag_index);
        g_ui.dirty = true;
    }
}

static void handle_key(key_event_t *ev)
{
    if (ev->ctrl && (ev->code == KEY_ESC || ev->code == 27)) {
        g_ui.start_menu = !g_ui.start_menu;
        g_ui.dirty = true;
        return;
    }
    if (ev->code == KEY_ESC || ev->code == 27) {
        if (g_ui.start_menu || g_ui.dropdown >= 0) {
            g_ui.start_menu = 0;
            g_ui.dropdown = -1;
            g_ui.dirty = true;
            return;
        }
    }
    if (ev->alt && !ev->ctrl && (ev->code == 9 || ev->code == '\t')) {
        if (g_ui.count > 1) {
            int idx = g_ui.focus;
            for (int n = 0; n < UI_MAX_WINDOWS; n++) {
                idx++;
                if (idx >= g_ui.count)
                    idx = 0;
                if (g_ui.win[idx].open && !g_ui.win[idx].minimized)
                    break;
            }
            if (idx >= 0 && idx < g_ui.count && g_ui.win[idx].open &&
                !g_ui.win[idx].minimized && idx != g_ui.focus)
                win_raise(idx);
        }
        return;
    }
    if (ev->ctrl && ev->alt &&
        (ev->code == KEY_LEFT || ev->code == KEY_RIGHT)) {
        if (g_ui.focus >= 0)
            win_snap(g_ui.focus, ev->code == KEY_LEFT ? 0 : 1);
        return;
    }
    if (ev->ctrl && ev->alt) {
        switch (ev->ch) {
        case 't': case 'T': win_open(APP_TERM); return;
        case 'f': case 'F': win_open(APP_FILES); return;
        case 'c': case 'C': win_open(APP_CALC); return;
        case 's': case 'S': win_open(APP_SETTINGS); return;
        case 'a': case 'A': win_open(APP_ABOUT); return;
        case 'b': case 'B': win_open(APP_BROWSER); return;
        case 'e': case 'E': win_open(APP_EDITOR); return;
        case 'k': case 'K': win_open(APP_CALENDAR); return;
        case 'u': case 'U': win_open(APP_UPDATE); return;
        case 'n': case 'N': win_open(APP_TASKS); return;
        case 'i': case 'I': win_open(APP_NOTES); return;
        case 'g': case 'G': win_open(APP_SNAKE); return;
        case 'h': case 'H': win_open(APP_HELP); return;
        case 'r': case 'R': win_open(APP_RES); return;
        case 'p': case 'P': win_open(APP_PKG); return;
        case 'm': case 'M': g_ui.start_menu = !g_ui.start_menu; g_ui.dirty = true; return;
        case 'z': case 'Z':
            if (g_ui.focus >= 0) win_toggle_max(g_ui.focus);
            return;
        case 'x': case 'X':
            if (g_ui.focus >= 0) win_minimize(g_ui.focus);
            return;
        case 'd': case 'D': theme_set_mode((g_theme_mode + 1) % 3); return;
        case 'w': case 'W':
            g_wallpaper_id = (g_wallpaper_id + 1) & 3;
            wallpaper_generate(g_wallpaper_id);
            g_ui.dirty = true;
            return;
        default: break;
        }
    }
    if (ev->ctrl && ev->alt && (ev->ch == 'q' || ev->ch == 'Q')) {
        if (g_ui.focus >= 0)
            win_close(g_ui.focus);
        return;
    }
    if (g_ui.focus >= 0) {
        ui_window_t *w = &g_ui.win[g_ui.focus];
        if (w->open && !w->minimized && !w->loading)
            app_key(w->app, w, ev);
        g_ui.dirty = true;
    }
}

/* ---------------------------------------------------------------- */
/* entry                                                             */
/* ---------------------------------------------------------------- */

void ui_splash(void)
{
    int cx = g_width / 2;
    int phase = 0;
    uint32_t start = pit_uptime_ms();

    gfx_set_text_aa(g_theme.retro ? 0 : 1);

    while (pit_uptime_ms() - start < 650) {
        if (g_theme.retro) {
            gfx_fill(0, 0, g_width, g_height, 0x008080);
            int px = cx - 260, py = 190, pw = 520, ph = 270;
            gfx_fill(px, py, pw, ph, 0xC0C0C0);
            gfx_bevel(px, py, pw, ph, 1);
            gfx_outline(px, py, pw, ph, 0x000000);
            gfx_text_center(UI_PIXEL_F, cx, py + 34, 0x000000, "XTXOS 0.4");
            gfx_text_center(UI_F13, cx, py + 72, 0x000000,
                            "Запуск графической оболочки...");
            gfx_spinner(cx, py + 150, 28, phase, 0x000080);
        } else {
            gfx_vgrad(0, 0, g_width, g_height, 0x060A14, 0x101A2E);
            gfx_circle_a(cx - 260, 200, 240, 0x1E4FA8, 45);
            gfx_circle_a(cx + 280, 340, 260, 0x6B3FA8, 35);

            int mark = 92;
            int mx = cx - mark / 2, my = 150;
            gfx_round(mx, my, mark, mark, 22, 0x2F6BFF);
            gfx_round_a(mx, my, mark, mark / 2, 22, 0x5C8DFF, 160);
            for (int i = -2; i <= 2; i++) {
                gfx_line(mx + 22 + i, my + 22, mx + mark - 22 + i,
                         my + mark - 22, 0xFFFFFF);
                gfx_line(mx + mark - 22 + i, my + 22, mx + 22 + i,
                         my + mark - 22, 0xFFFFFF);
            }

            gfx_text_center(&font_ui22b, cx, my + mark + 26, 0xF2F5FA, "XTXOS");
            gfx_text_center(&font_ui13, cx, my + mark + 62, 0x8FA3C4,
                            "0.4  ·  графическая оболочка");
            gfx_spinner(cx, my + mark + 126, 30, phase, 0x2F6BFF);
            gfx_text_center(&font_ui13, cx, my + mark + 176, 0x5F7090,
                            "Запуск рабочего стола...");
        }
        gfx_present();
        pit_sleep_ms(45);
        phase = (phase + 1) % 12;
    }
}

void gui_run(boot_info_t *bi)
{
    g_ui_boot = bi;
    theme_apply();
    if (g_theme_mode == 2)
        wallpaper_generate_retro();
    else
        wallpaper_generate(g_wallpaper_id);

    memset(&g_ui, 0, sizeof(g_ui));
    g_ui.focus = -1;
    g_ui.dropdown = -1;
    g_ui.start_menu = 0;
    g_ui.hover_dock = -1;

    ui_time_string(g_clock, sizeof(g_clock));
    g_last_clock_sec = pit_uptime_ms() / 1000;
    g_gui_exit = false;

    ui_splash();
    render_frame();

    while (!g_gui_exit) {
        mouse_poll();
        bool mouse_dirty = g_mouse.moved || g_mouse.clicked || g_mouse.released;
        if (mouse_dirty)
            handle_mouse();

        key_event_t ev;
        bool key_dirty = false;
        while (keyboard_poll(&ev)) {
            handle_key(&ev);
            key_dirty = true;
        }

        uint32_t sec = pit_uptime_ms() / 1000;
        if (sec != g_last_clock_sec) {
            g_last_clock_sec = sec;
            char t[32];
            ui_time_string(t, sizeof(t));
            if (strcmp(t, g_clock) != 0) {
                strcpy(g_clock, t);
                g_ui.dirty = true;
            }
        }

        ui_animate_tick();

        if (g_ui.dirty || key_dirty || g_ui.dragging)
            render_frame();
        else if (mouse_dirty || g_mouse.moved)
            cursor_frame();

        hlt();
    }

    g_gui_exit = false;
}
