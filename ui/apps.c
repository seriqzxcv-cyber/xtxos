#include "ui.h"
#include "gfx.h"
#include "console.h"
#include "shell.h"
#include "fs.h"
#include "string.h"
#include "pit.h"
#include "rtc.h"
#include "cpuid.h"
#include "heap.h"
#include "pkg.h"

static bool app_in_rect(int mx, int my, int x, int y, int w, int h);

/* ---------------------------------------------------------------- */
/* terminal                                                          */
/* ---------------------------------------------------------------- */

typedef struct term_state {
    console_t con;
    shell_t shell;
    bool ready;
} term_state_t;

static term_state_t g_term;
static int g_term_w, g_term_h;

static void term_setup(ui_window_t *w)
{
    int x = ui_content_x(w) + 12;
    int y = ui_content_y(w) + 12;
    /* While the window is animating, lay the console out for its final
     * size.  This avoids reallocating the whole scrollback every frame. */
    int cw = (w->animating ? w->to_w : w->w) - 24;
    int ch = (w->animating ? w->to_h : w->h) - 24;
    if (cw < 40 || ch < 40)
        return;
    int changed = (!g_term.ready) || g_term_w != cw || g_term_h != ch;
    if (!changed) {
        /* keep the cached console in sync while the window is dragged */
        g_term.con.x = x;
        g_term.con.y = y;
        return;
    }
    console_init(&g_term.con, x, y, cw, ch, C_FG, 0x0F1014);
    shell_init(&g_term.shell, &g_term.con, g_ui_boot);
    g_term.ready = true;
    g_term_w = cw;
    g_term_h = ch;
}

static void term_draw(ui_window_t *w)
{
    gfx_fill(ui_content_x(w), ui_content_y(w), ui_content_w(w), ui_content_h(w), 0x0F1014);
    term_setup(w);
    console_render(&g_term.con);
    gfx_set_clip(ui_content_x(w), ui_content_y(w),
                 ui_content_x(w) + ui_content_w(w), ui_content_y(w) + ui_content_h(w));
}

static void term_key(ui_window_t *w, key_event_t *ev)
{
    (void)w;
    if (!g_term.ready)
        return;
    shell_key(&g_term.shell, ev);
    if (g_term.shell.gui_request) {
        g_term.shell.gui_request = false;
        console_puts(&g_term.con, "Графическая оболочка уже запущена.\n", C_YELLOW, 0);
        shell_prompt(&g_term.shell);
    }
}

/* ---------------------------------------------------------------- */
/* files                                                             */
/* ---------------------------------------------------------------- */

typedef struct files_state {
    fs_node_t *cwd;
    fs_node_t *selected;
    int hover;
    fs_node_t *hist[16];
    int hist_len;
    char filter[64];
    bool editing;
    int back_rect[4];
    int search_rect[4];
} files_state_t;

static files_state_t g_files;

static void files_navigate(fs_node_t *n);
static void files_back(void);

static bool files_match(fs_node_t *n)
{
    if (!g_files.filter[0])
        return true;
    return n && strstr(n->name, g_files.filter) != NULL;
}

typedef struct sidebar_item {
    const char *label;
    const char *path;
} sidebar_item_t;

static const sidebar_item_t g_sidebar[] = {
    { "Домой", "/home/user" },
    { "Документы", "/home/user/Документы" },
    { "Загрузки", "/home/user/Загрузки" },
    { "Картинки", "/home/user/Картинки" },
    { "Корень", "/" },
};
#define SIDEBAR_COUNT ((int)(sizeof(g_sidebar) / sizeof(g_sidebar[0])))

static int g_files_rows[16];
static int g_files_row_count;

static void files_init(void)
{
    if (!g_files.cwd) {
        g_files.cwd = fs_resolve(fs_root(), "/home/user");
        g_files.hist[g_files.hist_len++] = g_files.cwd;
    }
    g_files.selected = NULL;
    g_files.hover = -1;
}

static void files_navigate(fs_node_t *n)
{
    if (!n || !n->dir)
        return;
    if (g_files.cwd && g_files.cwd != n && g_files.hist_len < 16)
        g_files.hist[g_files.hist_len++] = g_files.cwd;
    g_files.cwd = n;
    g_files.selected = NULL;
    g_files.filter[0] = 0;
    g_files.editing = false;
    g_ui.dirty = true;
}

static void files_back(void)
{
    if (g_files.hist_len > 0) {
        g_files.cwd = g_files.hist[--g_files.hist_len];
    } else if (g_files.cwd && g_files.cwd->parent) {
        g_files.cwd = g_files.cwd->parent;
    }
    g_files.selected = NULL;
    g_files.filter[0] = 0;
    g_files.editing = false;
    g_ui.dirty = true;
}

static void draw_doc_icon(int x, int y, int s, uint32_t accent)
{
    gfx_round(x, y, s, s, s / 8, 0xFFFFFF);
    gfx_round(x, y, s, s, s / 8, 0xF7F8FB);
    gfx_fill(x + s / 4, y + s / 4, s / 2, 3, accent);
    gfx_fill(x + s / 4, y + s / 2, s / 2, 2, 0xD0D3DB);
    gfx_fill(x + s / 4, y + s / 2 + 6, s / 3, 2, 0xD0D3DB);
}

static int wrap_text(const font_t *f, int x, int y, int maxw, uint32_t color,
                     const char *text, int max_lines)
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
        char utf[8];
        int n = utf8_encode(cp, utf);
        utf[n] = 0;
        gfx_text(f, cx, cy, color, utf);
        cx += w;
    }
    return cy + f->cell_h;
}

