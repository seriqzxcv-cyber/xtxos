#include "ui.h"
#include "gfx.h"
#include "string.h"
#include "pit.h"
#include "pkg.h"

/*
 * Packages application.
 *
 * A compact apt-like GUI: repository browser with search and filters, a
 * details pane (description, deps, sizes, files), install/remove/upgrade
 * actions with an animated progress card and a transaction log.
 */

#define PKGUI_MS      1100
#define PKGUI_ROWS    PKG_MAX_PACKAGES

enum {
    PF_ALL = 0,
    PF_INSTALLED,
    PF_UPDATES,
    PF_COUNT,
};

typedef struct pkg_app_state {
    int filter;
    int selected;                 /* index in g_packages */
    int scroll;
    int rows_fit;
    char search[48];
    int search_len;
    bool editing;

    int visible[PKG_MAX_PACKAGES];
    int visible_count;
    int row_rect[PKGUI_ROWS][4];
    int slot_pkg[PKGUI_ROWS];
    int tab_rect[PF_COUNT][4];
    int search_rect[4];
    int update_rect[4];
    int action_rect[4];
    int up_rect[4];
    int down_rect[4];

    char status[3072];
    int busy;                     /* 0 none, 1 install, 2 remove, 3 upgrade, 4 index */
    int busy_index;
    uint32_t busy_t0;
} pkg_app_state_t;

static pkg_app_state_t g_pa;

/* ---------------------------------------------------------------- */
/* helpers                                                           */
/* ---------------------------------------------------------------- */

static bool in_rect(int mx, int my, int x, int y, int w, int h)
{
    return mx >= x && my >= y && mx < x + w && my < y + h;
}

static void append_str(char *buf, size_t cap, const char *s)
{
    size_t n = strlen(buf);
    while (*s && n + 1 < cap)
        buf[n++] = *s++;
    buf[n] = 0;
}

static bool contains_ci(const char *hay, const char *needle)
{
    if (!needle || !*needle)
        return true;
    for (; *hay; hay++) {
        const char *h = hay, *n = needle;
        while (*h && *n) {
            char a = *h, b = *n;
            if (a >= 'A' && a <= 'Z')
                a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z')
                b = (char)(b + 32);
            if (a != b)
                break;
            h++;
            n++;
        }
        if (!*n)
            return true;
    }
    return false;
}

static int wrap_text_local(const font_t *f, int x, int y, int maxw,
                           uint32_t color, const char *text, int max_lines)
{
    int cx = x, cy = y, lines = 0;
    while (*text && lines < max_lines) {
        uint32_t cp = utf8_decode(&text);
        if (cp == '\n') {
            cx = x;
            cy += f->cell_h;
            lines++;
            continue;
        }
        int w = gfx_char_w(f, cp);
        if (cx + w > x + maxw) {
            cx = x;
            cy += f->cell_h;
            lines++;
            if (lines >= max_lines)
                break;
        }
        char u[8];
        int n = utf8_encode(cp, u);
        u[n] = 0;
        gfx_text(f, cx, cy, color, u);
        cx += w;
    }
    return cy + f->cell_h;
}

static void fmt_size(uint32_t kb, char *buf, size_t cap)
{
    if (kb >= 1024)
        ksnprintf(buf, cap, "%u.%u МБ", kb / 1024, (kb % 1024) * 10 / 1024);
    else
        ksnprintf(buf, cap, "%u КБ", kb);
}

static int pkg_icon(package_t *p)
{
    if (!p)
        return APP_PKG;
    if (p->app >= 0)
        return p->app;
    if (strcmp(p->name, "python") == 0 || strcmp(p->name, "nano") == 0 ||
        strcmp(p->name, "vim") == 0 || strcmp(p->name, "curl") == 0 ||
        strcmp(p->name, "htop") == 0)
        return APP_TERM;
    if (strcmp(p->name, "git") == 0 || strcmp(p->name, "xtx-sdk") == 0)
        return APP_FILES;
    if (strcmp(p->name, "fonts-extra") == 0 ||
        strcmp(p->name, "theme-retro") == 0)
        return APP_SETTINGS;
    if (strcmp(p->name, "xtx-games") == 0)
        return APP_CALC;
    return APP_PKG;
}

