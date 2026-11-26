#include "ui.h"
#include "gfx.h"
#include "fs.h"
#include "string.h"
#include "pit.h"
#include "rtc.h"
#include "pkg.h"
#include "version.h"

/*
 * New applications of XTXOS 1.0:
 *   APP_EDITOR    — small text editor for the RAM filesystem
 *   APP_CALENDAR  — month view with selection and today marker
 *   APP_UPDATE    — update center with release notes and pkg integration
 */

static bool in_rect(int mx, int my, int x, int y, int w, int h)
{
    return mx >= x && my >= y && mx < x + w && my < y + h;
}

static void append_text(char *buf, size_t cap, const char *text)
{
    size_t n = strlen(buf);
    while (*text && n + 1 < cap)
        buf[n++] = *text++;
    buf[n] = 0;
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

/* ---------------------------------------------------------------- */
/* text editor                                                       */
/* ---------------------------------------------------------------- */

#define ED_FILES 16
#define ED_TEXT  2048

typedef struct editor_state {
    fs_node_t *cwd;
    fs_node_t *files[ED_FILES];
    int count, selected;
    char text[ED_TEXT];
    int len, pos;
    char path[96];
    char status[128];
    int save_rect[4], new_rect[4];
    int row_rect[ED_FILES][4];
} editor_state_t;

static editor_state_t g_ed;

static void ed_load(int index)
{
    if (index < 0 || index >= g_ed.count)
        return;
    g_ed.selected = index;
    fs_path(g_ed.files[index], g_ed.path, sizeof(g_ed.path));
    const char *src = g_ed.files[index]->content ? g_ed.files[index]->content : "";
    strncpy(g_ed.text, src, sizeof(g_ed.text) - 1);
    g_ed.text[sizeof(g_ed.text) - 1] = 0;
    g_ed.len = (int)strlen(g_ed.text);
    g_ed.pos = g_ed.len;
    ksnprintf(g_ed.status, sizeof(g_ed.status), "Открыт: %s", g_ed.path);
}

static void ed_rescan(void)
{
    g_ed.cwd = fs_resolve(fs_root(), "/home/user");
    g_ed.count = 0;
    if (g_ed.cwd)
        for (fs_node_t *n = g_ed.cwd->first_child;
             n && g_ed.count < ED_FILES; n = n->next)
            if (!n->dir)
                g_ed.files[g_ed.count++] = n;

    fs_node_t *docs = fs_resolve(fs_root(), "/home/user/Документы");
    if (docs)
        for (fs_node_t *n = docs->first_child;
             n && g_ed.count < ED_FILES; n = n->next)
            if (!n->dir)
                g_ed.files[g_ed.count++] = n;

    if (g_ed.count == 0) {
        g_ed.text[0] = 0;
        g_ed.len = g_ed.pos = 0;
        g_ed.path[0] = 0;
    } else {
        ed_load(g_ed.selected < g_ed.count ? g_ed.selected : 0);
    }
}

void ed_open(void)
{
    g_ed.selected = 0;
    ed_rescan();
    strcpy(g_ed.status, "Выберите файл слева. Ctrl+S — сохранить, Enter — новая строка.");
    g_ui.dirty = true;
}

static void ed_save(void)
{
    if (g_ed.selected < 0 || g_ed.selected >= g_ed.count) {
        strcpy(g_ed.status, "Нет выбранного файла для сохранения.");
        return;
    }
    g_ed.text[g_ed.len] = 0;
    if (fs_write(g_ed.files[g_ed.selected], g_ed.text)) {
        ksnprintf(g_ed.status, sizeof(g_ed.status), "Сохранено: %s (%d B)",
                  g_ed.path, g_ed.len);
    } else {
        strcpy(g_ed.status, "Ошибка записи файла.");
    }
    g_ui.dirty = true;
}

static void ed_new_file(void)
{
    fs_node_t *parent = fs_resolve(fs_root(), "/home/user");
    const char *name = "Новый файл.txt";
    fs_node_t *n = fs_create(parent, name, false, "");
    if (!n) {
        strcpy(g_ed.status, "Не удалось создать файл (нет свободных узлов?).");
        g_ui.dirty = true;
        return;
    }
    g_ed.selected = 0;
    ed_rescan();
    for (int i = 0; i < g_ed.count; i++)
        if (g_ed.files[i] == n)
            ed_load(i);
    ksnprintf(g_ed.status, sizeof(g_ed.status), "Создан: /home/user/%s", name);
    g_ui.dirty = true;
}

static void ed_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;

    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);

    int side = 230;
    if (retro) {
        gfx_fill(cx, cy, side, ch, 0xC0C0C0);
        gfx_bevel(cx, cy, side, ch, 1);
    } else {
        gfx_fill(cx, cy, side, ch, g_theme.panel_bg);
        gfx_fill(cx + side, cy, 1, ch, g_theme.border);
    }
    gfx_text(UI_F13, cx + 18, cy + 16, dim, "ФАЙЛЫ");

    for (int i = 0; i < g_ed.count && i < ED_FILES; i++) {
        int ry = cy + 42 + i * 30;
        g_ed.row_rect[i][0] = cx + 8;
        g_ed.row_rect[i][1] = ry;
        g_ed.row_rect[i][2] = side - 16;
        g_ed.row_rect[i][3] = 26;
        if (i == g_ed.selected) {
            if (retro) {
                gfx_fill(cx + 8, ry, side - 16, 26, 0x000080);
                gfx_text(UI_F13, cx + 18, ry + 5, 0xFFFFFF, g_ed.files[i]->name);
            } else {
                gfx_round(cx + 8, ry, side - 16, 26, 7, g_theme.active_bg);
                gfx_text(UI_F13, cx + 18, ry + 5, fg, g_ed.files[i]->name);
            }
        } else {
            gfx_text(UI_F13, cx + 18, ry + 5, dim, g_ed.files[i]->name);
        }
    }

    int tx = cx + side + 22, ty = cy + 18;
    gfx_text(UI_F15B, tx, ty, fg, "Текстовый редактор");
    gfx_text(UI_F13, tx, ty + 25, dim,
             g_ed.path[0] ? g_ed.path : "(файл не выбран)");

    int text_y = ty + 54;
    int cell = UI_F15->cell_h;
    int max_lines = (ch - 150) / cell;
    if (max_lines < 1)
        max_lines = 1;

    int line = 0, col = 0;
    for (int i = 0; i < g_ed.pos && i < g_ed.len; i++) {
        if (g_ed.text[i] == '\n') {
            line++;
            col = 0;
        } else {
            col++;
        }
    }

    const char *p = g_ed.text;
    int cur_line = 0;
    gfx_set_clip(tx, text_y - 2, cx + cw - 12, text_y + max_lines * cell);
    while (*p && cur_line < max_lines) {
        const char *e = strchr(p, '\n');
        int len = e ? (int)(e - p) : (int)strlen(p);
        if (len > 120)
            len = 120;
        char linebuf[121];
        memcpy(linebuf, p, (size_t)len);
        linebuf[len] = 0;
        int ly = text_y + cur_line * cell;
        gfx_text(UI_F15, tx, ly, fg, linebuf);
        if (cur_line == line) {
            int cw_cursor = 0;
            for (int i = 0; i < col && i < len; i++) {
                char u[2] = { linebuf[i], 0 };
                cw_cursor += gfx_text_w(UI_F15, u);
            }
            if (((pit_uptime_ms() / 480) & 1) == 0)
                gfx_fill(tx + cw_cursor, ly, 2, cell - 2,
                         retro ? 0x000080 : g_theme.accent);
        }
        cur_line++;
        if (!e)
            break;
        p = e + 1;
    }
    gfx_reset_clip();

    int by = cy + ch - 52;
    g_ed.save_rect[0] = tx;
    g_ed.save_rect[1] = by;
    g_ed.save_rect[2] = 150;
    g_ed.save_rect[3] = 36;
    g_ed.new_rect[0] = tx + 160;
    g_ed.new_rect[1] = by;
    g_ed.new_rect[2] = 170;
    g_ed.new_rect[3] = 36;
    bool h1 = in_rect(g_mouse.x, g_mouse.y, tx, by, 150, 36);
    bool h2 = in_rect(g_mouse.x, g_mouse.y, tx + 160, by, 170, 36);
    if (retro) {
        gfx_fill(tx, by, 150, 36, 0xC0C0C0);
        gfx_bevel(tx, by, 150, 36, h1 ? 0 : 1);
        gfx_outline(tx, by, 150, 36, 0x000000);
        gfx_fill(tx + 160, by, 170, 36, 0xC0C0C0);
        gfx_bevel(tx + 160, by, 170, 36, h2 ? 0 : 1);
        gfx_outline(tx + 160, by, 170, 36, 0x000000);
        gfx_text_center(UI_F13, tx + 75, by + 10, 0x000000, "Сохранить");
        gfx_text_center(UI_F13, tx + 245, by + 10, 0x000000, "Новый файл");
    } else {
        gfx_round(tx, by, 150, 36, 9,
                  h1 ? gfx_blend(g_theme.accent, 0xFFFFFF, 30) : g_theme.accent);
        gfx_round(tx + 160, by, 170, 36, 9,
                  h2 ? gfx_blend(g_theme.button_bg, 0xFFFFFF, 30) : g_theme.button_bg);
        gfx_text_center(UI_F13, tx + 75, by + 10, 0xFFFFFF, "Сохранить");
        gfx_text_center(UI_F13, tx + 245, by + 10, fg, "Новый файл");
    }

    gfx_text(UI_F13, cx + 18, cy + ch - 22, dim, g_ed.status);
}