static void files_draw(ui_window_t *w)
{
    files_init();
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int side = 190;

    int retro = g_theme.retro;
    gfx_fill(cx, cy, cw, ch, g_theme.content_bg);
    gfx_fill(cx, cy, side, ch, g_theme.panel_bg);
    if (retro)
        gfx_fill(cx + side, cy, 1, ch, 0x000000);
    else {
        gfx_fill(cx + side, cy, 1, ch, g_theme.border == 0 ? 0xE5E5EA : 0x3A3A44);
        gfx_fill_a(cx + side, cy, 1, ch, g_theme.border, 20);
    }

    /* window-local title */
    gfx_text(UI_F13, cx + 18, cy + 16, g_theme.win_dim, "ИЗБРАННОЕ");
    g_files_row_count = 0;
    for (int i = 0; i < SIDEBAR_COUNT; i++) {
        int iy = cy + 42 + i * 36;
        int active = g_files.cwd && strcmp(g_files.cwd->name, fs_resolve(fs_root(), g_sidebar[i].path)->name) == 0;
        int hot = active || g_files.hover == i;
        if (retro) {
            if (hot)
                gfx_fill(cx + 8, iy - 4, side - 16, 32, 0x000080);
            gfx_fill(cx + 20, iy + 5, 18, 13, 0x000000);
            gfx_fill(cx + 21, iy + 6, 16, 11, 0xFFD65C);
            gfx_fill(cx + 20, iy + 3, 9, 5, 0x000000);
            gfx_fill(cx + 21, iy + 4, 7, 3, 0xFFD65C);
        } else {
            if (hot)
                gfx_round(cx + 10, iy - 4, side - 20, 32, 8,
                          active ? g_theme.active_bg : g_theme.hover_bg);
            gfx_round(cx + 20, iy + 4, 18, 14, 4, active ? g_accent_color : 0x9BA0AC);
            gfx_round(cx + 22, iy + 2, 9, 6, 2, active ? 0xFFFFFF : 0xB6BAC4);
        }
        gfx_text(UI_F15, cx + 48, iy + 1,
                 retro && hot ? 0xFFFFFF : g_theme.win_fg, g_sidebar[i].label);
        g_files_rows[g_files_row_count++] = iy;
    }

    gfx_text(UI_F13, cx + 18, cy + 42 + SIDEBAR_COUNT * 36 + 16, g_theme.win_dim, "СИСТЕМА");
    gfx_text(UI_F15, cx + 48, cy + 42 + SIDEBAR_COUNT * 36 + 42, g_theme.win_fg, "XTXOS 0.2");

    /* path bar */
    int px = cx + side + 22, py = cy + 14;
    int pw = cw - side - 44;
    int sx = px + pw - 170;
    g_files.back_rect[0] = px;  g_files.back_rect[1] = py;
    g_files.back_rect[2] = 32;  g_files.back_rect[3] = 28;
    g_files.search_rect[0] = sx; g_files.search_rect[1] = py;
    g_files.search_rect[2] = 170; g_files.search_rect[3] = 28;
    char path[256];
    fs_path(g_files.cwd, path, sizeof(path));
    bool back_hover = !g_files.editing &&
                      app_in_rect(g_mouse.x, g_mouse.y, px, py, 32, 28);
    if (retro) {
        gfx_fill(px, py, 32, 28, 0xC0C0C0);
        gfx_bevel(px, py, 32, 28, back_hover ? 0 : 1);
        gfx_outline(px, py, 32, 28, 0x000000);
        gfx_text_center(UI_F15, px + 16, py + 4, 0x000000, "<");
        gfx_text(UI_F15B, px + 44, py + 3, 0x000000, path);
        gfx_fill(sx, py, 170, 28, 0xFFFFFF);
        gfx_bevel(sx, py, 170, 28, 0);
        gfx_outline(sx, py, 170, 28, g_files.editing ? 0x000080 : 0x000000);
        gfx_text(UI_F13, sx + 10, py + 6,
                 g_files.editing ? 0x000000 : 0x808080,
                 g_files.editing ? g_files.filter : "Поиск");
        gfx_fill(cx + side, cy + 54, cw - side, 1, 0x000000);
    } else {
        uint32_t btn = back_hover ? gfx_blend(g_theme.button_bg, 0xFFFFFF, 30)
                                  : g_theme.button_bg;
        gfx_round(px, py, 32, 28, 8, btn);
        gfx_text_center(UI_F15, px + 16, py + 4, g_theme.win_fg, "‹");
        gfx_text(UI_F15B, px + 44, py + 3, g_theme.win_fg, path);
        gfx_round(sx, py, 170, 28, 8, g_theme.button_bg);
        if (g_files.editing)
            gfx_outline(sx, py, 170, 28, g_theme.accent);
        const char *shown = g_files.editing ? g_files.filter : "Поиск";
        gfx_text(UI_F13, sx + 16, py + 6,
                 g_files.editing ? g_theme.win_fg : g_theme.win_dim, shown);
        if (g_files.editing) {
            int tw = gfx_text_w(UI_F13, shown);
            gfx_fill(sx + 17 + tw, py + 5, 1, 16, g_theme.accent);
        }
        gfx_fill(cx + side, cy + 54, cw - side, 1, 0xE6E6EC);
    }

    /* item grid */
    int area_x = cx + side + 22;
    int area_y = cy + 70;
    int area_w = cw - side - 44;
    int preview_w = (g_files.selected && !g_files.selected->dir) ? 250 : 0;
    if (preview_w) {
        area_w -= preview_w + 20;
        int pxr = cx + cw - preview_w - 10;
        gfx_fill(pxr, cy + 54, 1, ch - 54, 0xE6E6EC);
        gfx_text(UI_F15B, pxr + 16, cy + 70, g_theme.win_fg, g_files.selected->name);
        char meta[64];
        ksnprintf(meta, sizeof(meta), "%u байт", g_files.selected->size);
        gfx_text(UI_F13, pxr + 16, cy + 94, g_theme.win_dim, meta);
        wrap_text(UI_F13, pxr + 16, cy + 126, preview_w - 30, g_theme.win_fg,
                  g_files.selected->content ? g_files.selected->content : "", 18);
    }

    int cell_w = 116, cell_h = 104;
    int cols = MAX(1, area_w / cell_w);
    int idx = 0;
    for (fs_node_t *n = g_files.cwd ? g_files.cwd->first_child : NULL; n; n = n->next) {
        if (!files_match(n))
            continue;
        int col = idx % cols, row = idx / cols;
        int ix = area_x + col * cell_w;
        int iy = area_y + row * cell_h;
        if (iy + cell_h > cy + ch - 8)
            break;
        int sel = (n == g_files.selected);
        if (sel) {
            if (retro)
                gfx_fill(ix + 4, iy, cell_w - 8, cell_h - 8, 0x000080);
            else
                gfx_round(ix + 4, iy, cell_w - 8, cell_h - 8, 10, g_theme.active_bg);
        }
        if (n->dir)
            ui_icon(APP_FILES, ix + cell_w / 2 - 26, iy + 10, 52);
        else
            draw_doc_icon(ix + cell_w / 2 - 22, iy + 12, 44, g_accent_color);
        int tw = gfx_text_w(UI_F13, n->name);
        if (tw > cell_w - 16)
            tw = cell_w - 16;
        gfx_text_center(UI_F13, ix + cell_w / 2, iy + 72,
                        retro && sel ? 0xFFFFFF : g_theme.win_fg, n->name);
        idx++;
    }

    if (idx == 0) {
        gfx_text_center(UI_F15, area_x + area_w / 2, area_y + 80, g_theme.win_dim,
                        g_files.filter[0] ? "Ничего не найдено" : "Здесь пока пусто");
    }
    gfx_text(UI_F13, area_x, cy + ch - 18, g_theme.win_dim,
             "Backspace — назад · Enter — открыть · Поиск — фильтр");
}

static void files_click(ui_window_t *w, int mx, int my, bool dbl)
{
    files_init();
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int side = 190;

    for (int i = 0; i < SIDEBAR_COUNT; i++) {
        int iy = cy + 42 + i * 36;
        if (mx >= cx + 10 && mx < cx + side - 10 && my >= iy - 4 && my < iy + 28) {
            files_navigate(fs_resolve(fs_root(), g_sidebar[i].path));
            return;
        }
    }

    if (app_in_rect(mx, my, g_files.back_rect[0], g_files.back_rect[1],
                    g_files.back_rect[2], g_files.back_rect[3])) {
        files_back();
        return;
    }
    if (app_in_rect(mx, my, g_files.search_rect[0], g_files.search_rect[1],
                    g_files.search_rect[2], g_files.search_rect[3])) {
        g_files.editing = true;
        g_files.filter[0] = 0;
        g_ui.dirty = true;
        return;
    }

    if (mx < cx + side)
        return;

    int area_x = cx + side + 22;
    int area_y = cy + 70;
    int area_w = cw - side - 44;
    int preview_w = (g_files.selected && !g_files.selected->dir) ? 250 : 0;
    if (preview_w)
        area_w -= preview_w + 20;
    int cell_w = 116, cell_h = 104;
    int cols = MAX(1, area_w / cell_w);
    int idx = 0;
    for (fs_node_t *n = g_files.cwd ? g_files.cwd->first_child : NULL; n; n = n->next) {
        if (!files_match(n))
            continue;
        int col = idx % cols, row = idx / cols;
        int ix = area_x + col * cell_w;
        int iy = area_y + row * cell_h;
        if (mx >= ix && mx < ix + cell_w && my >= iy && my < iy + cell_h) {
            g_files.selected = n;
            if (dbl && n->dir)
                files_navigate(n);
            g_ui.dirty = true;
            return;
        }
        idx++;
    }
    (void)ch;
}

static void files_key(ui_window_t *w, key_event_t *ev)
{
    (void)w;
    files_init();
    if (g_files.editing) {
        if (ev->code == '\n') {
            g_files.editing = false;
        } else if (ev->code == '\b' || ev->code == KEY_DELETE) {
            int n = (int)strlen(g_files.filter);
            if (n > 0)
                g_files.filter[n - 1] = 0;
        } else if (ev->ch >= 32 && strlen(g_files.filter) < 63) {
            char utf[8];
            int k = utf8_encode(ev->ch, utf);
            size_t n = strlen(g_files.filter);
            for (int j = 0; j < k && n < 63; j++)
                g_files.filter[n++] = utf[j];
            g_files.filter[n] = 0;
        }
        g_ui.dirty = true;
        return;
    }
    if (ev->code == '\b') {
        files_back();
        return;
    }
    if (ev->code == KEY_ESC) {
        g_files.selected = NULL;
        g_files.filter[0] = 0;
        g_ui.dirty = true;
        return;
    }
    if (ev->code == '\n' && g_files.selected) {
        if (g_files.selected->dir)
            files_navigate(g_files.selected);
        return;
    }
}