static bool matches_filter(package_t *p)
{
    if (g_pa.filter == PF_INSTALLED && !p->installed)
        return false;
    if (g_pa.filter == PF_UPDATES && !pkg_upgradable(p))
        return false;
    if (g_pa.search[0] &&
        !contains_ci(p->name, g_pa.search) &&
        !contains_ci(p->summary, g_pa.search) &&
        !contains_ci(p->description, g_pa.search))
        return false;
    return true;
}

static void build_visible(void)
{
    g_pa.visible_count = 0;
    for (int i = 0; i < pkg_count() && g_pa.visible_count < PKG_MAX_PACKAGES; i++) {
        package_t *p = pkg_at(i);
        if (matches_filter(p))
            g_pa.visible[g_pa.visible_count++] = i;
    }

    int max_scroll = g_pa.visible_count - g_pa.rows_fit;
    if (max_scroll < 0)
        max_scroll = 0;
    if (g_pa.scroll > max_scroll)
        g_pa.scroll = max_scroll;
}

static void select_first_visible(void)
{
    if (g_pa.visible_count > 0) {
        g_pa.selected = g_pa.visible[0];
        g_pa.scroll = 0;
    }
}

static void ensure_selected_visible(void)
{
    int pos = -1;
    for (int i = 0; i < g_pa.visible_count; i++)
        if (g_pa.visible[i] == g_pa.selected)
            pos = i;
    if (pos < 0) {
        select_first_visible();
        return;
    }
    int rows = g_pa.rows_fit > 0 ? g_pa.rows_fit : 1;
    if (pos < g_pa.scroll)
        g_pa.scroll = pos;
    if (pos >= g_pa.scroll + rows)
        g_pa.scroll = pos - rows + 1;
}

/* ---------------------------------------------------------------- */
/* actions                                                           */
/* ---------------------------------------------------------------- */

static void start_action(int mode, int index)
{
    if (g_pa.busy)
        return;
    g_pa.busy = mode;
    g_pa.busy_index = index;
    g_pa.busy_t0 = pit_uptime_ms();
    g_pa.status[0] = 0;
    g_pa.editing = false;
    g_ui.dirty = true;
}

static void action_for_selected(void)
{
    package_t *p = pkg_at(g_pa.selected);
    if (!p)
        return;
    if (pkg_upgradable(p))
        start_action(3, g_pa.selected);
    else if (p->installed) {
        if (!p->essential)
            start_action(2, g_pa.selected);
    } else {
        start_action(1, g_pa.selected);
    }
}

static void copy_status(const char *msg)
{
    strncpy(g_pa.status, msg ? msg : "", sizeof(g_pa.status) - 1);
    g_pa.status[sizeof(g_pa.status) - 1] = 0;
}

bool pkg_app_tick(void)
{
    if (!g_pa.busy)
        return false;
    if (pit_uptime_ms() - g_pa.busy_t0 < PKGUI_MS)
        return true;

    char msg[3072];
    msg[0] = 0;
    package_t *p = pkg_at(g_pa.busy_index);

    switch (g_pa.busy) {
    case 1:
        if (p)
            pkg_install(p->name, msg, sizeof(msg));
        break;
    case 2:
        if (p)
            pkg_remove(p->name, msg, sizeof(msg));
        break;
    case 3:
        if (p)
            pkg_install(p->name, msg, sizeof(msg));
        break;
    case 4:
        pkg_update_repos(msg, sizeof(msg));
        break;
    default:
        break;
    }

    copy_status(msg);
    g_pa.busy = 0;
    g_ui.dirty = true;
    return true;
}

/* ---------------------------------------------------------------- */
/* drawing                                                           */
/* ---------------------------------------------------------------- */