static void ed_click(ui_window_t *w, int mx, int my)
{
    (void)w;
    for (int i = 0; i < g_ed.count; i++)
        if (in_rect(mx, my, g_ed.row_rect[i][0], g_ed.row_rect[i][1],
                    g_ed.row_rect[i][2], g_ed.row_rect[i][3])) {
            ed_load(i);
            return;
        }
    if (in_rect(mx, my, g_ed.save_rect[0], g_ed.save_rect[1],
                g_ed.save_rect[2], g_ed.save_rect[3])) {
        ed_save();
        return;
    }
    if (in_rect(mx, my, g_ed.new_rect[0], g_ed.new_rect[1],
                g_ed.new_rect[2], g_ed.new_rect[3]))
        ed_new_file();
}

static void ed_key(key_event_t *ev)
{
    if (ev->ctrl && (ev->ch == 's' || ev->ch == 'S')) {
        ed_save();
        return;
    }
    if (ev->code == KEY_ESC || ev->code == 27)
        return;

    if (ev->code == '\b') {
        if (g_ed.pos > 0) {
            int start = g_ed.pos - 1;
            while (start > 0 && ((uint8_t)g_ed.text[start] & 0xC0) == 0x80)
                start--;
            int n = g_ed.pos - start;
            memmove(g_ed.text + start, g_ed.text + g_ed.pos,
                    (size_t)(g_ed.len - g_ed.pos));
            g_ed.len -= n;
            g_ed.pos = start;
            g_ed.text[g_ed.len] = 0;
        }
        g_ui.dirty = true;
        return;
    }
    if (ev->code == '\n') {
        if (g_ed.len + 1 < ED_TEXT) {
            memmove(g_ed.text + g_ed.pos + 1, g_ed.text + g_ed.pos,
                    (size_t)(g_ed.len - g_ed.pos));
            g_ed.text[g_ed.pos++] = '\n';
            g_ed.len++;
            g_ed.text[g_ed.len] = 0;
        }
        g_ui.dirty = true;
        return;
    }
    if (ev->code == KEY_LEFT || ev->code == KEY_RIGHT ||
        ev->code == KEY_HOME || ev->code == KEY_END) {
        if (ev->code == KEY_LEFT && g_ed.pos > 0)
            g_ed.pos--;
        else if (ev->code == KEY_RIGHT && g_ed.pos < g_ed.len)
            g_ed.pos++;
        else if (ev->code == KEY_HOME) {
            while (g_ed.pos > 0 && g_ed.text[g_ed.pos - 1] != '\n')
                g_ed.pos--;
        } else if (ev->code == KEY_END) {
            while (g_ed.pos < g_ed.len && g_ed.text[g_ed.pos] != '\n')
                g_ed.pos++;
        }
        g_ui.dirty = true;
        return;
    }
    if (ev->ch >= 32 && ev->ch < 0x10000) {
        char u[8];
        int n = utf8_encode(ev->ch, u);
        if (g_ed.len + n < ED_TEXT) {
            memmove(g_ed.text + g_ed.pos + n, g_ed.text + g_ed.pos,
                    (size_t)(g_ed.len - g_ed.pos));
            memcpy(g_ed.text + g_ed.pos, u, (size_t)n);
            g_ed.pos += n;
            g_ed.len += n;
            g_ed.text[g_ed.len] = 0;
            g_ui.dirty = true;
        }
    }
}