/* ---------------------------------------------------------------- */
/* calculator                                                        */
/* ---------------------------------------------------------------- */

typedef struct calc_state {
    int acc;
    int cur;
    char op;
    bool fresh;
    bool error;
    char disp[24];
} calc_state_t;

static calc_state_t g_calc = { 0, 0, 0, true, false, "0" };

static void calc_format(void)
{
    if (g_calc.error)
        strcpy(g_calc.disp, "Ошибка");
    else
        itoa(g_calc.cur, g_calc.disp, 10);
}

static void calc_digit(int d)
{
    if (g_calc.error)
        return;
    if (g_calc.fresh) {
        g_calc.cur = d;
        g_calc.fresh = false;
    } else {
        if (g_calc.cur > 99999999)
            return;
        g_calc.cur = g_calc.cur * 10 + d;
    }
    calc_format();
}

static void calc_apply(void)
{
    switch (g_calc.op) {
    case '+': g_calc.acc += g_calc.cur; break;
    case '-': g_calc.acc -= g_calc.cur; break;
    case '*':
        if (g_calc.acc > 100000000 || g_calc.cur > 100000000)
            g_calc.error = true;
        else
            g_calc.acc *= g_calc.cur;
        break;
    case '/':
        if (g_calc.cur == 0)
            g_calc.error = true;
        else
            g_calc.acc /= g_calc.cur;
        break;
    default: g_calc.acc = g_calc.cur; break;
    }
    g_calc.cur = g_calc.acc;
    calc_format();
}

static void calc_op(char op)
{
    if (g_calc.error)
        return;
    if (g_calc.op && !g_calc.fresh)
        calc_apply();
    g_calc.acc = g_calc.cur;
    g_calc.op = op;
    g_calc.fresh = true;
}

static void calc_equals(void)
{
    if (g_calc.error)
        return;
    calc_apply();
    g_calc.op = 0;
    g_calc.fresh = true;
}

static void calc_button(const char *label)
{
    if (!label || !*label)
        return;
    char c = label[0];
    if (strcmp(label, "C") == 0) {
        g_calc.acc = g_calc.cur = 0;
        g_calc.op = 0;
        g_calc.error = false;
        g_calc.fresh = true;
        calc_format();
    } else if (strcmp(label, "±") == 0) {
        g_calc.cur = -g_calc.cur;
        calc_format();
    } else if (strcmp(label, "%") == 0) {
        g_calc.cur /= 100;
        calc_format();
    } else if (strcmp(label, "=") == 0) {
        calc_equals();
    } else if (c >= '0' && c <= '9') {
        calc_digit(c - '0');
    } else if (strcmp(label, "÷") == 0) {
        calc_op('/');
    } else if (strcmp(label, "×") == 0) {
        calc_op('*');
    } else if (strcmp(label, "−") == 0) {
        calc_op('-');
    } else if (strcmp(label, "+") == 0) {
        calc_op('+');
    } else if (strcmp(label, ",") == 0) {
        /* integer calculator: comma is a no-op separator */
    }
}

static const char *calc_labels[5][4] = {
    { "C", "±", "%", "÷" },
    { "7", "8", "9", "×" },
    { "4", "5", "6", "−" },
    { "1", "2", "3", "+" },
    { "0", ",", "=", NULL },
};

static void calc_layout(ui_window_t *w, int *ox, int *oy, int *bw, int *bh)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w);
    int gap = 8;
    *bw = (cw - 28 - gap * 3) / 4;
    *bh = 52;
    *ox = cx + 14;
    *oy = cy + 122;
}

static void calc_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);

    if (retro) {
        gfx_fill(cx + 12, cy + 12, cw - 24, 96, 0xFFFFFF);
        gfx_bevel(cx + 12, cy + 12, cw - 24, 96, 0);
        gfx_outline(cx + 12, cy + 12, cw - 24, 96, 0x000000);
        gfx_text(UI_F13, cx + 22, cy + 20, 0x808080,
                 g_calc.op ? "выражение" : "калькулятор");
        if (g_calc.op) {
            char expr[64];
            ksnprintf(expr, sizeof(expr), "%d %c", g_calc.acc, g_calc.op);
            gfx_text(UI_F13, cx + 22, cy + 44, 0x000000, expr);
        }
        gfx_text_right(UI_F22B, cx + cw - 24, cy + 62, 0x000000, g_calc.disp);
    } else {
        gfx_text(UI_F13, cx + 18, cy + 16, g_theme.win_dim,
                 g_calc.op ? "выражение" : "калькулятор");
        if (g_calc.op) {
            char expr[64];
            int a = g_calc.acc;
            ksnprintf(expr, sizeof(expr), "%d %c", a, g_calc.op);
            gfx_text(UI_F13, cx + 18, cy + 40, g_theme.win_dim, expr);
        }
        gfx_text_right(UI_F22B, cx + cw - 18, cy + 58, g_theme.win_fg, g_calc.disp);
    }

    int ox, oy, bw, bh;
    calc_layout(w, &ox, &oy, &bw, &bh);
    int gap = 8;
    for (int row = 0; row < 5; row++) {
        for (int col = 0; col < 4; col++) {
            const char *label = calc_labels[row][col];
            int bx = ox + col * (bw + gap);
            int by = oy + row * (bh + gap);
            int bwidth = bw;
            if (row == 4 && col == 0) {
                bwidth = bw * 2 + gap;
            } else if (row == 4 && col == 1) {
                label = ",";
                bx = ox + 2 * (bw + gap);
                bwidth = bw;
            } else if (row == 4 && col == 2) {
                label = "=";
                bx = ox + 3 * (bw + gap);
                bwidth = bw;
            }
            if (!label)
                continue;
            int is_op = (row == 0 && col == 3) || (col == 3 && row > 0) ||
                        (row == 0 && col > 0);
            int is_eq = (strcmp(label, "=") == 0);
            uint32_t bg = is_eq ? g_theme.accent : (is_op ? g_theme.button_bg : g_theme.button_bg);
            uint32_t fg = is_eq ? 0xFFFFFF : g_theme.win_fg;
            if (retro) {
                gfx_fill(bx, by, bwidth, bh, 0xC0C0C0);
                gfx_bevel(bx, by, bwidth, bh, 1);
                gfx_outline(bx, by, bwidth, bh, 0x000000);
                gfx_text_center(UI_F15B, bx + bwidth / 2,
                                by + (bh - UI_F15B->cell_h) / 2 + 1, 0x000000, label);
            } else {
                gfx_round(bx, by, bwidth, bh, 12, bg);
                if (is_op && !is_eq) {
                    gfx_text_center(UI_F15B, bx + bwidth / 2, by + (bh - UI_F15B->cell_h) / 2 + 1,
                                    g_theme.accent, label);
                } else {
                    gfx_text_center(UI_F15B, bx + bwidth / 2, by + (bh - UI_F15B->cell_h) / 2 + 1,
                                    fg, label);
                }
            }
        }
    }
}

static void calc_click(ui_window_t *w, int mx, int my)
{
    int ox, oy, bw, bh;
    calc_layout(w, &ox, &oy, &bw, &bh);
    int gap = 8;
    for (int row = 0; row < 5; row++) {
        for (int col = 0; col < 4; col++) {
            const char *label = calc_labels[row][col];
            int bx = ox + col * (bw + gap);
            int by = oy + row * (bh + gap);
            int bwidth = bw;
            if (row == 4 && col == 0) {
                bwidth = bw * 2 + gap;
            } else if (row == 4 && col == 1) {
                label = ",";
                bx = ox + 2 * (bw + gap);
            } else if (row == 4 && col == 2) {
                label = "=";
                bx = ox + 3 * (bw + gap);
            }
            if (!label)
                continue;
            if (mx >= bx && mx < bx + bwidth && my >= by && my < by + bh) {
                calc_button(label);
                g_ui.dirty = true;
                return;
            }
        }
    }
}