static void draw_action_button(int x, int y, int w, int h, package_t *p,
                               int retro, uint32_t accent)
{
    const char *label = "Установить";
    bool disabled = false;
    uint32_t fill = accent;

    if (pkg_upgradable(p)) {
        label = "Обновить";
        fill = 0xE5A50A;
    } else if (p->installed) {
        if (p->essential) {
            label = "Системный пакет";
            disabled = true;
        } else {
            label = "Удалить";
            fill = 0xD9534F;
        }
    }

    bool hover = !g_pa.busy && !disabled &&
                 in_rect(g_mouse.x, g_mouse.y, x, y, w, h);
    if (hover)
        fill = gfx_blend(fill, 0xFFFFFF, 34);

    g_pa.action_rect[0] = disabled ? 0 : x;
    g_pa.action_rect[1] = y;
    g_pa.action_rect[2] = disabled ? 0 : w;
    g_pa.action_rect[3] = h;

    if (retro) {
        gfx_fill(x, y, w, h, disabled ? 0xC0C0C0 : 0xC0C0C0);
        gfx_bevel(x, y, w, h, hover ? 0 : 1);
        gfx_outline(x, y, w, h, 0x000000);
        gfx_text_center(UI_F15B, x + w / 2, y + 9,
                        disabled ? 0x707070 : 0x000000, label);
    } else {
        gfx_round(x, y, w, h, 10, disabled ? g_theme.button_bg : fill);
        gfx_text_center(UI_F15B, x + w / 2, y + 9,
                        disabled ? g_theme.win_dim : 0xFFFFFF, label);
    }
}

static void draw_details(int x, int y, int w, int h, int retro)
{
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;
    uint32_t accent = retro ? 0x000080 : g_theme.accent;

    if (retro) {
        gfx_fill(x, y, w, h, 0xC0C0C0);
        gfx_bevel(x, y, w, h, 1);
        gfx_outline(x, y, w, h, 0x000000);
    } else {
        gfx_round(x, y, w, h, 12, g_theme.panel_bg);
    }

    package_t *p = pkg_at(g_pa.selected);
    if (!p) {
        gfx_text_center(UI_F13, x + w / 2, y + h / 2, dim, "Нет пакетов");
        return;
    }

    ui_icon(pkg_icon(p), x + 18, y + 16, 44);
    gfx_text(UI_F15B, x + 74, y + 14, fg, p->name);
    char meta[96];
    ksnprintf(meta, sizeof(meta), "%s · %s",
              p->installed ? (p->installed_version ? p->installed_version
                                                    : p->version)
                           : p->version,
              p->repo);
    gfx_text(UI_F13, x + 74, y + 38, dim, meta);

    if (pkg_upgradable(p)) {
        char upd[96];
        ksnprintf(upd, sizeof(upd), "Доступно обновление %s → %s",
                  p->installed_version, p->version);
        gfx_text(UI_F13, x + 18, y + 70, 0xE5A50A, upd);
    } else if (p->installed) {
        gfx_text(UI_F13, x + 18, y + 70, 0x30D158, "Установлен");
    } else {
        gfx_text(UI_F13, x + 18, y + 70, dim, "Не установлен");
    }

    wrap_text_local(UI_F13, x + 18, y + 92, w - 36, fg, p->description, 4);

    char deps[160];
    deps[0] = 0;
    if (p->dep_count == 0) {
        strcpy(deps, "нет");
    } else {
        for (int i = 0; i < p->dep_count; i++) {
            if (i)
                append_str(deps, sizeof(deps), ", ");
            append_str(deps, sizeof(deps), p->deps[i]);
        }
    }
    char dep_line[220];
    ksnprintf(dep_line, sizeof(dep_line), "Зависимости: %s", deps);
    gfx_text(UI_F13, x + 18, y + 172, dim, dep_line);

    char size[32], dl[32];
    fmt_size(p->size_kb, size, sizeof(size));
    fmt_size(p->download_kb, dl, sizeof(dl));
    char meta2[160];
    ksnprintf(meta2, sizeof(meta2), "%s · загрузка %s · файлов: %u",
              size, dl, p->file_count);
    gfx_text(UI_F13, x + 18, y + 192, dim, meta2);

    draw_action_button(x + 18, y + h - 50, w - 36, 36, p, retro, accent);
}