/* ---------------------------------------------------------------- */
/* calendar                                                          */
/* ---------------------------------------------------------------- */

typedef struct cal_state {
    int year, month, day;
    int view_year, view_month, sel_day;
    int prev_rect[4], next_rect[4], today_rect[4];
    int day_rect[42][4];
} cal_state_t;

static cal_state_t g_cal;

static const char *month_ru(int m)
{
    static const char *names[12] = {
        "Январь", "Февраль", "Март", "Апрель", "Май", "Июнь",
        "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"
    };
    if (m < 1 || m > 12)
        return "?";
    return names[m - 1];
}

static const char *weekday_ru(int w)
{
    static const char *names[7] = {
        "Воскресенье", "Понедельник", "Вторник", "Среда",
        "Четверг", "Пятница", "Суббота"
    };
    return names[w & 7];
}

static int days_in_month(int y, int m)
{
    static const int dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12)
        return 30;
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dm[m - 1];
}

/* 0 = Sunday */
static int weekday_of(int y, int m, int d)
{
    int z = y - (m <= 2);
    int era = z / 400;
    int yoe = z - era * 400;
    int mp = m + (m > 2 ? -3 : 9);
    int doy = (153 * mp + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = (long long)era * 146097 + doe - 719468;
    int w = (int)((days + 4) % 7);
    return w < 0 ? w + 7 : w;
}

void cal_open(void)
{
    datetime_t dt;
    rtc_read(&dt);
    g_cal.year = g_cal.view_year = dt.year;
    g_cal.month = g_cal.view_month = dt.month;
    g_cal.day = g_cal.sel_day = dt.day;
    g_ui.dirty = true;
}

static void cal_shift_month(int delta)
{
    g_cal.view_month += delta;
    while (g_cal.view_month < 1) {
        g_cal.view_month = 12;
        g_cal.view_year--;
    }
    while (g_cal.view_month > 12) {
        g_cal.view_month = 1;
        g_cal.view_year++;
    }
    int max = days_in_month(g_cal.view_year, g_cal.view_month);
    if (g_cal.sel_day > max)
        g_cal.sel_day = max;
    g_ui.dirty = true;
}

static void cal_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;
    uint32_t accent = retro ? 0x000080 : g_theme.accent;

    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);
    gfx_text(UI_F22B, cx + 24, cy + 16, fg, "Календарь");

    char title[96];
    ksnprintf(title, sizeof(title), "%s %d", month_ru(g_cal.view_month), g_cal.view_year);
    gfx_text(UI_F15B, cx + 24, cy + 52, fg, title);

    g_cal.prev_rect[0] = cx + cw - 112;
    g_cal.prev_rect[1] = cy + 16;
    g_cal.prev_rect[2] = 36;
    g_cal.prev_rect[3] = 34;
    g_cal.next_rect[0] = cx + cw - 68;
    g_cal.next_rect[1] = cy + 16;
    g_cal.next_rect[2] = 36;
    g_cal.next_rect[3] = 34;
    g_cal.today_rect[0] = cx + 24;
    g_cal.today_rect[1] = cy + 78;
    g_cal.today_rect[2] = 110;
    g_cal.today_rect[3] = 30;

    if (retro) {
        gfx_fill(g_cal.prev_rect[0], g_cal.prev_rect[1], 36, 34, 0xC0C0C0);
        gfx_bevel(g_cal.prev_rect[0], g_cal.prev_rect[1], 36, 34, 1);
        gfx_outline(g_cal.prev_rect[0], g_cal.prev_rect[1], 36, 34, 0x000000);
        gfx_fill(g_cal.next_rect[0], g_cal.next_rect[1], 36, 34, 0xC0C0C0);
        gfx_bevel(g_cal.next_rect[0], g_cal.next_rect[1], 36, 34, 1);
        gfx_outline(g_cal.next_rect[0], g_cal.next_rect[1], 36, 34, 0x000000);
        gfx_fill(g_cal.today_rect[0], g_cal.today_rect[1], 110, 30, 0xC0C0C0);
        gfx_bevel(g_cal.today_rect[0], g_cal.today_rect[1], 110, 30, 1);
        gfx_outline(g_cal.today_rect[0], g_cal.today_rect[1], 110, 30, 0x000000);
    } else {
        gfx_round(g_cal.prev_rect[0], g_cal.prev_rect[1], 36, 34, 9, g_theme.button_bg);
        gfx_round(g_cal.next_rect[0], g_cal.next_rect[1], 36, 34, 9, g_theme.button_bg);
        gfx_round(g_cal.today_rect[0], g_cal.today_rect[1], 110, 30, 8, g_theme.button_bg);
    }
    gfx_text_center(UI_F15B, cx + cw - 94, cy + 22, fg, "<");
    gfx_text_center(UI_F15B, cx + cw - 50, cy + 22, fg, ">");
    gfx_text_center(UI_F13, cx + 79, cy + 85, fg, "Сегодня");

    static const char *wd[7] = { "Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб" };
    int grid_x = cx + 24;
    int grid_y = cy + 124;
    int cell_w = (cw - 48) / 7;
    int cell_h = 40;
    for (int i = 0; i < 7; i++)
        gfx_text_center(UI_F13, grid_x + i * cell_w + cell_w / 2, grid_y, dim, wd[i]);

    int first = weekday_of(g_cal.view_year, g_cal.view_month, 1);
    int ndays = days_in_month(g_cal.view_year, g_cal.view_month);
    for (int i = 0; i < 42; i++) {
        int d = i - first + 1;
        int row = i / 7, col = i % 7;
        int x = grid_x + col * cell_w;
        int y = grid_y + 26 + row * cell_h;
        g_cal.day_rect[i][0] = x;
        g_cal.day_rect[i][1] = y;
        g_cal.day_rect[i][2] = cell_w;
        g_cal.day_rect[i][3] = cell_h - 4;
        if (d < 1 || d > ndays)
            continue;

        bool is_today = (g_cal.view_year == g_cal.year &&
                         g_cal.view_month == g_cal.month && d == g_cal.day);
        bool selected = d == g_cal.sel_day;
        if (selected) {
            if (retro) {
                gfx_fill(x + 4, y + 2, cell_w - 8, cell_h - 8, 0x000080);
            } else {
                gfx_round(x + 4, y + 2, cell_w - 8, cell_h - 8, 8, accent);
            }
        }
        char buf[8];
        ksnprintf(buf, sizeof(buf), "%d", d);
        uint32_t color = selected && !retro ? 0xFFFFFF :
                         (is_today ? accent : fg);
        gfx_text_center(UI_F15B, x + cell_w / 2, y + 10, color, buf);
        if (is_today)
            gfx_fill(x + cell_w / 2 - 3, y + cell_h - 12, 6, 2, accent);
    }

    int info_y = grid_y + 26 + 6 * cell_h + 8;
    if (info_y + 60 < cy + ch) {
        gfx_fill(cx + 24, info_y, cw - 48, 1, g_theme.border);
        char info[160];
        ksnprintf(info, sizeof(info),
                  "Выбрано: %02d.%02d.%d · %s", g_cal.sel_day, g_cal.view_month,
                  g_cal.view_year,
                  weekday_ru(weekday_of(g_cal.view_year, g_cal.view_month,
                                        g_cal.sel_day)));
        gfx_text(UI_F15, cx + 24, info_y + 14, fg, info);
        ksnprintf(info, sizeof(info), "Сегодня: %02d.%02d.%d · %s",
                  g_cal.day, g_cal.month, g_cal.year,
                  weekday_ru(weekday_of(g_cal.year, g_cal.month, g_cal.day)));
        gfx_text(UI_F13, cx + 24, info_y + 38, dim, info);
    }
}