static void calc_key(key_event_t *ev)
{
    if (ev->ch >= '0' && ev->ch <= '9') {
        char b[2] = { (char)ev->ch, 0 };
        calc_button(b);
    } else if (ev->ch == '+') {
        calc_op('+');
    } else if (ev->ch == '-') {
        calc_op('-');
    } else if (ev->ch == '*') {
        calc_op('*');
    } else if (ev->ch == '/') {
        calc_op('/');
    } else if (ev->ch == '\n' || ev->ch == '=') {
        calc_equals();
    } else if (ev->code == '\b') {
        g_calc.cur /= 10;
        calc_format();
    } else if (ev->code == KEY_ESC || ev->code == 27) {
        calc_button("C");
    }
    g_ui.dirty = true;
}

/* ---------------------------------------------------------------- */
/* settings                                                          */
/* ---------------------------------------------------------------- */

typedef struct settings_state {
    int tab;
} settings_state_t;

static settings_state_t g_settings;

static bool app_in_rect(int mx, int my, int x, int y, int w, int h)
{
    return mx >= x && my >= y && mx < x + w && my < y + h;
}

static const char *settings_tabs[] = { "Оформление", "Обои", "О системе" };

static void settings_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int side = 210;
    int retro = g_theme.retro;

    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);
    gfx_fill(cx, cy, side, ch, g_theme.panel_bg);
    if (retro)
        gfx_fill(cx + side, cy, 1, ch, 0x000000);
    else
        gfx_fill_a(cx + side, cy, 1, ch, g_theme.border, 20);

    gfx_text(UI_F22B, cx + 24, cy + 22, g_theme.win_fg, "Настройки");
    for (int i = 0; i < 3; i++) {
        int iy = cy + 80 + i * 44;
        int act = (g_settings.tab == i);
        if (act)
            gfx_round(cx + 12, iy - 6, side - 24, 36, 9, g_theme.active_bg);
        gfx_text(UI_F15, cx + 28, iy + 1,
                 act ? (retro ? 0xFFFFFF : g_theme.win_fg) : g_theme.win_dim,
                 settings_tabs[i]);
    }

    int x = cx + side + 30;
    int y = cy + 26;

    if (g_settings.tab == 0) {
        gfx_text(UI_F22B, x, y, g_theme.win_fg, "Оформление");
        gfx_text(UI_F13, x, y + 40, g_theme.win_dim,
                 g_theme.retro ? "Классический интерфейс Windows 95" :
                                 "Гибридный стиль macOS и Windows 11");

        gfx_text(UI_F15B, x, y + 92, g_theme.win_fg, "Тема");
        static const char *theme_names[3] = { "Светлая", "Тёмная", "Ретро" };
        if (g_theme.retro) {
            gfx_fill(x, y + 118, 300, 40, 0xC0C0C0);
            gfx_bevel(x, y + 118, 300, 40, 0);
            gfx_outline(x, y + 118, 300, 40, 0x000000);
            for (int i = 0; i < 3; i++) {
                int bx = x + 3 + i * 99;
                int act = (g_theme_mode == i);
                gfx_fill(bx, y + 121, 95, 34, act ? 0x000080 : 0xC0C0C0);
                gfx_bevel(bx, y + 121, 95, 34, !act);
                gfx_outline(bx, y + 121, 95, 34, 0x000000);
                gfx_text_center(UI_F15, bx + 47, y + 127,
                                act ? 0xFFFFFF : 0x000000, theme_names[i]);
            }
        } else {
            gfx_round(x, y + 118, 300, 40, 10, g_theme.active_bg);
            for (int i = 0; i < 3; i++) {
                int act = (g_theme_mode == i);
                if (act)
                    gfx_round(x + 4 + i * 98, y + 122, 90, 32, 8, g_theme.accent);
                gfx_text_center(UI_F15, x + 4 + i * 98 + 45, y + 130,
                                act ? 0xFFFFFF : g_theme.win_fg, theme_names[i]);
            }
        }

        gfx_text(UI_F15B, x, y + 186, g_theme.win_fg, "Акцентный цвет");
        static const uint32_t accents[] = {
            0x0A84FF, 0xBF5AF2, 0xFF375F, 0xFF9F0A, 0x30D158, 0x8E8E93,
        };
        for (int i = 0; i < 6; i++) {
            int ax = x + i * 44;
            if (g_theme.retro) {
                gfx_fill(ax, y + 210, 32, 32, accents[i]);
                gfx_bevel(ax, y + 210, 32, 32, g_accent_index != i);
                gfx_outline(ax, y + 210, 32, 32, 0x000000);
                if (g_accent_index == i)
                    gfx_outline(ax - 2, y + 208, 36, 36, 0x000000);
            } else {
                if (g_accent_index == i)
                    gfx_circle(ax + 16, y + 225, 19, 0x000000);
                gfx_circle(ax + 16, y + 225, 16, accents[i]);
                if (g_accent_index == i)
                    gfx_circle(ax + 16, y + 225, 6, 0xFFFFFF);
            }
        }

        gfx_text(UI_F15B, x, y + 276, g_theme.win_fg, "Стиль интерфейса");
        const char *desc = g_theme.retro ?
            "Классические серые панели, квадратные окна с фасками, синие заголовки, "
            "пиксельная типографика и панель задач. Никаких размытий, стекла и мягких теней." :
            "Меню-бар и док в духе macOS, трафик-лайты окон, "
            "снэп окон по краям экрана и меню «Пуск» в стиле Windows 11. "
            "Окна со скруглениями, мягкими тенями и полупрозрачным доком.";
        wrap_text(UI_F13, x, y + 306, cw - side - 80, g_theme.win_dim, desc, 6);
    } else if (g_settings.tab == 1) {
        gfx_text(UI_F22B, x, y, g_theme.win_fg, "Обои");
        if (g_theme.retro) {
            gfx_text(UI_F13, x, y + 40, g_theme.win_dim, "Классический фон Windows 95");
            gfx_fill(x, y + 76, 228, 128, 0x008080);
            gfx_outline(x, y + 76, 228, 128, 0x000000);
            for (int yy = 0; yy < 128; yy += 4)
                for (int xx = 0; xx < 228; xx += 4)
                    if (((xx >> 2) + (yy >> 2)) & 1)
                        gfx_fill(x + xx, y + 76 + yy, 2, 2, 0x007878);
            gfx_text(UI_F13, x, y + 214, g_theme.win_fg, "Бирюзовый (Teal)");
            gfx_text(UI_F13, x, y + 238, g_theme.win_dim,
                     "В ретро-режиме фон фиксирован.\nВерните светлую или тёмную тему, чтобы выбрать обои.");
        } else {
        gfx_text(UI_F13, x, y + 40, g_theme.win_dim, "Выберите фон рабочего стола");

        const char *names[4] = { "Рассвет", "Аврора", "Монтерей", "Блум" };
        const uint32_t c0[4] = { 0x9CCBFF, 0x0A1030, 0x0B3145, 0x120A22 };
        const uint32_t c1[4] = { 0xFFD9C8, 0x3A1A6B, 0x0E5C63, 0x4A1450 };
        for (int i = 0; i < 4; i++) {
            int tx = x + (i % 2) * 250;
            int ty = y + 76 + (i / 2) * 170;
            gfx_round(tx, ty, 228, 128, 12, c0[i]);
            gfx_round_a(tx, ty + 40, 228, 88, 12, c1[i], 170);
            gfx_circle_a(tx + 70 + i * 20, ty + 50, 48, 0xFFFFFF, 50);
            if (g_wallpaper_id == i) {
                gfx_round(tx - 3, ty - 3, 234, 134, 14, g_theme.accent);
                gfx_round(tx, ty, 228, 128, 12, c0[i]);
                gfx_round_a(tx, ty + 40, 228, 88, 12, c1[i], 170);
            }
            gfx_round(tx + 10, ty + 104, gfx_text_w(UI_F13, names[i]) + 20, 20, 7, 0x000000);
            gfx_text(UI_F13, tx + 20, ty + 106, 0xFFFFFF, names[i]);
        }
        }
    } else {
        gfx_text(UI_F22B, x, y, g_theme.win_fg, "О системе");
        char brand[64] = "";
        cpu_brand(brand, sizeof(brand));
        if (!brand[0])
            strcpy(brand, "XTX Virtual CPU");
        char upt[64];
        uint32_t s = pit_uptime_ms() / 1000;
        ksnprintf(upt, sizeof(upt), "%u ч %u мин", s / 3600, (s / 60) % 60);
        char mem[64];
        ksnprintf(mem, sizeof(mem), "%u КБ занято из %u КБ", heap_used() / 1024, heap_size() / 1024);

        const char *labels[] = { "Версия", "Ядро", "Процессор", "Экран", "Память", "Время работы" };
        const char *values[] = { "XTXOS 0.2", "32-bit x86, без libc", brand,
                                 "1280 × 800, 32 bpp", mem, upt };
        for (int i = 0; i < 6; i++) {
            int ry = y + 60 + i * 42;
            gfx_text(UI_F13, x, ry, g_theme.win_dim, labels[i]);
            gfx_text(UI_F15, x + 170, ry - 2, g_theme.win_fg, values[i]);
            gfx_fill_a(x, ry + 28, cw - side - 70, 1, g_theme.border, 22);
        }
        (void)ch;
    }
}