static void draw_list(int x, int y, int w, int h, int retro)
{
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;
    int scroll_w = 22;
    int row_w = w - scroll_w - 4;
    int rh = 48;

    g_pa.rows_fit = h / rh;
    if (g_pa.rows_fit < 1)
        g_pa.rows_fit = 1;
    build_visible();
    ensure_selected_visible();

    for (int slot = 0; slot < g_pa.rows_fit; slot++) {
        int vi = g_pa.scroll + slot;
        if (vi >= g_pa.visible_count)
            break;
        int pi = g_pa.visible[vi];
        package_t *p = pkg_at(pi);
        int ry = y + slot * rh;
        bool sel = pi == g_pa.selected;

        g_pa.row_rect[slot][0] = x;
        g_pa.row_rect[slot][1] = ry;
        g_pa.row_rect[slot][2] = row_w;
        g_pa.row_rect[slot][3] = rh - 4;
        g_pa.slot_pkg[slot] = pi;

        if (retro) {
            gfx_fill(x, ry, row_w, rh - 4, 0xC0C0C0);
            if (sel) {
                gfx_fill(x, ry, row_w, rh - 4, 0x000080);
                gfx_text(UI_F15B, x + 52, ry + 5, 0xFFFFFF, p->name);
            } else {
                gfx_bevel(x, ry, row_w, rh - 4, 1);
                gfx_outline(x, ry, row_w, rh - 4, 0x000000);
                gfx_text(UI_F15B, x + 52, ry + 5, 0x000000, p->name);
            }
        } else {
            if (sel)
                gfx_round(x, ry, row_w, rh - 4, 9, g_theme.active_bg);
            else if (vi & 1)
                gfx_round(x, ry, row_w, rh - 4, 9, g_theme.panel_bg);
            gfx_text(UI_F15B, x + 52, ry + 5, fg, p->name);
        }

        ui_icon(pkg_icon(p), x + 10, ry + 8, 32);

        char sub[96];
        ksnprintf(sub, sizeof(sub), "%s · %s",
                  p->installed ? (p->installed_version ? p->installed_version
                                                        : p->version)
                               : p->version,
                  p->repo);
        gfx_text(UI_F13, x + 52, ry + 26, sel && retro ? 0xD0D0FF : dim, sub);

        const char *state;
        uint32_t color;
        if (pkg_upgradable(p)) {
            state = "обновление";
            color = 0xE5A50A;
        } else if (p->installed) {
            state = "установлен";
            color = 0x30D158;
        } else {
            state = "не установлен";
            color = dim;
        }
        gfx_text_right(UI_F13, x + row_w - 10, ry + 5, color, state);

        char sz[32];
        fmt_size(p->size_kb, sz, sizeof(sz));
        gfx_text_right(UI_F13, x + row_w - 10, ry + 26, dim, sz);
    }

    if (g_pa.visible_count == 0) {
        gfx_text_center(UI_F13, x + row_w / 2, y + 40, dim,
                        "Ничего не найдено");
    }

    /* scrollbar with mouse-friendly arrows */
    int sx = x + w - scroll_w;
    int arrow = 18;
    g_pa.up_rect[0] = sx;
    g_pa.up_rect[1] = y;
    g_pa.up_rect[2] = scroll_w;
    g_pa.up_rect[3] = arrow;
    g_pa.down_rect[0] = sx;
    g_pa.down_rect[1] = y + h - arrow;
    g_pa.down_rect[2] = scroll_w;
    g_pa.down_rect[3] = arrow;

    bool show = g_pa.visible_count > g_pa.rows_fit;
    if (show) {
        if (retro) {
            gfx_fill(sx, y, scroll_w, h, 0xC0C0C0);
            gfx_bevel(sx, y, scroll_w, arrow, 1);
            gfx_bevel(sx, y + h - arrow, scroll_w, arrow, 1);
        } else {
            gfx_round(sx, y, scroll_w, arrow, 6, g_theme.button_bg);
            gfx_round(sx, y + h - arrow, scroll_w, arrow, 6, g_theme.button_bg);
        }
        gfx_text_center(UI_F13, sx + scroll_w / 2, y + 1, fg, "^");
        gfx_text_center(UI_F13, sx + scroll_w / 2, y + h - arrow + 1, fg, "v");

        int track_y = y + arrow + 2;
        int track_h = h - 2 * arrow - 4;
        if (track_h > 8) {
            gfx_fill(sx + 8, track_y, 6, track_h, g_theme.border);
            int max_scroll = g_pa.visible_count - g_pa.rows_fit;
            int thumb_h = track_h * g_pa.rows_fit / g_pa.visible_count;
            if (thumb_h < 16)
                thumb_h = 16;
            if (thumb_h > track_h)
                thumb_h = track_h;
            int thumb_y = track_y;
            if (max_scroll > 0)
                thumb_y += (track_h - thumb_h) * g_pa.scroll / max_scroll;
            gfx_fill(sx + 7, thumb_y, 8, thumb_h,
                     retro ? 0x000080 : (g_theme.retro ? 0x000080 : g_theme.accent));
        }
    }
}