static void cal_click(ui_window_t *w, int mx, int my)
{
    (void)w;
    if (in_rect(mx, my, g_cal.prev_rect[0], g_cal.prev_rect[1],
                g_cal.prev_rect[2], g_cal.prev_rect[3])) {
        cal_shift_month(-1);
        return;
    }
    if (in_rect(mx, my, g_cal.next_rect[0], g_cal.next_rect[1],
                g_cal.next_rect[2], g_cal.next_rect[3])) {
        cal_shift_month(1);
        return;
    }
    if (in_rect(mx, my, g_cal.today_rect[0], g_cal.today_rect[1],
                g_cal.today_rect[2], g_cal.today_rect[3])) {
        cal_open();
        return;
    }
    for (int i = 0; i < 42; i++)
        if (in_rect(mx, my, g_cal.day_rect[i][0], g_cal.day_rect[i][1],
                    g_cal.day_rect[i][2], g_cal.day_rect[i][3])) {
            int first = weekday_of(g_cal.view_year, g_cal.view_month, 1);
            int d = i - first + 1;
            int max = days_in_month(g_cal.view_year, g_cal.view_month);
            if (d >= 1 && d <= max)
                g_cal.sel_day = d;
            g_ui.dirty = true;
            return;
        }
}

static void cal_key(key_event_t *ev)
{
    if (ev->code == KEY_LEFT && g_cal.sel_day > 1)
        g_cal.sel_day--;
    else if (ev->code == KEY_RIGHT && g_cal.sel_day <
             days_in_month(g_cal.view_year, g_cal.view_month))
        g_cal.sel_day++;
    else if (ev->code == KEY_UP)
        g_cal.sel_day -= 7;
    else if (ev->code == KEY_DOWN)
        g_cal.sel_day += 7;
    else if (ev->code == '+' || ev->code == '=')
        cal_shift_month(1);
    else if (ev->code == '-' || ev->code == '_')
        cal_shift_month(-1);
    else
        return;

    if (g_cal.sel_day < 1)
        g_cal.sel_day = 1;
    int max = days_in_month(g_cal.view_year, g_cal.view_month);
    if (g_cal.sel_day > max)
        g_cal.sel_day = max;
    g_ui.dirty = true;
}

