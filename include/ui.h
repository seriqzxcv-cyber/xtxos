#ifndef XTX_UI_H
#define XTX_UI_H

#include "types.h"
#include "bootinfo.h"
#include "keyboard.h"
#include "mouse.h"
#include "fs.h"

#define UI_MAX_WINDOWS 8
#define UI_TITLE_H     42
#define UI_MENUBAR_H   30
#define UI_DOCK_H      74
#define UI_RADIUS      14

#define WIN_ANIM_MS    190
#define WIN_LOAD_MS    600
#define WIN_MOVE_EASE  3

enum {
    APP_FILES = 0,
    APP_TERM,
    APP_CALC,
    APP_SETTINGS,
    APP_ABOUT,
    APP_PKG,
    APP_BROWSER,
    APP_EDITOR,
    APP_CALENDAR,
    APP_UPDATE,
    APP_TASKS,
    APP_NOTES,
    APP_SNAKE,
    APP_HELP,
    APP_RES,
    APP_COUNT,
    APP_TRASH = 90,
};

typedef struct ui_theme {
    int light;
    int retro;
    uint32_t accent;
    uint32_t menu_bg;
    uint32_t menu_fg;
    uint32_t menu_dim;
    uint32_t win_bg;
    uint32_t win_fg;
    uint32_t win_dim;
    uint32_t content_bg;
    uint32_t title_bg;
    uint32_t panel_bg;
    uint32_t border;
    uint32_t dock_bg;
    uint32_t dock_border;
    uint32_t button_bg;
    uint32_t hover_bg;
    uint32_t active_bg;
} ui_theme_t;

typedef struct ui_window {
    int app;
    bool open;
    bool minimized;
    bool maximized;
    bool focused;
    int x, y, w, h;
    int rx, ry, rw, rh;
    char title[80];
    bool animating;
    uint32_t anim_t0;
    int from_x, from_y, from_w, from_h;
    int to_x, to_y, to_w, to_h;
    bool loading;
    uint32_t load_t0;
    bool moving;
    /* 16.16 fixed-point target and position for sub-pixel eased dragging */
    int move_px16, move_py16;
    int move_tx16, move_ty16;
} ui_window_t;

typedef struct ui_state {
    ui_window_t win[UI_MAX_WINDOWS];
    int count;
    int focus;
    int start_menu;
    int dropdown;
    bool dragging;
    int drag_index;
    int drag_dx, drag_dy;
    int desktop_sel;
    int hover_dock;
    int hover_menu;
    bool dirty;
} ui_state_t;

extern ui_theme_t g_theme;
extern ui_state_t g_ui;
extern int g_theme_mode;
extern int g_light_theme;
extern int g_accent_index;
extern int g_wallpaper_id;
extern uint32_t g_accent_color;
extern boot_info_t *g_ui_boot;

#define UI_F13  (&font_ui13)
#define UI_F15  (&font_ui15)
#define UI_F15B (&font_ui15b)
#define UI_F22B (&font_ui22b)
#define UI_TITLE_F (&font_ui15b)
#define UI_PIXEL_F (g_theme.retro ? &font_retro15b : &font_ui15b)

void theme_apply(void);
void theme_set_mode(int mode);
void wallpaper_generate_retro(void);
void theme_set_light(int light);
void theme_set_accent(int idx);
void wallpaper_generate(int id);
void ui_splash(void);
void ui_time_string(char *buf, size_t size);

const char *ui_app_name(int app);
void ui_icon(int app, int x, int y, int size);
void gui_run(boot_info_t *bi);

void app_open(int app, ui_window_t *w);
void app_close(int app, ui_window_t *w);
void app_draw(int app, ui_window_t *w);
void app_click(int app, ui_window_t *w, int mx, int my, bool dbl);
void app_key(int app, ui_window_t *w, key_event_t *ev);
void app_resize(int app, ui_window_t *w);
/* Returns true when the app still needs to be redrawn on the next frame. */
bool app_tick(int app, ui_window_t *w);
void ui_open_app(int app);

/* packages app (ui/pkg_app.c) */
void pkg_app_open(void);
void pkg_app_draw(ui_window_t *w);
void pkg_app_click(ui_window_t *w, int mx, int my);
void pkg_app_key(key_event_t *ev);
bool pkg_app_tick(void);

/* extra apps (ui/apps_extra.c): editor, calendar, update center */
void extra_open(int app, ui_window_t *w);
void extra_draw(int app, ui_window_t *w);
void extra_click(int app, ui_window_t *w, int mx, int my);
void extra_key(int app, ui_window_t *w, key_event_t *ev);
bool extra_tick(int app);

static inline int ui_title_h(void) { return g_theme.retro ? 26 : UI_TITLE_H; }
static inline int ui_taskbar_h(void) { return g_theme.retro ? 36 : 0; }
static inline int ui_top_offset(void) { return g_theme.retro ? 0 : UI_MENUBAR_H; }
static inline int ui_content_x(const ui_window_t *w) { return w->x + 1; }
static inline int ui_content_y(const ui_window_t *w) { return w->y + ui_title_h(); }
static inline int ui_content_w(const ui_window_t *w) { return w->w - 2; }
static inline int ui_content_h(const ui_window_t *w) { return w->h - ui_title_h() - 1; }

#endif