static void draw_progress(int cx, int cy, int cw, int ch, int retro)
{
    gfx_fill_a(cx, cy, cw, ch, 0x000000, 120);

    int w = 430, h = 252;
    int x = cx + (cw - w) / 2;
    int y = cy + (ch - h) / 2;
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;
    uint32_t accent = retro ? 0x000080 : g_theme.accent;

    if (retro) {
        gfx_fill(x, y, w, h, 0xC0C0C0);
        gfx_bevel(x, y, w, h, 1);
        gfx_outline(x, y, w, h, 0x000000);
    } else {
        gfx_shadow(x + 10, y + 14, w, h, 16, 120);
        gfx_round(x, y, w, h, 16, g_theme.panel_bg);
        gfx_round(x, y, w, 1, 1, g_theme.border);
    }

    package_t *p = pkg_at(g_pa.busy_index);
    const char *title = "Установка пакета";
    if (g_pa.busy == 2)
        title = "Удаление пакета";
    else if (g_pa.busy == 3)
        title = "Обновление пакета";
    else if (g_pa.busy == 4)
        title = "Обновление индексов";

    if (g_pa.busy == 4)
        ui_icon(APP_PKG, x + w / 2 - 22, y + 24, 44);
    else if (p)
        ui_icon(pkg_icon(p), x + w / 2 - 22, y + 24, 44);

    gfx_text_center(UI_F15B, x + w / 2, y + 78, fg, title);
    if (p && g_pa.busy != 4)
        gfx_text_center(UI_F13, x + w / 2, y + 100, dim, p->name);

    int prog = (int)((pit_uptime_ms() - g_pa.busy_t0) * 100 / PKGUI_MS);
    if (prog < 0) prog = 0;
    if (prog > 100) prog = 100;

    gfx_spinner(x + w / 2, y + 138, 17,
                (int)((pit_uptime_ms() / 55) % 12), accent);

    int bw = 300, bx = x + (w - bw) / 2, by = y + 172;
    uint32_t track = retro ? 0xC0C0C0 : g_theme.button_bg;
    gfx_round(bx, by, bw, 8, 4, track);
    if (prog > 0)
        gfx_round(bx, by, bw * prog / 100, 8, 4, accent);

    const char *stage = "Подготовка";
    if (g_pa.busy == 1) {
        stage = prog < 22 ? "Чтение списков пакетов" :
                prog < 42 ? "Разрешение зависимостей" :
                prog < 64 ? "Загрузка пакета" :
                prog < 86 ? "Распаковка файлов" : "Настройка и триггеры";
    } else if (g_pa.busy == 2) {
        stage = prog < 30 ? "Проверка зависимостей" :
                prog < 66 ? "Удаление файлов" :
                prog < 90 ? "Обновление базы" : "Очистка";
    } else if (g_pa.busy == 3) {
        stage = prog < 28 ? "Searching for updates" :
                prog < 56 ? "Загрузка архива" :
                prog < 82 ? "Распаковка файлов" : "Настройка пакета";
    } else if (g_pa.busy == 4) {
        stage = prog < 34 ? "Получение InRelease" :
                prog < 70 ? "Чтение списков пакетов" : "Обновление кэша";
    }
    if (strstr(stage, "Searching"))
        stage = "Поиск обновлений";
    gfx_text_center(UI_F13, x + w / 2, by + 20, dim, stage);

    char pct[16];
    ksnprintf(pct, sizeof(pct), "%d%%", prog);
    gfx_text_center(UI_F13, x + w / 2, by + 42, fg, pct);
}