/* ---------------------------------------------------------------- */
/* update center                                                     */
/* ---------------------------------------------------------------- */

typedef struct upd_state {
    bool busy;
    uint32_t t0;
    int mode;                    /* 1 — check, 2 — install */
    char status[1024];
    int check_rect[4], install_rect[4];
} upd_state_t;

static upd_state_t g_upd;

void upd_open(void)
{
    if (!g_upd.status[0])
        strcpy(g_upd.status,
               "Система обновлена. Для проверки репозиториев нажмите «Проверить».\n"
               "Готово. Текущая версия: XTXOS 1.0.");
    g_ui.dirty = true;
}

bool upd_tick(void)
{
    if (!g_upd.busy)
        return false;
    if (pit_uptime_ms() - g_upd.t0 < 1200)
        return true;

    char msg[1024];
    int mode = g_upd.mode;
    g_upd.busy = false;
    g_upd.mode = 0;

    if (mode == 1) {
        pkg_update_repos(msg, sizeof(msg));
        strncpy(g_upd.status, msg, sizeof(g_upd.status) - 1);
        g_upd.status[sizeof(g_upd.status) - 1] = 0;
        append_text(g_upd.status, sizeof(g_upd.status),
                        "Проверка завершена. Система актуальна (XTXOS 1.0).\n");
    } else {
        pkg_update_repos(msg, sizeof(msg));
        char msg2[1024];
        pkg_upgrade(msg2, sizeof(msg2));
        strncpy(g_upd.status, msg, sizeof(g_upd.status) - 1);
        g_upd.status[sizeof(g_upd.status) - 1] = 0;
        append_text(g_upd.status, sizeof(g_upd.status), "\n");
        append_text(g_upd.status, sizeof(g_upd.status), msg2);
    }
    g_ui.dirty = true;
    return true;
}