static void settings_click(ui_window_t *w, int mx, int my)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w);
    int side = 210;

    for (int i = 0; i < 3; i++) {
        int iy = cy + 80 + i * 44;
        if (mx >= cx + 12 && mx < cx + side - 12 && my >= iy - 6 && my < iy + 30) {
            g_settings.tab = i;
            g_ui.dirty = true;
            return;
        }
    }

    int x = cx + side + 30;
    int y = cy + 26;

    if (g_settings.tab == 0) {
        if (my >= y + 118 && my < y + 158 && mx >= x && mx < x + 300) {
            int idx = (mx - x) / 100;
            if (idx < 0) idx = 0;
            if (idx > 2) idx = 2;
            theme_set_mode(idx);
            g_ui.dirty = true;
        }
        if (my >= y + 200 && my < y + 250) {
            for (int i = 0; i < 6; i++) {
                int ax = x + i * 44 + 16;
                int dx = mx - ax, dy = my - (y + 225);
                if (dx * dx + dy * dy <= 20 * 20) {
                    theme_set_accent(i);
                    g_ui.dirty = true;
                    return;
                }
            }
        }
    } else if (g_settings.tab == 1) {
        if (g_theme.retro)
            return;
        for (int i = 0; i < 4; i++) {
            int tx = x + (i % 2) * 250;
            int ty = y + 76 + (i / 2) * 170;
            if (mx >= tx && mx < tx + 228 && my >= ty && my < ty + 128) {
                g_wallpaper_id = i;
                wallpaper_generate(i);
                g_ui.dirty = true;
                return;
            }
        }
    }
    (void)cw;
}

/* ---------------------------------------------------------------- */
/* about                                                             */
/* ---------------------------------------------------------------- */

static void about_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);

    int mark = 64;
    int mx = cx + cw / 2 - mark / 2;
    int my = cy + 28;
    if (retro) {
        gfx_fill(mx, my, mark, mark, 0x000080);
        gfx_bevel(mx, my, mark, mark, 1);
        gfx_outline(mx, my, mark, mark, 0x000000);
    } else {
        gfx_round(mx, my, mark, mark, 16, g_theme.accent);
    }
    gfx_text_center(UI_F22B, cx + cw / 2, my + 14, 0xFFFFFF, "X");

    gfx_text_center(UI_F22B, cx + cw / 2, my + mark + 14, g_theme.win_fg, "XTXOS");
    gfx_text_center(UI_F13, cx + cw / 2, my + mark + 50, g_theme.win_dim,
                    "Версия 0.2");

    int y = my + mark + 86;
    gfx_fill(cx + 30, y, cw - 60, 1, retro ? 0x808080 : 0xE5E5EA);
    y += 14;

    char brand[64] = "";
    cpu_brand(brand, sizeof(brand));
    if (!brand[0])
        strcpy(brand, "XTX Virtual CPU");
    char upt[64];
    uint32_t s = pit_uptime_ms() / 1000;
    ksnprintf(upt, sizeof(upt), "%u ч %u мин", s / 3600, (s / 60) % 60);

    const char *rows[5][2] = {
        { "Процессор", brand },
        { "Память", "256 МБ ОЗУ" },
        { "Графика", "VBE 1280 × 800 × 32" },
        { "Ядро", "XTX 0.2, 32-bit, без libc" },
        { "Время работы", upt },
    };
    for (int i = 0; i < 5; i++) {
        int ry = y + i * 34;
        gfx_text(UI_F13, cx + 34, ry, g_theme.win_dim, rows[i][0]);
        gfx_text_right(UI_F13, cx + cw - 34, ry, g_theme.win_fg, rows[i][1]);
    }
    (void)ch;
}


/* ---------------------------------------------------------------- */
/* packages                                                          */
/* ---------------------------------------------------------------- */

#define PKGUI_MS 900

typedef struct pkgui_state {
    int selected;
    char status[440];
    int row_rect[8][4];
    int btn_rect[8][4];
    int row_count;
    int busy;                  /* 0 — нет, 1 — установка, 2 — удаление */
    int busy_index;
    uint32_t busy_t0;
} pkgui_state_t;

static pkgui_state_t g_pkgui;

static void pkgui_start(int mode, int index)
{
    if (g_pkgui.busy)
        return;
    g_pkgui.busy = mode;
    g_pkgui.busy_index = index;
    g_pkgui.busy_t0 = pit_uptime_ms();
    g_pkgui.status[0] = 0;
    g_ui.dirty = true;
}

/* Driven by gui.c every frame so the progress bar stays animated. */
static bool pkgui_tick(void)
{
    if (!g_pkgui.busy)
        return false;
    uint32_t el = pit_uptime_ms() - g_pkgui.busy_t0;
    if (el >= PKGUI_MS) {
        package_t *p = pkg_at(g_pkgui.busy_index);
        if (p) {
            char msg[440];
            if (g_pkgui.busy == 1)
                pkg_install(p->name, msg, sizeof(msg));
            else
                pkg_remove(p->name, msg, sizeof(msg));
            strncpy(g_pkgui.status, msg, sizeof(g_pkgui.status) - 1);
            g_pkgui.status[sizeof(g_pkgui.status) - 1] = 0;
        }
        g_pkgui.busy = 0;
        g_ui.dirty = true;
    }
    return true;
}

static void pkgui_progress(int cx, int cy, int cw, int ch)
{
    int retro = g_theme.retro;
    gfx_fill_a(cx, cy, cw, ch, retro ? 0xFFFFFF : g_theme.content_bg, 232);
    int px = cx + cw / 2, py = cy + ch / 2;
    uint32_t accent = retro ? 0x000080 : g_theme.accent;
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x606060 : g_theme.win_dim;
    uint32_t track = retro ? 0xC0C0C0 : g_theme.button_bg;
    package_t *p = pkg_at(g_pkgui.busy_index);

    if (p && p->app >= 0)
        ui_icon(p->app, px - 20, py - 92, 40);
    else
        ui_icon(APP_PKG, px - 20, py - 92, 40);
    gfx_spinner(px, py - 30, 24, (int)((pit_uptime_ms() / 55) % 12), accent);
    gfx_text_center(UI_F15B, px, py + 4, fg,
                    g_pkgui.busy == 1 ? "Установка…" : "Удаление…");
    if (p)
        gfx_text_center(UI_F13, px, py + 24, dim, p->name);

    int prog = (int)((pit_uptime_ms() - g_pkgui.busy_t0) * 100 / PKGUI_MS);
    if (prog < 0) prog = 0;
    if (prog > 100) prog = 100;
    int bw = cw - 120;
    if (bw > 260) bw = 260;
    int bx = px - bw / 2, by = py + 46;
    gfx_round(bx, by, bw, 8, 4, track);
    if (prog > 0)
        gfx_round(bx, by, bw * prog / 100, 8, 4, accent);
    const char *stage = prog < 30 ? "Проверка зависимостей" :
                        prog < 65 ? (g_pkgui.busy == 1 ?
                                     "Загрузка и распаковка" : "Удаление файлов") :
                                    (g_pkgui.busy == 1 ?
                                     "Регистрация приложения" : "Очистка");
    gfx_text_center(UI_F13, px, py + 64, dim, stage);
}