void pkg_app_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;
    uint32_t accent = retro ? 0x000080 : g_theme.accent;

    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);

    /* header */
    gfx_text(UI_F22B, cx + 24, cy + 16, fg, "Пакеты");
    char subtitle[190];
    ksnprintf(subtitle, sizeof(subtitle),
              "Менеджер пакетов · установлено %d из %d · обновлений %d",
              pkg_installed_count(), pkg_count(), pkg_upgradable_count());
    gfx_text(UI_F13, cx + 24, cy + 46, dim, subtitle);

    int uw = 156, uh = 30, ux = cx + cw - uw - 24, uy = cy + 18;
    g_pa.update_rect[0] = ux;
    g_pa.update_rect[1] = uy;
    g_pa.update_rect[2] = uw;
    g_pa.update_rect[3] = uh;
    bool uhov = !g_pa.busy && in_rect(g_mouse.x, g_mouse.y, ux, uy, uw, uh);
    if (retro) {
        gfx_fill(ux, uy, uw, uh, 0xC0C0C0);
        gfx_bevel(ux, uy, uw, uh, uhov ? 0 : 1);
        gfx_outline(ux, uy, uw, uh, 0x000000);
        gfx_text_center(UI_F13, ux + uw / 2, uy + 7, 0x000000, "Обновить списки");
    } else {
        gfx_round(ux, uy, uw, uh, 8,
                  uhov ? gfx_blend(g_theme.button_bg, 0xFFFFFF, 25)
                       : g_theme.button_bg);
        gfx_text_center(UI_F13, ux + uw / 2, uy + 7, fg, "Обновить списки");
    }

    /* search */
    int sx = cx + 24, sy = cy + 78, sw = cw - 48, sh = 34;
    g_pa.search_rect[0] = sx;
    g_pa.search_rect[1] = sy;
    g_pa.search_rect[2] = sw;
    g_pa.search_rect[3] = sh;
    if (retro) {
        gfx_fill(sx, sy, sw, sh, 0xFFFFFF);
        gfx_bevel(sx, sy, sw, sh, 0);
        gfx_outline(sx, sy, sw, sh, 0x000000);
    } else {
        gfx_round(sx, sy, sw, sh, 9, g_theme.border);
        gfx_round(sx + 1, sy + 1, sw - 2, sh - 2, 8, g_theme.panel_bg);
    }
    gfx_set_clip(sx + 10, sy, sx + sw - 10, sy + sh);
    if (g_pa.search[0] || g_pa.editing) {
        gfx_text(UI_F13, sx + 10, sy + 7, fg, g_pa.search);
        if (g_pa.editing) {
            int tw = gfx_text_w(UI_F13, g_pa.search);
            if (((pit_uptime_ms() / 530) & 1) == 0)
                gfx_fill(sx + 11 + tw, sy + 7, 1, 18, fg);
        }
    } else {
        gfx_text(UI_F13, sx + 10, sy + 7, dim,
                 "Поиск по имени или описанию (нажмите, чтобы ввести)");
    }
    gfx_reset_clip();

    /* filter tabs */
    int tx = cx + 24, ty = cy + 122;
    static const char *tab_names[PF_COUNT] = {
        "Все", "Установленные", "Обновления"
    };
    int counts[PF_COUNT] = { pkg_count(), pkg_installed_count(),
                             pkg_upgradable_count() };
    for (int i = 0; i < PF_COUNT; i++) {
        char label[48];
        ksnprintf(label, sizeof(label), "%s · %d", tab_names[i], counts[i]);
        int tw = gfx_text_w(UI_F13, label) + 24;
        g_pa.tab_rect[i][0] = tx;
        g_pa.tab_rect[i][1] = ty;
        g_pa.tab_rect[i][2] = tw;
        g_pa.tab_rect[i][3] = 28;
        bool active = g_pa.filter == i;
        if (retro) {
            gfx_fill(tx, ty, tw, 28, 0xC0C0C0);
            gfx_bevel(tx, ty, tw, 28, active ? 0 : 1);
            gfx_outline(tx, ty, tw, 28, 0x000000);
            gfx_text_center(UI_F13, tx + tw / 2, ty + 6,
                            active ? 0x000080 : 0x000000, label);
        } else {
            gfx_round(tx, ty, tw, 28, 8,
                      active ? accent : g_theme.panel_bg);
            gfx_text_center(UI_F13, tx + tw / 2, ty + 6,
                            active ? 0xFFFFFF : dim, label);
        }
        tx += tw + 8;
    }


    /* list + details + log */
    int list_x = cx + 24;
    int list_w = cw * 54 / 100;
    int list_y = cy + 166;
    int footer_y = cy + ch - 20;
    int log_h = 84;
    int log_y = footer_y - log_h - 8;
    int list_h = log_y - 10 - list_y;
    if (list_h < 80)
        list_h = 80;

    draw_list(list_x, list_y, list_w, list_h, retro);

    int det_x = list_x + list_w + 14;
    int det_w = cx + cw - 24 - det_x;
    draw_details(det_x, list_y, det_w, list_h, retro);

    /* transaction log */
    int log_x = cx + 24, log_w = cw - 48;
    if (retro) {
        gfx_fill(log_x, log_y, log_w, log_h, 0xC0C0C0);
        gfx_bevel(log_x, log_y, log_w, log_h, 0);
        gfx_outline(log_x, log_y, log_w, log_h, 0x000000);
    } else {
        gfx_round(log_x, log_y, log_w, log_h, 9, g_theme.panel_bg);
    }

    const char *text = g_pa.status[0] ? g_pa.status :
        "Готово. Выберите пакет слева; apt install <имя> делает то же из терминала.";
    int lines = 1;
    for (const char *s = text; *s; s++)
        if (*s == '\n')
            lines++;
    int show_lines = 4;
    int skip = lines > show_lines ? lines - show_lines : 0;
    int ln = 0;
    const char *p = text;
    gfx_set_clip(log_x + 10, log_y + 2, log_x + log_w - 10, log_y + log_h - 2);
    while (*p && ln < lines) {
        const char *e = strchr(p, '\n');
        if (ln >= skip) {
            char linebuf[220];
            int len = e ? (int)(e - p) : (int)strlen(p);
            if (len > 210)
                len = 210;
            memcpy(linebuf, p, (size_t)len);
            linebuf[len] = 0;
            gfx_text(UI_F13, log_x + 10, log_y + 7 + (ln - skip) * 17, fg,
                     linebuf);
        }
        ln++;
        if (!e)
            break;
        p = e + 1;
    }
    gfx_reset_clip();

    gfx_text(UI_F13, cx + 24, footer_y, dim,
             "pkg install firefox · apt install git · Enter — действие · ↑/↓ — прокрутка");

    if (g_pa.busy)
        draw_progress(cx, cy, cw, ch, retro);
}