static void upd_draw(ui_window_t *w)
{
    int cx = ui_content_x(w), cy = ui_content_y(w);
    int cw = ui_content_w(w), ch = ui_content_h(w);
    int retro = g_theme.retro;
    uint32_t fg = retro ? 0x000000 : g_theme.win_fg;
    uint32_t dim = retro ? 0x404040 : g_theme.win_dim;
    uint32_t accent = retro ? 0x000080 : g_theme.accent;

    gfx_fill(cx, cy, cw, ch, retro ? 0xC0C0C0 : g_theme.content_bg);
    gfx_text(UI_F22B, cx + 24, cy + 16, fg, "Центр обновлений");

    int px = cx + 24, py = cy + 56, pw = cw - 48, ph = 92;
    if (retro) {
        gfx_fill(px, py, pw, ph, 0xC0C0C0);
        gfx_bevel(px, py, pw, ph, 1);
        gfx_outline(px, py, pw, ph, 0x000000);
    } else {
        gfx_round(px, py, pw, ph, 12, g_theme.panel_bg);
    }
    ui_icon(APP_UPDATE, px + 20, py + 20, 52);
    gfx_text(UI_F22B, px + 88, py + 16, fg, "XTXOS " XTX_VERSION);
    gfx_text(UI_F13, px + 88, py + 48, dim,
             "Сборка " XTX_BUILD_DATE " · 32-bit x86 · ядро без libc");
    gfx_text(UI_F13, px + 88, py + 68, 0x30D158, "Установлена последняя версия");

    int ny = py + ph + 20;
    gfx_text(UI_F15B, px, ny, fg, "Что нового в 1.0");
    int notes_end = wrap_text_local(UI_F13, px, ny + 26, pw - 8, fg,
                                     xtx_release_notes(), 10);

    int log_y = notes_end + 12;
    int log_h = ch - (log_y - cy) - 66;
    if (log_h < 60)
        log_h = 60;
    if (retro) {
        gfx_fill(px, log_y, pw, log_h, 0xC0C0C0);
        gfx_bevel(px, log_y, pw, log_h, 0);
        gfx_outline(px, log_y, pw, log_h, 0x000000);
    } else {
        gfx_round(px, log_y, pw, log_h, 9, g_theme.panel_bg);
    }
    gfx_text(UI_F13, px + 10, log_y + 8, dim, "Журнал обновлений");
    int lines = 1;
    for (const char *s = g_upd.status; *s; s++)
        if (*s == '\n')
            lines++;
    int skip = lines > 4 ? lines - 4 : 0;
    int ln = 0;
    const char *p = g_upd.status;
    gfx_set_clip(px + 10, log_y + 22, px + pw - 10, log_y + log_h - 2);
    while (*p && ln < lines) {
        const char *e = strchr(p, '\n');
        if (ln >= skip) {
            char buf[200];
            int len = e ? (int)(e - p) : (int)strlen(p);
            if (len > 190)
                len = 190;
            memcpy(buf, p, (size_t)len);
            buf[len] = 0;
            gfx_text(UI_F13, px + 10, log_y + 26 + (ln - skip) * 17, fg, buf);
        }
        ln++;
        if (!e)
            break;
        p = e + 1;
    }
    gfx_reset_clip();

    int by = cy + ch - 50;
    g_upd.check_rect[0] = px;
    g_upd.check_rect[1] = by;
    g_upd.check_rect[2] = 180;
    g_upd.check_rect[3] = 36;
    g_upd.install_rect[0] = px + 192;
    g_upd.install_rect[1] = by;
    g_upd.install_rect[2] = 220;
    g_upd.install_rect[3] = 36;
    bool h1 = !g_upd.busy && in_rect(g_mouse.x, g_mouse.y, px, by, 180, 36);
    bool h2 = !g_upd.busy && in_rect(g_mouse.x, g_mouse.y, px + 192, by, 220, 36);
    if (retro) {
        gfx_fill(px, by, 180, 36, 0xC0C0C0);
        gfx_bevel(px, by, 180, 36, h1 ? 0 : 1);
        gfx_outline(px, by, 180, 36, 0x000000);
        gfx_fill(px + 192, by, 220, 36, 0xC0C0C0);
        gfx_bevel(px + 192, by, 220, 36, h2 ? 0 : 1);
        gfx_outline(px + 192, by, 220, 36, 0x000000);
        gfx_text_center(UI_F13, px + 90, by + 10, 0x000000, "Проверить");
        gfx_text_center(UI_F13, px + 302, by + 10, 0x000000, "Установить обновления");
    } else {
        gfx_round(px, by, 180, 36, 9,
                  h1 ? gfx_blend(g_theme.button_bg, 0xFFFFFF, 30) : g_theme.button_bg);
        gfx_round(px + 192, by, 220, 36, 9,
                  h2 ? gfx_blend(accent, 0xFFFFFF, 30) : accent);
        gfx_text_center(UI_F13, px + 90, by + 10, fg, "Проверить");
        gfx_text_center(UI_F13, px + 302, by + 10, 0xFFFFFF, "Установить обновления");
    }

    if (g_upd.busy) {
        int prog = (int)((pit_uptime_ms() - g_upd.t0) * 100 / 1200);
        if (prog < 0) prog = 0;
        if (prog > 100) prog = 100;
        gfx_text_right(UI_F13, cx + cw - 24, by - 26, dim,
                       g_upd.mode == 1 ? "Проверка обновлений…"
                                       : "Установка обновлений…");
        gfx_round(px, by - 12, pw, 6, 3, g_theme.button_bg);
        gfx_round(px, by - 12, pw * prog / 100, 6, 3, accent);
    }
}