static void pkg_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);

    gfx_text(UI_F22B, cx + 28, cy + 20, retro ? 0x000000 : g_theme.win_fg, "Пакеты");
    gfx_text(UI_F13, cx + 28, cy + 54, g_theme.win_dim,
             "Локальный репозиторий XTXOS · без сети");

    int y = cy + 88;
    g_pkgui.row_count = pkg_count();
    for (int i = 0; i < g_pkgui.row_count; i++) {
        package_t *p = pkg_at(i);
        int rh = 74;
        g_pkgui.row_rect[i][0] = cx + 16;
        g_pkgui.row_rect[i][1] = y;
        g_pkgui.row_rect[i][2] = cw - 32;
        g_pkgui.row_rect[i][3] = rh - 6;
        if (retro) {
            gfx_fill(cx + 16, y, cw - 32, rh - 6, 0xC0C0C0);
            gfx_bevel(cx + 16, y, cw - 32, rh - 6, 1);
            gfx_outline(cx + 16, y, cw - 32, rh - 6, 0x000000);
        } else if (i & 1) {
            gfx_fill(cx + 16, y, cw - 32, rh - 6, g_theme.panel_bg);
        }
        if (i == g_pkgui.selected && g_pkgui.busy == 0 && !retro)
            gfx_fill_a(cx + 16, y, cw - 32, rh - 6, g_theme.hover_bg, 55);
        if (p->app >= 0)
            ui_icon(p->app, cx + 30, y + 12, 38);
        else
            ui_icon(APP_PKG, cx + 30, y + 12, 38);
        gfx_text(UI_F15B, cx + 82, y + 8, retro ? 0x000000 : g_theme.win_fg, p->name);
        char meta[96];
        ksnprintf(meta, sizeof(meta), "%s · %u КБ", p->version, p->size_kb);
        gfx_text(UI_F13, cx + 82, y + 32, g_theme.win_dim, meta);
        gfx_set_clip(cx + 230, y + 10, cx + cw - 190, y + 30);
        gfx_text(UI_F13, cx + 230, y + 12, g_theme.win_dim, p->summary);
        gfx_reset_clip();

        int bx = cx + cw - 170, by = y + 20, bw = 138, bh = 34;
        g_pkgui.btn_rect[i][0] = bx;
        g_pkgui.btn_rect[i][1] = by;
        g_pkgui.btn_rect[i][2] = bw;
        g_pkgui.btn_rect[i][3] = bh;
        bool hover = g_pkgui.busy == 0 &&
                     app_in_rect(g_mouse.x, g_mouse.y, bx, by, bw, bh);
        const char *label = p->installed ? "Удалить" : "Установить";
        if (retro) {
            gfx_fill(bx, by, bw, bh, 0xC0C0C0);
            gfx_bevel(bx, by, bw, bh, hover ? 0 : 1);
            gfx_outline(bx, by, bw, bh, 0x000000);
            gfx_text_center(UI_F13, bx + bw / 2, by + 7, 0x000000, label);
        } else {
            uint32_t fill = p->installed ? g_theme.button_bg : g_theme.accent;
            if (hover)
                fill = gfx_blend(fill, 0xFFFFFF, 30);
            gfx_round(bx, by, bw, bh, 9, fill);
            gfx_text_center(UI_F13, bx + bw / 2, by + 8,
                            p->installed ? g_theme.win_fg : 0xFFFFFF, label);
        }
        if (p->installed)
            gfx_text(UI_F13, cx + 230, y + 40, 0x30D158, "установлен");
        y += rh;
    }

    /* installation log: keep the last three lines of the status message */
    int log_y = cy + ch - 82, log_h = 58;
    if (log_y > y) {
        if (retro) {
            gfx_fill(cx + 16, log_y, cw - 32, log_h, 0xC0C0C0);
            gfx_bevel(cx + 16, log_y, cw - 32, log_h, 0);
            gfx_outline(cx + 16, log_y, cw - 32, log_h, 0x000000);
        } else {
            gfx_round(cx + 16, log_y, cw - 32, log_h, 8, g_theme.panel_bg);
        }
        int lines = 1;
        for (const char *s = g_pkgui.status; *s; s++)
            if (*s == '\n') lines++;
        int skip = lines > 3 ? lines - 3 : 0;
        int ln = 0;
        const char *p = g_pkgui.status;
        gfx_set_clip(cx + 24, log_y + 2, cx + cw - 24, log_y + log_h - 2);
        while (*p && ln < lines) {
            const char *e = strchr(p, '\n');
            if (ln >= skip) {
                char linebuf[256];
                int len = e ? (int)(e - p) : (int)strlen(p);
                if (len > 255) len = 255;
                memcpy(linebuf, p, (size_t)len);
                linebuf[len] = 0;
                gfx_text(UI_F13, cx + 24, log_y + 6 + (ln - skip) * 16,
                         retro ? 0x000000 : g_theme.win_fg, linebuf);
            }
            ln++;
            if (!e)
                break;
            p = e + 1;
        }
        gfx_reset_clip();
    }

    gfx_text(UI_F13, cx + 24, cy + ch - 18, g_theme.win_dim,
             "pkg install firefox · pkg remove firefox");

    if (g_pkgui.busy)
        pkgui_progress(cx, cy, cw, ch);
}

static void pkg_click(ui_window_t *w, int mx, int my)
{
    (void)w;
    if (g_pkgui.busy)
        return;
    for (int i = 0; i < g_pkgui.row_count; i++) {
        package_t *p = pkg_at(i);
        if (app_in_rect(mx, my, g_pkgui.btn_rect[i][0], g_pkgui.btn_rect[i][1],
                    g_pkgui.btn_rect[i][2], g_pkgui.btn_rect[i][3])) {
            pkgui_start(p->installed ? 2 : 1, i);
            return;
        }
        if (app_in_rect(mx, my, g_pkgui.row_rect[i][0], g_pkgui.row_rect[i][1],
                    g_pkgui.row_rect[i][2], g_pkgui.row_rect[i][3])) {
            g_pkgui.selected = i;
            if (p->installed && p->app == APP_BROWSER && g_mouse.double_click)
                ui_open_app(p->app);
            g_ui.dirty = true;
            return;
        }
    }
}

/* ---------------------------------------------------------------- */
/* browser                                                           */
/* ---------------------------------------------------------------- */

enum {
    BR_START = 0,
    BR_ABOUT,
    BR_README,
    BR_PKG,
    BR_ERROR,
};

typedef struct browser_state {
    char url[256];
    char addr[256];
    int addr_len;
    int page;
    bool editing;
    int link_rect[8][4];
    int link_target[8];
    int link_count;
    int tb_rect[4][4];
    int addr_rect[4];
    int go_rect[4];
    int install_rect[4];
    char status[128];
    bool installing;
    uint32_t install_t0;
} browser_state_t;

static browser_state_t g_br;

static void br_navigate(const char *url)
{
    strncpy(g_br.url, url ? url : "xtx://start", sizeof(g_br.url) - 1);
    g_br.url[sizeof(g_br.url) - 1] = 0;
    g_br.editing = false;
    if (strcmp(g_br.url, "xtx://start") == 0)
        g_br.page = BR_START;
    else if (strcmp(g_br.url, "xtx://about") == 0)
        g_br.page = BR_ABOUT;
    else if (strcmp(g_br.url, "xtx://readme") == 0 ||
             strcmp(g_br.url, "file:///home/user/readme.md") == 0)
        g_br.page = BR_README;
    else if (strcmp(g_br.url, "xtx://pkg") == 0)
        g_br.page = BR_PKG;
    else
        g_br.page = BR_ERROR;
    strncpy(g_br.addr, g_br.url, sizeof(g_br.addr) - 1);
    g_br.addr[sizeof(g_br.addr) - 1] = 0;
    g_br.addr_len = (int)strlen(g_br.addr);
}

static void br_init(void)
{
    if (g_br.url[0] == 0)
        br_navigate("xtx://start");
}