/* ---------------------------------------------------------------- */
/* input                                                             */
/* ---------------------------------------------------------------- */

void pkg_app_click(ui_window_t *w, int mx, int my)
{
    (void)w;
    if (g_pa.busy)
        return;

    if (in_rect(mx, my, g_pa.update_rect[0], g_pa.update_rect[1],
                g_pa.update_rect[2], g_pa.update_rect[3])) {
        start_action(4, -1);
        return;
    }
    if (in_rect(mx, my, g_pa.search_rect[0], g_pa.search_rect[1],
                g_pa.search_rect[2], g_pa.search_rect[3])) {
        g_pa.editing = true;
        g_ui.dirty = true;
        return;
    }
    for (int i = 0; i < PF_COUNT; i++) {
        if (in_rect(mx, my, g_pa.tab_rect[i][0], g_pa.tab_rect[i][1],
                    g_pa.tab_rect[i][2], g_pa.tab_rect[i][3])) {
            g_pa.filter = i;
            g_pa.editing = false;
            g_pa.scroll = 0;
            build_visible();
            select_first_visible();
            g_ui.dirty = true;
            return;
        }
    }
    if (g_pa.visible_count > g_pa.rows_fit) {
        if (in_rect(mx, my, g_pa.up_rect[0], g_pa.up_rect[1],
                    g_pa.up_rect[2], g_pa.up_rect[3])) {
            if (g_pa.scroll > 0)
                g_pa.scroll--;
            g_ui.dirty = true;
            return;
        }
        if (in_rect(mx, my, g_pa.down_rect[0], g_pa.down_rect[1],
                    g_pa.down_rect[2], g_pa.down_rect[3])) {
            if (g_pa.scroll < g_pa.visible_count - g_pa.rows_fit)
                g_pa.scroll++;
            g_ui.dirty = true;
            return;
        }
    }
    for (int slot = 0; slot < g_pa.rows_fit && slot < g_pa.visible_count; slot++) {
        if (in_rect(mx, my, g_pa.row_rect[slot][0], g_pa.row_rect[slot][1],
                    g_pa.row_rect[slot][2], g_pa.row_rect[slot][3])) {
            int pi = g_pa.slot_pkg[slot];
            package_t *p = pkg_at(pi);
            g_pa.selected = pi;
            g_pa.editing = false;
            if (p && p->installed && p->app >= 0 && g_mouse.double_click)
                ui_open_app(p->app);
            g_ui.dirty = true;
            return;
        }
    }
    if (in_rect(mx, my, g_pa.action_rect[0], g_pa.action_rect[1],
                g_pa.action_rect[2], g_pa.action_rect[3])) {
        action_for_selected();
        return;
    }

    g_pa.editing = false;
    g_ui.dirty = true;
}