static void upd_click(ui_window_t *w, int mx, int my)
{
    (void)w;
    if (g_upd.busy)
        return;
    if (in_rect(mx, my, g_upd.check_rect[0], g_upd.check_rect[1],
                g_upd.check_rect[2], g_upd.check_rect[3])) {
        g_upd.busy = true;
        g_upd.t0 = pit_uptime_ms();
        g_upd.mode = 1;
        g_upd.status[0] = 0;
        g_ui.dirty = true;
        return;
    }
    if (in_rect(mx, my, g_upd.install_rect[0], g_upd.install_rect[1],
                g_upd.install_rect[2], g_upd.install_rect[3])) {
        g_upd.busy = true;
        g_upd.t0 = pit_uptime_ms();
        g_upd.mode = 2;
        g_upd.status[0] = 0;
        g_ui.dirty = true;
    }
}

/* ---------------------------------------------------------------- */
/* dispatch                                                          */
/* ---------------------------------------------------------------- */

void extra_open(int app, ui_window_t *w)
{
    if (app == APP_EDITOR)
        ed_open();
    else if (app == APP_CALENDAR)
        cal_open();
    else if (app == APP_UPDATE)
        upd_open();
    (void)w;
}

void extra_draw(int app, ui_window_t *w)
{
    if (app == APP_EDITOR)
        ed_draw(w);
    else if (app == APP_CALENDAR)
        cal_draw(w);
    else if (app == APP_UPDATE)
        upd_draw(w);
}

void extra_click(int app, ui_window_t *w, int mx, int my)
{
    if (app == APP_EDITOR)
        ed_click(w, mx, my);
    else if (app == APP_CALENDAR)
        cal_click(w, mx, my);
    else if (app == APP_UPDATE)
        upd_click(w, mx, my);
}

void extra_key(int app, ui_window_t *w, key_event_t *ev)
{
    (void)w;
    if (app == APP_EDITOR)
        ed_key(ev);
    else if (app == APP_CALENDAR)
        cal_key(ev);
}

bool extra_tick(int app)
{
    if (app == APP_UPDATE)
        return upd_tick();
    return false;
}