static void br_link(int x, int y, const char *label, int target, int *count)
{
    int tw = gfx_text_w(UI_F15, label);
    uint32_t color = g_theme.retro ? 0x000080 : g_theme.accent;
    gfx_text(UI_F15, x, y, color, label);
    gfx_fill(x, y + UI_F15->cell_h - 2, tw, 1, color);
    int i = *count;
    if (i < 8) {
        g_br.link_rect[i][0] = x;
        g_br.link_rect[i][1] = y;
        g_br.link_rect[i][2] = tw;
        g_br.link_rect[i][3] = UI_F15->cell_h;
        g_br.link_target[i] = target;
        (*count)++;
    }
}

static void br_toolbar_button(int idx, int x, int y, const char *label)
{
    int s = 30;
    int retro = g_theme.retro;
    if (retro) {
        gfx_fill(x, y, s, s, 0xC0C0C0);
        gfx_bevel(x, y, s, s, 1);
        gfx_outline(x, y, s, s, 0x000000);
        gfx_text_center(UI_F13, x + s / 2, y + 6, 0x000000, label);
    } else {
        gfx_round(x, y, s, s, 8, g_theme.button_bg);
        gfx_text_center(UI_F13, x + s / 2, y + 6, g_theme.win_fg, label);
    }
    g_br.tb_rect[idx][0] = x;
    g_br.tb_rect[idx][1] = y;
    g_br.tb_rect[idx][2] = s;
    g_br.tb_rect[idx][3] = s;
}

static void br_draw_page(int x, int y, int w, int h)
{
    (void)h;
    g_br.link_count = 0;
    if (g_br.page == BR_START) {
        gfx_text(UI_F22B, x, y, g_theme.retro ? 0x000000 : 0xE8541A, "Firefox");
        gfx_text(UI_F13, x, y + 40, g_theme.win_dim, "XTX Browser · локальные страницы");
        gfx_fill(x, y + 66, w - 40, 1, g_theme.win_dim);
        int ly = y + 92;
        br_link(x, ly, "О браузере", BR_ABOUT, &g_br.link_count); ly += 34;
        br_link(x, ly, "README XTXOS", BR_README, &g_br.link_count); ly += 34;
        br_link(x, ly, "Установленные пакеты", BR_PKG, &g_br.link_count); ly += 34;
        gfx_text(UI_F13, x, ly + 14, g_theme.win_dim,
                 "Сеть не поддерживается: это демонстрационный браузер, а не Mozilla Firefox.");
    } else if (g_br.page == BR_ABOUT) {
        gfx_text(UI_F22B, x, y, g_theme.retro ? 0x000000 : g_theme.win_fg, "О браузере");
        gfx_text(UI_F13, x, y + 42, g_theme.win_dim, "XTX Browser 0.2 · демо");
        const char *text =
            "Это учебный браузер с локальными страницами xtx://. Он не является "
            "Mozilla Firefox и не содержит сетевого стека. Настоящий Firefox требует "
            "Linux-совместимой ОС, paging, многозадачности, сетевого стека, "
            "динамического линкера и X11/Wayland.\n\n"
            "Доступные страницы: xtx://start, xtx://about, xtx://readme, xtx://pkg.";
        wrap_text(UI_F13, x, y + 72, w - 40, g_theme.win_fg, text, 12);
    } else if (g_br.page == BR_README) {
        gfx_text(UI_F22B, x, y, g_theme.retro ? 0x000000 : g_theme.win_fg, "README");
        fs_node_t *n = fs_resolve(fs_root(), "/home/user/readme.md");
        wrap_text(UI_F13, x, y + 46, w - 40, g_theme.win_fg,
                  n && n->content ? n->content : "readme.md не найден", 18);
    } else if (g_br.page == BR_PKG) {
        gfx_text(UI_F22B, x, y, g_theme.retro ? 0x000000 : g_theme.win_fg, "Пакеты");
        int ly = y + 46;
        for (int i = 0; i < pkg_count(); i++) {
            package_t *p = pkg_at(i);
            char line[160];
            ksnprintf(line, sizeof(line), "%s %s — %s", p->name, p->version,
                      p->installed ? "установлен" : "не установлен");
            gfx_text(UI_F13, x, ly, g_theme.win_fg, line);
            ly += 26;
        }
        gfx_text(UI_F13, x, ly + 10, g_theme.win_dim, "Управление: pkg install firefox");
    } else {
        gfx_text(UI_F22B, x, y, g_theme.retro ? 0x000000 : g_theme.win_fg,
                 "Страница недоступна");
        gfx_text(UI_F13, x, y + 42, g_theme.win_dim, g_br.url);
        const char *text =
            "Демо-браузер не имеет доступа к сети. Доступны только локальные "
            "страницы xtx://start, xtx://about, xtx://readme и xtx://pkg.";
        wrap_text(UI_F13, x, y + 74, w - 40, g_theme.win_fg, text, 6);
    }
}

static void browser_draw(ui_window_t *w)
{
    br_init();
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    if (!pkg_app_installed(APP_BROWSER)) {
        gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);
        gfx_text_center(UI_F22B, cx + cw / 2, cy + 90, 0xE8541A, "Firefox");
        gfx_text_center(UI_F15B, cx + cw / 2, cy + 140, g_theme.win_fg,
                        "Пакет firefox не установлен");
        const char *msg = "Установите демо-браузер через менеджер пакетов. "
                          "Это локальный учебный браузер, а не Mozilla Firefox.";
        int yy = cy + 180;
        wrap_text(UI_F13, cx + 60, yy, cw - 120, g_theme.win_dim, msg,
                  g_br.installing ? 4 : 5);
        int bw = 240, bh = 40, bx = cx + cw / 2 - bw / 2, by = cy + 270;
        if (g_br.installing) {
            g_br.install_rect[2] = 0;
            uint32_t accent = retro ? 0x000080 : g_theme.accent;
            uint32_t dim = retro ? 0x606060 : g_theme.win_dim;
            uint32_t track = retro ? 0xC0C0C0 : g_theme.button_bg;
            gfx_spinner(cx + cw / 2, cy + 246, 18,
                        (int)((pit_uptime_ms() / 55) % 12), accent);
            int prog = (int)((pit_uptime_ms() - g_br.install_t0) * 100 / PKGUI_MS);
            if (prog < 0) prog = 0;
            if (prog > 100) prog = 100;
            gfx_round(bx, by, bw, 8, 4, track);
            if (prog > 0)
                gfx_round(bx, by, bw * prog / 100, 8, 4, accent);
            gfx_text_center(UI_F13, cx + cw / 2, by + 16, dim, "Установка firefox…");
        } else {
            g_br.install_rect[0] = bx; g_br.install_rect[1] = by;
            g_br.install_rect[2] = bw; g_br.install_rect[3] = bh;
            if (retro) {
                gfx_fill(bx, by, bw, bh, 0xC0C0C0);
                gfx_bevel(bx, by, bw, bh, 1);
                gfx_outline(bx, by, bw, bh, 0x000000);
                gfx_text_center(UI_F15B, bx + bw / 2, by + 9, 0x000000, "Установить пакет firefox");
            } else {
                gfx_round(bx, by, bw, bh, 10, g_theme.accent);
                gfx_text_center(UI_F15B, bx + bw / 2, by + 8, 0xFFFFFF, "Установить пакет firefox");
            }
        }
        return;
    }

    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.panel_bg);
    int tb_y = cy + 10;
    br_toolbar_button(0, cx + 16, tb_y, "<");
    br_toolbar_button(1, cx + 50, tb_y, ">");
    br_toolbar_button(2, cx + 84, tb_y, "R");
    br_toolbar_button(3, cx + 118, tb_y, "H");

    int ax = cx + 160, ay = tb_y + 2, aw = cw - 250, ah = 26;
    g_br.addr_rect[0] = ax; g_br.addr_rect[1] = ay;
    g_br.addr_rect[2] = aw; g_br.addr_rect[3] = ah;
    if (retro) {
        gfx_fill(ax, ay, aw, ah, 0xFFFFFF);
        gfx_bevel(ax, ay, aw, ah, 0);
        gfx_outline(ax, ay, aw, ah, 0x000000);
    } else {
        gfx_round(ax, ay, aw, ah, 8, g_theme.content_bg);
    }
    gfx_set_clip(ax + 8, ay, ax + aw - 8, ay + ah);
    const char *shown = g_br.editing ? g_br.addr : g_br.url;
    gfx_text(UI_F13, ax + 8, ay + 4, g_theme.win_fg, shown);
    if (g_br.editing) {
        int tw = gfx_text_w(UI_F13, shown);
        gfx_fill(ax + 9 + tw, ay + 5, 1, 16, g_theme.win_fg);
    }
    gfx_reset_clip();

    int gw = 74, gx = cx + cw - gw - 16;
    g_br.go_rect[0] = gx; g_br.go_rect[1] = tb_y; g_br.go_rect[2] = gw; g_br.go_rect[3] = 30;
    if (retro) {
        gfx_fill(gx, tb_y, gw, 30, 0xC0C0C0);
        gfx_bevel(gx, tb_y, gw, 30, 1);
        gfx_outline(gx, tb_y, gw, 30, 0x000000);
        gfx_text_center(UI_F13, gx + gw / 2, tb_y + 6, 0x000000, "Перейти");
    } else {
        gfx_round(gx, tb_y, gw, 30, 8, g_theme.accent);
        gfx_text_center(UI_F13, gx + gw / 2, tb_y + 6, 0xFFFFFF, "Перейти");
    }

    gfx_fill(cx, cy + 52, cw, 1, g_theme.win_dim);
    int px = cx + 24, py = cy + 66;
    gfx_fill(px - 24, py - 10, cw, ch - 56, g_theme.content_bg);
    br_draw_page(px, py, cw - 48, ch - 70);
    (void)ch;
}