void pkg_app_key(key_event_t *ev)
{
    if (g_pa.busy)
        return;

    if (g_pa.editing) {
        if (ev->code == '\n' || ev->code == KEY_ESC || ev->code == 27) {
            g_pa.editing = false;
            g_ui.dirty = true;
            return;
        }
        if (ev->code == '\b') {
            if (g_pa.search_len > 0) {
                g_pa.search_len--;
                while (g_pa.search_len > 0 &&
                       ((uint8_t)g_pa.search[g_pa.search_len] & 0xC0) == 0x80)
                    g_pa.search_len--;
                g_pa.search[g_pa.search_len] = 0;
                build_visible();
                ensure_selected_visible();
                g_ui.dirty = true;
            }
            return;
        }
        if (ev->ch >= 32 && ev->ch < 0x10000) {
            char u[8];
            int n = utf8_encode(ev->ch, u);
            if (g_pa.search_len + n < (int)sizeof(g_pa.search) - 1) {
                memcpy(g_pa.search + g_pa.search_len, u, (size_t)n);
                g_pa.search_len += n;
                g_pa.search[g_pa.search_len] = 0;
                build_visible();
                ensure_selected_visible();
                g_ui.dirty = true;
            }
        }
        return;
    }

    if (ev->code == KEY_UP || ev->code == KEY_DOWN) {
        int pos = -1;
        for (int i = 0; i < g_pa.visible_count; i++)
            if (g_pa.visible[i] == g_pa.selected)
                pos = i;
        if (pos < 0)
            pos = 0;
        else
            pos += (ev->code == KEY_UP) ? -1 : 1;
        if (pos < 0)
            pos = 0;
        if (pos >= g_pa.visible_count)
            pos = g_pa.visible_count - 1;
        if (pos >= 0 && g_pa.visible_count > 0) {
            g_pa.selected = g_pa.visible[pos];
            ensure_selected_visible();
            g_ui.dirty = true;
        }
        return;
    }
    if (ev->code == '\n') {
        action_for_selected();
        return;
    }
    if (ev->code == KEY_ESC || ev->code == 27) {
        g_pa.search[0] = 0;
        g_pa.search_len = 0;
        build_visible();
        select_first_visible();
        g_ui.dirty = true;
    }
}

void pkg_app_open(void)
{
    g_pa.filter = PF_ALL;
    g_pa.selected = 0;
    g_pa.scroll = 0;
    g_pa.search[0] = 0;
    g_pa.search_len = 0;
    g_pa.editing = false;
    if (!g_pa.status[0])
        strcpy(g_pa.status,
               "Готово. Репозитории main и extra подключены.\n"
               "Поиск, установка и удаление работают как в apt.\n"
               "Пакет firefox открывает демонстрационный браузер.\n");
    g_ui.dirty = true;
}