static void browser_click(ui_window_t *w, int mx, int my)
{
    if (!pkg_app_installed(APP_BROWSER)) {
        if (!g_br.installing &&
            app_in_rect(mx, my, g_br.install_rect[0], g_br.install_rect[1],
                        g_br.install_rect[2], g_br.install_rect[3])) {
            g_br.installing = true;
            g_br.install_t0 = pit_uptime_ms();
            g_ui.dirty = true;
        }
        return;
    }
    for (int i = 0; i < 4; i++) {
        if (app_in_rect(mx, my, g_br.tb_rect[i][0], g_br.tb_rect[i][1],
                    g_br.tb_rect[i][2], g_br.tb_rect[i][3])) {
            if (i == 3)
                br_navigate("xtx://start");
            else if (i == 2)
                br_navigate(g_br.url);
            g_ui.dirty = true;
            return;
        }
    }
    if (app_in_rect(mx, my, g_br.addr_rect[0], g_br.addr_rect[1],
                g_br.addr_rect[2], g_br.addr_rect[3])) {
        g_br.editing = true;
        strncpy(g_br.addr, g_br.url, sizeof(g_br.addr) - 1);
        g_br.addr[sizeof(g_br.addr) - 1] = 0;
        g_br.addr_len = (int)strlen(g_br.addr);
        g_ui.dirty = true;
        return;
    }
    if (app_in_rect(mx, my, g_br.go_rect[0], g_br.go_rect[1],
                g_br.go_rect[2], g_br.go_rect[3])) {
        g_br.addr[g_br.addr_len] = 0;
        br_navigate(g_br.addr);
        g_ui.dirty = true;
        return;
    }
    for (int i = 0; i < g_br.link_count; i++) {
        if (app_in_rect(mx, my, g_br.link_rect[i][0], g_br.link_rect[i][1],
                    g_br.link_rect[i][2], g_br.link_rect[i][3])) {
            switch (g_br.link_target[i]) {
            case BR_ABOUT: br_navigate("xtx://about"); break;
            case BR_README: br_navigate("xtx://readme"); break;
            case BR_PKG: br_navigate("xtx://pkg"); break;
            default: br_navigate("xtx://start"); break;
            }
            g_ui.dirty = true;
            return;
        }
    }
}

static void browser_key(key_event_t *ev)
{
    if (!pkg_app_installed(APP_BROWSER))
        return;
    if (!g_br.editing) {
        if (ev->code == '1') { br_navigate("xtx://about"); g_ui.dirty = true; return; }
        if (ev->code == '2') { br_navigate("xtx://readme"); g_ui.dirty = true; return; }
        if (ev->code == '3') { br_navigate("xtx://pkg"); g_ui.dirty = true; return; }
        if (ev->code == 'h' || ev->code == 'H') { br_navigate("xtx://start"); g_ui.dirty = true; return; }
    }
    if (g_br.editing) {
        if (ev->code == '\n') {
            g_br.addr[g_br.addr_len] = 0;
            br_navigate(g_br.addr);
        } else if (ev->code == '\b') {
            if (g_br.addr_len > 0)
                g_br.addr[--g_br.addr_len] = 0;
        } else if (ev->code == 27 || ev->code == KEY_ESC) {
            g_br.editing = false;
        } else if (ev->ch >= 32 && ev->ch < 127) {
            if (g_br.addr_len < 200) {
                g_br.addr[g_br.addr_len++] = (char)ev->ch;
                g_br.addr[g_br.addr_len] = 0;
            }
        }
        g_ui.dirty = true;
    }
}

/* ---------------------------------------------------------------- */
/* dispatch                                                          */
/* ---------------------------------------------------------------- */

void app_open(int app, ui_window_t *w)
{
    switch (app) {
    case APP_FILES:
        strcpy(w->title, "Файлы");
        files_init();
        break;
    case APP_TERM:
        strcpy(w->title, "Терминал — xtx@xtxos");
        g_term.ready = false;
        break;
    case APP_CALC:
        strcpy(w->title, "Калькулятор");
        break;
    case APP_SETTINGS:
        strcpy(w->title, "Настройки");
        break;
    case APP_ABOUT:
        strcpy(w->title, "Об этом компьютере");
        break;
    case APP_PKG:
        strcpy(w->title, "Пакеты");
        break;
    case APP_BROWSER:
        strcpy(w->title, "Firefox — XTX Browser");
        break;
    default:
        strcpy(w->title, "Окно");
        break;
    }
}

void app_close(int app, ui_window_t *w)
{
    (void)app;
    (void)w;
}

static bool browser_tick(void)
{
    if (!g_br.installing)
        return false;
    if (pit_uptime_ms() - g_br.install_t0 < PKGUI_MS)
        return true;
    char msg[220];
    pkg_install("firefox", msg, sizeof(msg));
    g_br.installing = false;
    br_navigate("xtx://start");
    g_ui.dirty = true;
    return true;
}

bool app_tick(int app, ui_window_t *w)
{
    (void)w;
    if (app == APP_PKG)
        return pkgui_tick();
    if (app == APP_BROWSER)
        return browser_tick();
    return false;
}

void app_draw(int app, ui_window_t *w)
{
    switch (app) {
    case APP_FILES: files_draw(w); break;
    case APP_TERM: term_draw(w); break;
    case APP_CALC: calc_draw(w); break;
    case APP_SETTINGS: settings_draw(w); break;
    case APP_ABOUT: about_draw(w); break;
    case APP_PKG: pkg_draw(w); break;
    case APP_BROWSER: browser_draw(w); break;
    default: break;
    }
}

void app_click(int app, ui_window_t *w, int mx, int my, bool dbl)
{
    switch (app) {
    case APP_FILES: files_click(w, mx, my, dbl); break;
    case APP_CALC: calc_click(w, mx, my); break;
    case APP_SETTINGS: settings_click(w, mx, my); break;
    case APP_PKG: pkg_click(w, mx, my); break;
    case APP_BROWSER: browser_click(w, mx, my); break;
    case APP_TERM: g_ui.dirty = true; break;
    default: break;
    }
}

void app_key(int app, ui_window_t *w, key_event_t *ev)
{
    switch (app) {
    case APP_FILES: files_key(w, ev); break;
    case APP_TERM: term_key(w, ev); break;
    case APP_CALC: calc_key(ev); break;
    case APP_BROWSER: browser_key(ev); break;
    default: break;
    }
}

void app_resize(int app, ui_window_t *w)
{
    if (app == APP_TERM) {
        g_term.ready = false;
        term_setup(w);
    }
}
