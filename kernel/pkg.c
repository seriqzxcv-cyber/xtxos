#include "pkg.h"
#include "fs.h"
#include "rtc.h"
#include "ui.h"
#include "string.h"

/*
 * XTXOS package manager.
 *
 * The repository index is compiled in (the image ships with `main` and
 * `extra`), but installation is real: package file lists are written to the
 * RAM filesystem under /usr, /etc and /var, a status database is maintained in
 * /var/lib/pkg/status and every transaction is appended to history.log.
 *
 * Supported: dependency resolution with version constraints, conflicts,
 * upgrades, autoremove, integrity verification/repair, index refresh.
 */

#define REPO_MAIN_URL  "http://repo.xtxos.local/xtxos"
#define REPO_EXTRA_URL "http://repo.xtxos.local/xtxos-extra"
#define PKG_MAX_PLAN   24

static package_t g_packages[] = {
    {
        .name = "xtx-base",
        .version = "1.0",
        .repo = "main",
        .maintainer = "XTX Core Team <core@xtxos.local>",
        .summary = "Базовые утилиты и системные файлы",
        .description = "Минимальная основа системы: приветственная утилита, "
                       "базовая библиотека ABI 1, файлы выпуска и документация.",
        .size_kb = 640, .download_kb = 210, .app = -1, .essential = true,
        .dep_count = 0, .file_count = 4,
        .files = {
            { "/usr/bin/xtx-hello",
              "#!/usr/bin/xtx-sh\n# XTXOS base utility\necho \"Привет из XTXOS!\"\n" },
            { "/usr/lib/libxtx.so.1",
              "XTXOS base runtime stub\nABI: 1\nсостав: pkg 1.0\n" },
            { "/etc/xtx-release",
              "XTXOS 0.4\nbase 1.0\n" },
            { "/usr/share/doc/xtx-base/copyright",
              "XTXOS base system\n(C) 2026 XTX Lab\nЛицензия: учебный демонстрационный код\n" },
        },
    },
    {
        .name = "python",
        .version = "3.12.4",
        .repo = "main",
        .maintainer = "XTX Core Team <core@xtxos.local>",
        .summary = "Учебная имитация Python-рантайма",
        .description = "Стандартная библиотека-заглушка и launcher python3 для "
                       "демонстрации pip. Настоящего интерпретатора внутри нет.",
        .size_kb = 120000, .download_kb = 18000, .app = -1,
        .dep_count = 1, .deps = { "xtx-base>=1.0" },
        .file_count = 3,
        .files = {
            { "/usr/bin/python3",
              "#!/usr/bin/xtx-sh\n# учебный стаб Python 3.12\necho \"Python 3.12 (XTXOS stub)\"\n" },
            { "/usr/lib/python3.12/os.py",
              "# учебный модуль os для XTXOS\ndef getcwd():\n    return '/home/user'\n" },
            { "/usr/share/doc/python/README",
              "Python 3.12 для XTXOS — учебная заглушка. pip имитирует установку wheel-пакетов.\n" },
        },
    },
    {
        .name = "firefox",
        .version = "128.0",
        .repo = "main",
        .maintainer = "XTX Apps Team <apps@xtxos.local>",
        .summary = "Демо-браузер с локальными страницами xtx://",
        .description = "XTX Browser: локальные страницы xtx://start, xtx://about, "
                       "xtx://readme и xtx://pkg. Сети и движка Mozilla внутри нет.",
        .size_kb = 45000, .download_kb = 12400, .app = APP_BROWSER,
        .dep_count = 2, .deps = { "python>=3.10", "xtx-base>=1.0" },
        .file_count = 4,
        .files = {
            { "/usr/bin/firefox",
              "#!/usr/bin/xtx-sh\n# XTX Browser launcher\nexec xtx-browser --local-only\n" },
            { "/usr/share/applications/firefox.desktop",
              "[Desktop Entry]\nName=Firefox\nComment=XTX Browser (демо)\n"
              "Exec=firefox\nType=Application\nCategories=Network;WebBrowser;\n" },
            { "/usr/share/doc/firefox/README",
              "XTX Browser — демонстрационный браузер XTXOS. Он работает только с "
              "локальными страницами xtx:// и не является Mozilla Firefox.\n" },
            { "/usr/lib/firefox/browser.stub",
              "XTX Browser engine stub 128.0\nrendering: framebuffer\nnetwork: disabled\n" },
        },
    },
    {
        .name = "xtx-sdk",
        .version = "1.0",
        .repo = "main",
        .maintainer = "XTX Core Team <core@xtxos.local>",
        .summary = "Заголовки, примеры и инструменты сборки",
        .description = "Заголовочные файлы XTXOS, обёртка xtxcc и пример Makefile "
                       "для сборки приложений под framebuffer.",
        .size_kb = 8000, .download_kb = 2400, .app = -1,
        .dep_count = 2, .deps = { "xtx-base>=1.0", "python>=3.10" },
        .file_count = 3,
        .files = {
            { "/usr/include/xtx/ui.h",
              "#ifndef XTX_UI_SDK_H\n#define XTX_UI_SDK_H\n"
              "/* минимальный SDK XTXOS */\nvoid ui_open_app(int app);\n#endif\n" },
            { "/usr/bin/xtxcc",
              "#!/usr/bin/xtx-sh\n# обёртка над gcc -m32\nexec gcc -m32 \"$@\"\n" },
            { "/usr/share/xtx-sdk/Makefile.example",
              "CFLAGS := -m32 -ffreestanding -Iinclude\nall:\n\tgcc $(CFLAGS) -c app.c\n" },
        },
    },
    {
        .name = "fonts-extra",
        .version = "1.0",
        .repo = "main",
        .maintainer = "XTX Desktop Team <desktop@xtxos.local>",
        .summary = "Дополнительные пиксельные шрифты и лицензии",
        .description = "Pixelify Sans для ретро-режима и текст лицензии SIL OFL. "
                       "Шрифты уже встроены в ядро, пакет добавляет их в /usr/share/fonts.",
        .size_kb = 2400, .download_kb = 1900, .app = -1,
        .dep_count = 0, .file_count = 2,
        .files = {
            { "/usr/share/fonts/PixelifySans.ttf",
              "TTF stub: Pixelify Sans (SIL Open Font License 1.1)\n" },
            { "/usr/share/fonts/OFL.txt",
              "SIL Open Font License 1.1\nThis Font Software is licensed under the SIL OFL.\n" },
        },
    },
    {
        .name = "nano",
        .version = "7.2",
        .repo = "main",
        .maintainer = "XTX Apps Team <apps@xtxos.local>",
        .summary = "Простой текстовый редактор для консоли",
        .description = "Учебная заглушка nano с подсказками по клавишам. "
                       "Конфликтует с vim: оба пакета предоставляют /usr/bin/editor.",
        .size_kb = 900, .download_kb = 320, .app = -1,
        .dep_count = 1, .deps = { "xtx-base>=1.0" },
        .file_count = 2,
        .files = {
            { "/usr/bin/nano",
              "#!/usr/bin/xtx-sh\necho \"nano: учебный редактор. Выход — Ctrl+X\"\n" },
            { "/usr/share/doc/nano/README",
              "nano 7.2 для XTXOS: демонстрационный редактор без реального TUI.\n" },
        },
    },
    {
        .name = "vim",
        .version = "9.1",
        .repo = "extra",
        .maintainer = "XTX Apps Team <apps@xtxos.local>",
        .summary = "Модальный текстовый редактор",
        .description = "Учебная заглушка Vim с примером vimrc. Конфликтует с nano, "
                       "поэтому перед установкой нужно удалить nano.",
        .size_kb = 4200, .download_kb = 1500, .app = -1,
        .dep_count = 1, .deps = { "xtx-base>=1.0" },
        .conflict_count = 1, .conflicts = { "nano" },
        .file_count = 3,
        .files = {
            { "/usr/bin/vim",
              "#!/usr/bin/xtx-sh\necho \"vim: учебный редактор. Выход — :q!\"\n" },
            { "/etc/vimrc",
              "set nocompatible\nsyntax on\nset number\n" },
            { "/usr/share/doc/vim/README",
              "Vim 9.1 для XTXOS — учебная заглушка. Модальное редактирование не реализовано.\n" },
        },
    },
    {
        .name = "git",
        .version = "2.45.2",
        .repo = "main",
        .maintainer = "XTX Apps Team <apps@xtxos.local>",
        .summary = "Распределённая система контроля версий",
        .description = "Git-заглушка с глобальным конфигом и документацией. "
                       "Команды commit/push выводят сообщение учебного режима.",
        .size_kb = 48000, .download_kb = 15200, .app = -1,
        .dep_count = 1, .deps = { "xtx-base>=1.0" },
        .file_count = 3,
        .files = {
            { "/usr/bin/git",
              "#!/usr/bin/xtx-sh\necho \"git: учебная заглушка XTXOS\"\n" },
            { "/etc/gitconfig",
              "[user]\n\tname = XTX User\n\temail = user@xtxos.local\n[init]\n\tdefaultBranch = main\n" },
            { "/usr/share/doc/git/README",
              "Git 2.45.2 для XTXOS — демонстрационный пакет. Сетевые операции недоступны.\n" },
        },
    },
    {
        .name = "curl",
        .version = "8.8.0",
        .repo = "main",
        .maintainer = "XTX Apps Team <apps@xtxos.local>",
        .summary = "Утилита для HTTP-запросов (заглушка)",
        .description = "Учебный curl. Сетевого стека в XTXOS нет, поэтому команда "
                       "объясняет это и завершается с ошибкой.",
        .size_kb = 1800, .download_kb = 700, .app = -1,
        .dep_count = 1, .deps = { "xtx-base>=1.0" },
        .file_count = 2,
        .files = {
            { "/usr/bin/curl",
              "#!/usr/bin/xtx-sh\necho \"curl: сеть недоступна в XTXOS (учебная заглушка)\"\nexit 6\n" },
            { "/usr/share/doc/curl/README",
              "curl 8.8.0 — учебная заглушка. Настоящий HTTP-клиент требует сетевого стека.\n" },
        },
    },
    {
        .name = "htop",
        .version = "3.3.0",
        .repo = "extra",
        .maintainer = "XTX Desktop Team <desktop@xtxos.local>",
        .summary = "Интерактивный монитор процессов",
        .description = "Заглушка htop: показывает сводку памяти и подсказывает "
                       "команды mem, uptime и info из консоли XTXOS.",
        .size_kb = 1100, .download_kb = 380, .app = -1,
        .dep_count = 1, .deps = { "xtx-base>=1.0" },
        .file_count = 2,
        .files = {
            { "/usr/bin/htop",
              "#!/usr/bin/xtx-sh\necho \"htop: используйте mem / uptime / info в консоли XTXOS\"\n" },
            { "/usr/share/doc/htop/README",
              "htop 3.3.0 для XTXOS — учебная заглушка без реального монитора процессов.\n" },
        },
    },
    {
        .name = "xtx-games",
        .version = "1.0",
        .repo = "extra",
        .maintainer = "XTX Apps Team <apps@xtxos.local>",
        .summary = "Набор маленьких игр для XTXOS",
        .description = "Демонстрационные игры (змейка и логическая головоломка), "
                       "ярлык рабочего стола и документация.",
        .size_kb = 3200, .download_kb = 1100, .app = -1,
        .dep_count = 2, .deps = { "xtx-base>=1.0", "fonts-extra>=1.0" },
        .file_count = 3,
        .files = {
            { "/usr/games/xtx-snake",
              "#!/usr/bin/xtx-sh\necho \"XTX Snake: учебная игра-заглушка\"\n" },
            { "/usr/share/applications/xtx-games.desktop",
              "[Desktop Entry]\nName=XTX Games\nComment=Мини-игры\nExec=xtx-snake\n"
              "Type=Application\nCategories=Game;\n" },
            { "/usr/share/doc/xtx-games/README",
              "XTX Games 1.0 — три демонстрационные игры, работают только в GUI XTXOS.\n" },
        },
    },
    {
        .name = "theme-retro",
        .version = "1.0",
        .repo = "extra",
        .maintainer = "XTX Desktop Team <desktop@xtxos.local>",
        .summary = "Тема оформления Windows 95",
        .description = "Файлы конфигурации ретро-темы, бирюзовые обои и пиксельные "
                       "рамки. Сама тема уже встроена, пакет ставит её ресурсы в /usr/share.",
        .size_kb = 460, .download_kb = 180, .app = -1,
        .dep_count = 1, .deps = { "fonts-extra>=1.0" },
        .file_count = 2,
        .files = {
            { "/usr/share/themes/retro95/theme.conf",
              "[theme]\nname=Retro 95\naccent=#000080\nbackground=#008080\nfont=Pixelify Sans\n" },
            { "/usr/share/wallpapers/retro.conf",
              "[wallpaper]\nname=Teal Dither\nmode=tile\ncolor=#008080\n" },
        },
    },
};

#define PKG_COUNT ((int)(sizeof(g_packages) / sizeof(g_packages[0])))

/* ---------------------------------------------------------------- */
/* pip imitations                                                    */
/* ---------------------------------------------------------------- */

typedef struct pip_pkg {
    const char *name;
    const char *version;
    uint32_t size_kb;
    bool installed;
} pip_pkg_t;

static pip_pkg_t g_pip[] = {
    { "requests", "2.32.3", 1024, false },
    { "numpy", "2.1.3", 18400, false },
    { "pillow", "11.0.0", 4300, false },
    { "rich", "13.9.4", 980, false },
};
#define PIP_COUNT ((int)(sizeof(g_pip) / sizeof(g_pip[0])))

/* ---------------------------------------------------------------- */
/* small helpers                                                     */
/* ---------------------------------------------------------------- */

static void msg_append(char *buf, size_t cap, const char *fmt, ...)
{
    size_t n = strlen(buf);
    if (n + 1 >= cap)
        return;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    kvsnprintf(buf + n, cap - n, fmt, ap);
    __builtin_va_end(ap);
}

static void format_kb(uint32_t kb, char *buf, size_t cap)
{
    if (kb >= 1024)
        ksnprintf(buf, cap, "%u.%u МБ", kb / 1024, (kb % 1024) * 10 / 1024);
    else
        ksnprintf(buf, cap, "%u КБ", kb);
}

static int version_cmp(const char *a, const char *b)
{
    while (*a || *b) {
        int na = 0, nb = 0;
        while (*a >= '0' && *a <= '9')
            na = na * 10 + (*a++ - '0');
        while (*b >= '0' && *b <= '9')
            nb = nb * 10 + (*b++ - '0');
        if (na != nb)
            return na < nb ? -1 : 1;
        if (*a == '.')
            a++;
        if (*b == '.')
            b++;
        if (*a && !(*a >= '0' && *a <= '9') && *a != '.')
            a++;
        if (*b && !(*b >= '0' && *b <= '9') && *b != '.')
            b++;
    }
    return 0;
}

bool pkg_upgradable(package_t *p)
{
    return p && p->installed && p->installed_version &&
           version_cmp(p->version, p->installed_version) > 0;
}

/* Dependency strings are "name", "name>=1.2", "name<=1.2" or "name=1.2". */
static bool dep_split(const char *dep, char *name, size_t name_cap,
                      int *op, char *ver, size_t ver_cap)
{
    const char *p = dep;
    while (*p == ' ')
        p++;
    size_t n = 0;
    while (*p && *p != '<' && *p != '>' && *p != '=' && *p != ' ' &&
           n + 1 < name_cap)
        name[n++] = *p++;
    name[n] = 0;
    while (*p == ' ')
        p++;

    *op = 0;
    if (*p == '>') {
        *op = 1;
        p++;
        if (*p == '=') { *op = 2; p++; }
    } else if (*p == '<') {
        *op = 3;
        p++;
        if (*p == '=') { *op = 4; p++; }
    } else if (*p == '=') {
        *op = 5;
        p++;
    }
    while (*p == ' ')
        p++;

    n = 0;
    while (*p && *p != ' ' && n + 1 < ver_cap)
        ver[n++] = *p++;
    ver[n] = 0;
    return name[0] != 0;
}

static bool version_satisfies(const char *v, int op, const char *req)
{
    if (!op || !req[0])
        return true;
    int c = version_cmp(v, req);
    switch (op) {
    case 1: return c > 0;
    case 2: return c >= 0;
    case 3: return c < 0;
    case 4: return c <= 0;
    case 5: return c == 0;
    default: return true;
    }
}

static bool dep_matches_pkg(const char *dep, const char *pkg_name)
{
    char name[32], ver[16];
    int op;
    if (!dep_split(dep, name, sizeof(name), &op, ver, sizeof(ver)))
        return false;
    return strcmp(name, pkg_name) == 0;
}

uint32_t pkg_checksum(package_t *p)
{
    uint32_t h = 2166136261u;
    if (!p)
        return 0;
    const char *parts[2] = { p->name, p->version };
    for (int k = 0; k < 2; k++) {
        for (const char *s = parts[k]; *s; s++) {
            h ^= (uint8_t)*s;
            h *= 16777619u;
        }
    }
    for (int i = 0; i < p->file_count; i++) {
        for (const char *s = p->files[i].path; *s; s++) {
            h ^= (uint8_t)*s;
            h *= 16777619u;
        }
        for (const char *s = p->files[i].content; *s; s++) {
            h ^= (uint8_t)*s;
            h *= 16777619u;
        }
    }
    return h;
}

/* ---------------------------------------------------------------- */
/* persistent state in /var/lib/pkg                                  */
/* ---------------------------------------------------------------- */

static bool g_initialized;

static void write_status_db(void)
{
    char buf[4096];
    buf[0] = 0;
    msg_append(buf, sizeof(buf), "# XTXOS package status v1\n");
    msg_append(buf, sizeof(buf), "# name version policy flags\n");
    for (int i = 0; i < PKG_COUNT; i++) {
        package_t *p = &g_packages[i];
        if (!p->installed)
            continue;
        msg_append(buf, sizeof(buf), "%s %s %s%s%s\n", p->name,
                   p->installed_version ? p->installed_version : p->version,
                   p->auto_installed ? "auto" : "manual",
                   p->essential ? " essential" : "",
                   p->held ? " held" : "");
    }
    fs_write_file("/var/lib/pkg/status", buf);
}

static void write_repo_index(void)
{
    static const char *repos[2] = { "main", "extra" };
    char path[64];

    for (int r = 0; r < 2; r++) {
        char buf[4096];
        buf[0] = 0;
        msg_append(buf, sizeof(buf), "# XTXOS package index: %s\n", repos[r]);
        msg_append(buf, sizeof(buf), "# name version size_kb download_kb\n");
        for (int i = 0; i < PKG_COUNT; i++) {
            package_t *p = &g_packages[i];
            if (strcmp(p->repo, repos[r]) != 0)
                continue;
            msg_append(buf, sizeof(buf), "%s %s %u %u\n", p->name, p->version,
                       p->size_kb, p->download_kb);
        }
        ksnprintf(path, sizeof(path), "/var/lib/pkg/lists/%s", repos[r]);
        fs_write_file(path, buf);
    }
}

static void history_log(const char *action, package_t *p)
{
    datetime_t dt;
    rtc_read(&dt);
    char line[160];
    ksnprintf(line, sizeof(line),
              "%04d-%02d-%02d %02d:%02d:%02d  %-8s %s %s\n",
              dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second,
              action, p->name, p->version);

    fs_node_t *n = fs_resolve(fs_root(), "/var/lib/pkg/history.log");
    if (n && !n->dir)
        fs_append(n, line);
    else
        fs_write_file("/var/lib/pkg/history.log", line);
}

/* ---------------------------------------------------------------- */
/* install transactions                                              */
/* ---------------------------------------------------------------- */

typedef struct plan_entry {
    package_t *pkg;
    bool is_new;
    bool auto_inst;
} plan_entry_t;

static plan_entry_t g_plan[PKG_MAX_PLAN];
static int g_plan_count;

static int plan_index(package_t *p)
{
    for (int i = 0; i < g_plan_count; i++)
        if (g_plan[i].pkg == p)
            return i;
    return -1;
}

static bool plan_contains(package_t *p)
{
    return plan_index(p) >= 0;
}

static bool plan_visit(package_t *p, bool as_dep, char *msg, size_t cap, int depth)
{
    if (!p)
        return false;

    int idx = plan_index(p);
    if (idx >= 0) {
        if (!as_dep)
            g_plan[idx].auto_inst = false;
        return true;
    }

    if (depth > 16) {
        ksnprintf(msg, cap, "pkg: обнаружен цикл зависимостей около %s\n", p->name);
        return false;
    }

    /* already installed and no newer candidate: nothing to do */
    if (p->installed && !pkg_upgradable(p))
        return true;

    /* dependencies first, so deps are installed before their consumers */
    for (int i = 0; i < p->dep_count; i++) {
        char name[32], ver[16];
        int op;
        if (!dep_split(p->deps[i], name, sizeof(name), &op, ver, sizeof(ver))) {
            ksnprintf(msg, cap, "pkg: некорректная зависимость «%s» у %s\n",
                      p->deps[i], p->name);
            return false;
        }
        package_t *d = pkg_find(name);
        if (!d) {
            ksnprintf(msg, cap,
                      "pkg: не удалось разрешить зависимость %s для %s\n",
                      p->deps[i], p->name);
            return false;
        }

        /* installed version already satisfies the constraint */
        if (d->installed && version_satisfies(d->installed_version, op, ver))
            continue;

        /* the candidate in the repository must satisfy it */
        if (!version_satisfies(d->version, op, ver)) {
            ksnprintf(msg, cap,
                      "pkg: %s требует %s, а в репозитории только %s %s\n",
                      p->name, p->deps[i], d->name, d->version);
            return false;
        }
        if (!plan_visit(d, true, msg, cap, depth + 1))
            return false;
    }

    if (g_plan_count >= PKG_MAX_PLAN) {
        ksnprintf(msg, cap, "pkg: слишком много пакетов в одной транзакции\n");
        return false;
    }

    g_plan[g_plan_count].pkg = p;
    g_plan[g_plan_count].is_new = !p->installed;
    g_plan[g_plan_count].auto_inst = p->installed ? p->auto_installed : as_dep;
    if (!as_dep)
        g_plan[g_plan_count].auto_inst = false;
    g_plan_count++;
    return true;
}

static bool check_conflicts(char *msg, size_t cap)
{
    for (int i = 0; i < g_plan_count; i++) {
        package_t *p = g_plan[i].pkg;
        for (int j = 0; j < PKG_COUNT; j++) {
            package_t *q = &g_packages[j];
            if (q == p)
                continue;
            if (!q->installed && !plan_contains(q))
                continue;

            bool conflict = false;
            for (int k = 0; k < p->conflict_count; k++)
                if (strcmp(p->conflicts[k], q->name) == 0)
                    conflict = true;
            for (int k = 0; k < q->conflict_count; k++)
                if (strcmp(q->conflicts[k], p->name) == 0)
                    conflict = true;

            if (conflict) {
                msg_append(msg, cap, "Конфликт пакетов: %s несовместим с %s.\n",
                           p->name, q->name);
                msg_append(msg, cap, "Сначала удалите %s: pkg remove %s\n",
                           q->name, q->name);
                return false;
            }
        }
    }
    return true;
}

static bool install_files(package_t *p, char *msg, size_t cap)
{
    for (int i = 0; i < p->file_count; i++) {
        if (!fs_write_file(p->files[i].path, p->files[i].content)) {
            msg_append(msg, cap, "Ошибка записи файла: %s\n", p->files[i].path);
            return false;
        }
    }
    return true;
}

static bool execute_plan(char *msg, size_t cap, int *installed, int *upgraded)
{
    bool trigger_app = false;

    for (int i = 0; i < g_plan_count; i++) {
        package_t *p = g_plan[i].pkg;
        bool is_new = g_plan[i].is_new;

        if (is_new)
            msg_append(msg, cap, "Получение: %s %s (%u КБ)…\n",
                       p->name, p->version, p->download_kb);
        else
            msg_append(msg, cap, "Подготовка обновления: %s %s → %s\n",
                       p->name, p->installed_version, p->version);

        if (!install_files(p, msg, cap)) {
            write_status_db();
            g_plan_count = 0;
            return false;
        }

        if (is_new) {
            (*installed)++;
            msg_append(msg, cap, "Распаковка: %s %s …\n", p->name, p->version);
        } else {
            (*upgraded)++;
            msg_append(msg, cap, "Обновление: %s %s → %s …\n",
                       p->name, p->installed_version, p->version);
        }

        p->installed = true;
        p->installed_version = p->version;
        p->auto_installed = g_plan[i].auto_inst;

        if (p->app >= 0) {
            trigger_app = true;
            msg_append(msg, cap, "Регистрация приложения: %s\n",
                       ui_app_name(p->app));
        }
        msg_append(msg, cap, "Настройка %s %s …\n", p->name, p->version);
        history_log(is_new ? "install" : "upgrade", p);
    }

    if (trigger_app)
        msg_append(msg, cap,
                   "Обработка триггеров: desktop database, icon cache, ldconfig\n");

    write_status_db();
    g_plan_count = 0;
    return true;
}

static void plan_summary(char *msg, size_t cap)
{
    bool any_new = false, any_up = false;
    uint32_t download = 0, installed = 0;

    for (int i = 0; i < g_plan_count; i++) {
        package_t *p = g_plan[i].pkg;
        if (g_plan[i].is_new)
            any_new = true;
        else
            any_up = true;
        download += p->download_kb;
        installed += p->size_kb;
    }

    if (any_new) {
        msg_append(msg, cap, "Следующие НОВЫЕ пакеты будут установлены:\n");
        for (int i = 0; i < g_plan_count; i++)
            if (g_plan[i].is_new)
                msg_append(msg, cap, "  %s (%s)%s\n", g_plan[i].pkg->name,
                           g_plan[i].pkg->version,
                           g_plan[i].auto_inst ? " — зависимость" : "");
    }
    if (any_up) {
        msg_append(msg, cap, "Следующие пакеты будут ОБНОВЛЕНЫ:\n");
        for (int i = 0; i < g_plan_count; i++) {
            package_t *p = g_plan[i].pkg;
            if (!g_plan[i].is_new)
                msg_append(msg, cap, "  %s (%s → %s)\n", p->name,
                           p->installed_version, p->version);
        }
    }

    char d[32], s[32];
    format_kb(download, d, sizeof(d));
    format_kb(installed, s, sizeof(s));
    msg_append(msg, cap, "Будет загружено %s, установлено %s.\n", d, s);
}

bool pkg_install_many(const char **names, int count, char *msg, size_t cap)
{
    if (!msg || cap < 64 || !names || count <= 0)
        return false;

    msg[0] = 0;
    g_plan_count = 0;
    msg_append(msg, cap, "Чтение списков пакетов… Готово\n");
    msg_append(msg, cap, "Построение дерева зависимостей… Готово\n");

    for (int i = 0; i < count; i++) {
        package_t *p = pkg_find(names[i]);
        if (!p) {
            ksnprintf(msg, cap, "pkg: пакет «%s» не найден\n", names[i]);
            g_plan_count = 0;
            return false;
        }
        if (!plan_visit(p, false, msg, cap, 0)) {
            g_plan_count = 0;
            return false;
        }
    }

    if (g_plan_count == 0) {
        ksnprintf(msg, cap,
                  "Все указанные пакеты уже установлены и являются последними версиями.\n");
        return true;
    }

    if (!check_conflicts(msg, cap)) {
        g_plan_count = 0;
        return false;
    }

    plan_summary(msg, cap);

    int installed = 0, upgraded = 0;
    if (!execute_plan(msg, cap, &installed, &upgraded))
        return false;

    msg_append(msg, cap, "Готово. Установлено: %d, обновлено: %d.\n",
               installed, upgraded);
    return true;
}

bool pkg_install(const char *name, char *msg, size_t msg_size)
{
    const char *names[1] = { name };
    return pkg_install_many(names, 1, msg, msg_size);
}

/* ---------------------------------------------------------------- */
/* remove transactions                                               */
/* ---------------------------------------------------------------- */

static bool in_list(package_t **list, int n, package_t *p)
{
    for (int i = 0; i < n; i++)
        if (list[i] == p)
            return true;
    return false;
}

static bool remove_files(package_t *p)
{
    int removed = 0;
    for (int i = 0; i < p->file_count; i++) {
        fs_node_t *n = fs_resolve(fs_root(), p->files[i].path);
        if (n && !n->dir && fs_remove(n))
            removed++;
    }
    return removed > 0;
}

static void execute_removals(package_t **list, int n, char *msg, size_t cap)
{
    for (int i = 0; i < n; i++) {
        package_t *p = list[i];
        remove_files(p);
        msg_append(msg, cap, "Удаление: %s %s …\n", p->name,
                   p->installed_version ? p->installed_version : p->version);
        history_log("remove", p);
        p->installed = false;
        p->auto_installed = false;
        p->installed_version = NULL;
    }
    write_status_db();
}

bool pkg_remove_many(const char **names, int count, char *msg, size_t cap)
{
    if (!msg || cap < 64 || !names || count <= 0)
        return false;

    package_t *list[PKG_MAX_PACKAGES];
    int n = 0;
    msg[0] = 0;

    for (int i = 0; i < count; i++) {
        package_t *p = pkg_find(names[i]);
        if (!p) {
            ksnprintf(msg, cap, "pkg: пакет «%s» не найден\n", names[i]);
            return false;
        }
        if (!p->installed) {
            ksnprintf(msg, cap, "pkg: пакет %s не установлен\n", p->name);
            return false;
        }
        if (p->essential) {
            ksnprintf(msg, cap,
                      "pkg: %s — essential-пакет, удаление запрещено\n", p->name);
            return false;
        }
        if (p->held) {
            ksnprintf(msg, cap,
                      "pkg: %s защищён (held). Сначала: pkg unhold %s\n",
                      p->name, p->name);
            return false;
        }
        if (!in_list(list, n, p))
            list[n++] = p;
    }

    /* refuse to break installed packages outside the removal set */
    for (int i = 0; i < n; i++) {
        package_t *p = list[i];
        for (int j = 0; j < PKG_COUNT; j++) {
            package_t *q = &g_packages[j];
            if (!q->installed || in_list(list, n, q))
                continue;
            for (int k = 0; k < q->dep_count; k++) {
                if (dep_matches_pkg(q->deps[k], p->name)) {
                    ksnprintf(msg, cap,
                              "pkg: нельзя удалить %s: от него зависит %s\n"
                              "Сначала удалите зависимые пакеты.\n",
                              p->name, q->name);
                    return false;
                }
            }
        }
    }

    uint32_t freed = 0;
    msg_append(msg, cap, "Следующие пакеты будут УДАЛЕНЫ:\n");
    for (int i = 0; i < n; i++) {
        package_t *p = list[i];
        msg_append(msg, cap, "  %s %s\n", p->name,
                   p->installed_version ? p->installed_version : p->version);
        freed += p->size_kb;
    }
    char s[32];
    format_kb(freed, s, sizeof(s));
    msg_append(msg, cap, "Освободится %s.\n", s);

    execute_removals(list, n, msg, cap);
    msg_append(msg, cap, "Готово. Удалено: %d.\n", n);
    return true;
}

bool pkg_remove(const char *name, char *msg, size_t msg_size)
{
    const char *names[1] = { name };
    return pkg_remove_many(names, 1, msg, msg_size);
}

/* ---------------------------------------------------------------- */
/* upgrade / autoremove / repos                                      */
/* ---------------------------------------------------------------- */

static bool upgrade_plan(bool dry_run, char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;

    msg[0] = 0;
    g_plan_count = 0;
    msg_append(msg, cap, "Чтение списков пакетов… Готово\n");
    msg_append(msg, cap, "Расчёт обновлений… Готово\n");

    for (int i = 0; i < PKG_COUNT; i++) {
        package_t *p = &g_packages[i];
        if (!pkg_upgradable(p) || p->held)
            continue;
        if (!plan_visit(p, false, msg, cap, 0)) {
            g_plan_count = 0;
            return false;
        }
    }

    if (g_plan_count == 0) {
        int held_up = 0;
        for (int i = 0; i < PKG_COUNT; i++)
            if (pkg_upgradable(&g_packages[i]) && g_packages[i].held)
                held_up++;
        if (held_up) {
            msg_append(msg, cap,
                       "Остальные пакеты обновлены (%d установлено).\n",
                       pkg_installed_count());
            msg_append(msg, cap, "Пропущены закреплённые пакеты:\n");
            for (int i = 0; i < PKG_COUNT; i++) {
                package_t *p = &g_packages[i];
                if (pkg_upgradable(p) && p->held)
                    msg_append(msg, cap, "  %s (%s → %s) — pkg unhold\n",
                               p->name, p->installed_version, p->version);
            }
        } else {
            ksnprintf(msg, cap, "Все пакеты уже обновлены (%d установлено).\n",
                      pkg_installed_count());
        }
        return true;
    }

    if (!check_conflicts(msg, cap)) {
        g_plan_count = 0;
        return false;
    }

    if (dry_run) {
        msg_append(msg, cap, "Режим просмотра: изменения не применяются.\n");
        plan_summary(msg, cap);
        g_plan_count = 0;
        return true;
    }

    plan_summary(msg, cap);

    int installed = 0, upgraded = 0;
    if (!execute_plan(msg, cap, &installed, &upgraded))
        return false;

    msg_append(msg, cap, "Готово. Обновлено: %d.\n", upgraded);
    return true;
}

bool pkg_upgrade(char *msg, size_t cap)
{
    return upgrade_plan(false, msg, cap);
}

bool pkg_upgrade_dry_run(char *msg, size_t cap)
{
    return upgrade_plan(true, msg, cap);
}

bool pkg_autoremove(char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;

    package_t *list[PKG_MAX_PACKAGES];
    int n = 0;
    bool marked[PKG_MAX_PACKAGES] = { false };
    bool changed = true;

    while (changed) {
        changed = false;
        for (int i = 0; i < PKG_COUNT; i++) {
            package_t *p = &g_packages[i];
            if (!p->installed || !p->auto_installed || p->essential || marked[i])
                continue;

            bool needed = false;
            for (int j = 0; j < PKG_COUNT && !needed; j++) {
                package_t *q = &g_packages[j];
                if (!q->installed || marked[j] || q == p)
                    continue;
                for (int k = 0; k < q->dep_count; k++)
                    if (dep_matches_pkg(q->deps[k], p->name))
                        needed = true;
            }
            if (!needed) {
                marked[i] = true;
                list[n++] = p;
                changed = true;
            }
        }
    }

    msg[0] = 0;
    if (n == 0) {
        ksnprintf(msg, cap, "Нет пакетов для автоудаления.\n");
        return true;
    }

    uint32_t freed = 0;
    msg_append(msg, cap, "Следующие пакеты будут УДАЛЕНЫ (автоудаление):\n");
    for (int i = 0; i < n; i++) {
        msg_append(msg, cap, "  %s %s\n", list[i]->name,
                   list[i]->installed_version ? list[i]->installed_version
                                              : list[i]->version);
        freed += list[i]->size_kb;
    }
    char s[32];
    format_kb(freed, s, sizeof(s));
    msg_append(msg, cap, "Освободится %s.\n", s);

    execute_removals(list, n, msg, cap);
    msg_append(msg, cap, "Готово. Автоудалено: %d.\n", n);
    return true;
}

bool pkg_update_repos(char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;

    int main_count = 0, extra_count = 0;
    for (int i = 0; i < PKG_COUNT; i++) {
        if (strcmp(g_packages[i].repo, "main") == 0)
            main_count++;
        else
            extra_count++;
    }

    msg[0] = 0;
    msg_append(msg, cap, "Получение:1 %s/InRelease [%u Б]\n",
               REPO_MAIN_URL, (uint32_t)(main_count * 96 + 180));
    msg_append(msg, cap, "Получение:2 %s/InRelease [%u Б]\n",
               REPO_EXTRA_URL, (uint32_t)(extra_count * 96 + 140));
    msg_append(msg, cap, "Чтение списков пакетов… Готово\n");
    write_repo_index();
    msg_append(msg, cap, "Индексы обновлены: %d пакетов (main: %d, extra: %d).\n",
               PKG_COUNT, main_count, extra_count);
    return true;
}

/* ---------------------------------------------------------------- */
/* cache, download, reinstall, holds                                 */
/* ---------------------------------------------------------------- */

bool pkg_download(const char *name, char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;
    package_t *p = pkg_find(name);
    if (!p) {
        ksnprintf(msg, cap, "pkg: пакет «%s» не найден\n", name ? name : "");
        return false;
    }

    msg[0] = 0;
    msg_append(msg, cap, "Получение: %s %s (%u КБ)…\n",
               p->name, p->version, p->download_kb);

    char path[96];
    char content[512];
    ksnprintf(path, sizeof(path), "/var/cache/pkg/%s-%s.xtpkg",
              p->name, p->version);
    ksnprintf(content, sizeof(content),
              "# XTXOS package archive (учебный формат)\n"
              "Package: %s\n"
              "Version: %s\n"
              "Repository: %s\n"
              "Size: %u KB\n"
              "SHA-CRC: 0x%08x\n"
              "Заметка: реальный архив не нужен — файлы уже встроены в образ.\n",
              p->name, p->version, p->repo, p->download_kb, pkg_checksum(p));

    if (!fs_write_file(path, content)) {
        ksnprintf(msg, cap, "pkg: не удалось записать кэш: %s\n", path);
        return false;
    }
    msg_append(msg, cap, "Сохранено в кэш: %s\n", path);
    msg_append(msg, cap, "Готово. Архив пакета загружен.\n");
    return true;
}

bool pkg_reinstall(const char *name, char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;
    package_t *p = pkg_find(name);
    if (!p || !p->installed) {
        ksnprintf(msg, cap, "pkg: пакет «%s» не установлен\n",
                  name ? name : "");
        return false;
    }

    msg[0] = 0;
    msg_append(msg, cap, "Переустановка %s %s …\n", p->name, p->version);
    if (!install_files(p, msg, cap))
        return false;
    msg_append(msg, cap, "  восстановлено файлов: %u\n", p->file_count);
    msg_append(msg, cap, "Настройка %s %s …\n", p->name, p->version);
    history_log("reinstall", p);
    write_status_db();
    msg_append(msg, cap, "Готово. Пакет %s переустановлен.\n", p->name);
    return true;
}

bool pkg_hold(const char *name, bool hold, char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;
    package_t *p = pkg_find(name);
    if (!p || !p->installed) {
        ksnprintf(msg, cap, "pkg: пакет «%s» не установлен\n",
                  name ? name : "");
        return false;
    }
    p->held = hold;
    write_status_db();
    ksnprintf(msg, cap, "%s: %s %s\n", hold ? "Удержание установлено"
                                            : "Удержание снято",
              p->name, p->version);
    if (hold)
        msg_append(msg, cap, "Обновления и удаление этого пакета заблокированы.\n");
    return true;
}

bool pkg_cache_list(char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;
    fs_node_t *dir = fs_resolve(fs_root(), "/var/cache/pkg");
    uint32_t total = 0;
    int count = 0;

    msg[0] = 0;
    msg_append(msg, cap, "Кэш пакетов /var/cache/pkg:\n");
    if (dir && dir->dir) {
        for (fs_node_t *n = dir->first_child; n; n = n->next) {
            if (n->dir)
                continue;
            char s[32];
            format_kb(n->size, s, sizeof(s));
            msg_append(msg, cap, "  %-34s %6u B (%s)\n", n->name, n->size, s);
            total += n->size;
            count++;
        }
    }
    if (!count)
        msg_append(msg, cap, "  (пусто — пополните командой pkg download <имя>)\n");
    char s[32];
    format_kb(total, s, sizeof(s));
    msg_append(msg, cap, "Файлов: %d, суммарно %s.\n", count, s);
    return true;
}

/* ---------------------------------------------------------------- */
/* verification / repair                                             */
/* ---------------------------------------------------------------- */

static void verify_one(package_t *p, char *msg, size_t cap,
                       int *files, int *errors)
{
    int local = 0;
    for (int i = 0; i < p->file_count; i++) {
        fs_node_t *n = fs_resolve(fs_root(), p->files[i].path);
        if (!n || n->dir) {
            msg_append(msg, cap, "  ОТСУТСТВУЕТ: %s\n", p->files[i].path);
            local++;
        } else if (!n->content || strcmp(n->content, p->files[i].content) != 0) {
            msg_append(msg, cap, "  ИЗМЕНЁН: %s\n", p->files[i].path);
            local++;
        }
    }
    *files += p->file_count;
    *errors += local;
    msg_append(msg, cap, "Проверка %s %s … %s (CRC 0x%08x)\n",
               p->name, p->installed_version ? p->installed_version : p->version,
               local ? "ошибки" : "OK", pkg_checksum(p));
}

bool pkg_verify(const char *name, char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;

    msg[0] = 0;
    int files = 0, errors = 0;

    if (name && *name) {
        package_t *p = pkg_find(name);
        if (!p) {
            ksnprintf(msg, cap, "pkg: пакет «%s» не найден\n", name);
            return false;
        }
        if (!p->installed) {
            ksnprintf(msg, cap, "pkg: пакет %s не установлен\n", p->name);
            return false;
        }
        verify_one(p, msg, cap, &files, &errors);
    } else {
        for (int i = 0; i < PKG_COUNT; i++)
            if (g_packages[i].installed)
                verify_one(&g_packages[i], msg, cap, &files, &errors);
    }

    msg_append(msg, cap, "Проверено пакетов: %d, файлов: %d, ошибок: %d.\n",
               name && *name ? 1 : pkg_installed_count(), files, errors);
    return errors == 0;
}

bool pkg_fix(char *msg, size_t cap)
{
    if (!msg || cap < 64)
        return false;

    msg[0] = 0;
    int repaired = 0, checked = 0;

    for (int i = 0; i < PKG_COUNT; i++) {
        package_t *p = &g_packages[i];
        if (!p->installed)
            continue;
        int local = 0;
        for (int f = 0; f < p->file_count; f++) {
            checked++;
            fs_node_t *n = fs_resolve(fs_root(), p->files[f].path);
            bool broken = !n || n->dir || !n->content ||
                          strcmp(n->content, p->files[f].content) != 0;
            if (broken && fs_write_file(p->files[f].path, p->files[f].content)) {
                local++;
                repaired++;
            }
        }
        if (local)
            msg_append(msg, cap, "  %s: восстановлено %d файл(ов)\n", p->name, local);
    }

    if (repaired == 0)
        msg_append(msg, cap, "Все файлы установленных пакетов в порядке.\n");
    else
        msg_append(msg, cap, "Восстановлено файлов: %d из %d проверенных.\n",
                   repaired, checked);
    return true;
}

/* ---------------------------------------------------------------- */
/* queries                                                           */
/* ---------------------------------------------------------------- */

int pkg_count(void) { return PKG_COUNT; }

package_t *pkg_at(int index)
{
    if (index < 0 || index >= PKG_COUNT)
        return NULL;
    return &g_packages[index];
}

package_t *pkg_find(const char *name)
{
    for (int i = 0; i < PKG_COUNT; i++)
        if (strcmp(g_packages[i].name, name) == 0)
            return &g_packages[i];
    return NULL;
}

bool pkg_app_installed(int app)
{
    for (int i = 0; i < PKG_COUNT; i++)
        if (g_packages[i].app == app)
            return g_packages[i].installed;
    return true;
}

int pkg_installed_count(void)
{
    int n = 0;
    for (int i = 0; i < PKG_COUNT; i++)
        if (g_packages[i].installed)
            n++;
    return n;
}

int pkg_upgradable_count(void)
{
    int n = 0;
    for (int i = 0; i < PKG_COUNT; i++)
        if (pkg_upgradable(&g_packages[i]))
            n++;
    return n;
}

int pkg_held_count(void)
{
    int n = 0;
    for (int i = 0; i < PKG_COUNT; i++)
        if (g_packages[i].held)
            n++;
    return n;
}

int pkg_total_installed_kb(void)
{
    uint32_t kb = 0;
    for (int i = 0; i < PKG_COUNT; i++)
        if (g_packages[i].installed)
            kb += g_packages[i].size_kb;
    return (int)kb;
}

int pkg_reverse_dep_count(package_t *p, bool installed_only)
{
    int n = 0;
    if (!p)
        return 0;
    for (int i = 0; i < PKG_COUNT; i++) {
        package_t *q = &g_packages[i];
        if (q == p || (installed_only && !q->installed))
            continue;
        for (int k = 0; k < q->dep_count; k++)
            if (dep_matches_pkg(q->deps[k], p->name)) {
                n++;
                break;
            }
    }
    return n;
}

package_t *pkg_reverse_dep(package_t *p, int index, bool installed_only)
{
    if (!p)
        return NULL;
    int n = 0;
    for (int i = 0; i < PKG_COUNT; i++) {
        package_t *q = &g_packages[i];
        if (q == p || (installed_only && !q->installed))
            continue;
        bool dep = false;
        for (int k = 0; k < q->dep_count; k++)
            if (dep_matches_pkg(q->deps[k], p->name)) {
                dep = true;
                break;
            }
        if (dep) {
            if (n == index)
                return q;
            n++;
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------- */
/* init                                                              */
/* ---------------------------------------------------------------- */

void pkg_init(void)
{
    if (g_initialized)
        return;
    g_initialized = true;

    for (int i = 0; i < PKG_COUNT; i++) {
        g_packages[i].installed = false;
        g_packages[i].auto_installed = false;
        g_packages[i].held = false;
        g_packages[i].installed_version = NULL;
    }
    for (int i = 0; i < PIP_COUNT; i++)
        g_pip[i].installed = false;

    /* A fresh XTXOS image ships with the base system and an older Python. */
    package_t *base = pkg_find("xtx-base");
    if (base) {
        base->installed = true;
        base->installed_version = base->version;
    }
    package_t *py = pkg_find("python");
    if (py) {
        py->installed = true;
        py->installed_version = "3.12.2";   /* upgrade available to 3.12.4 */
    }

    fs_mkdir_p("/var/lib/pkg/lists");
    fs_mkdir_p("/var/cache/pkg");
    fs_mkdir_p("/etc/pkg");
    fs_mkdir_p("/usr/bin");
    fs_mkdir_p("/usr/share/doc");
    fs_mkdir_p("/usr/share/applications");

    fs_write_file("/etc/pkg/repos.conf",
        "# XTXOS package repositories\n"
        "[main]\n"
        "url=" REPO_MAIN_URL "\n"
        "suite=stable\n"
        "enabled=1\n"
        "\n"
        "[extra]\n"
        "url=" REPO_EXTRA_URL "\n"
        "suite=stable\n"
        "enabled=1\n");

    /* materialize the preinstalled packages on disk */
    if (base)
        for (int i = 0; i < base->file_count; i++)
            fs_write_file(base->files[i].path, base->files[i].content);
    if (py)
        for (int i = 0; i < py->file_count; i++)
            fs_write_file(py->files[i].path, py->files[i].content);

    fs_write_file("/var/lib/pkg/history.log", "# XTXOS pkg history\n");
    write_status_db();
    write_repo_index();
    history_log("bootstrap", base ? base : &g_packages[0]);
}

/* ---------------------------------------------------------------- */
/* pip (imitation)                                                   */
/* ---------------------------------------------------------------- */

int pip_count(void) { return PIP_COUNT; }

const char *pip_name(int index)
{
    if (index < 0 || index >= PIP_COUNT)
        return "";
    return g_pip[index].name;
}

const char *pip_version(int index)
{
    if (index < 0 || index >= PIP_COUNT)
        return "";
    return g_pip[index].version;
}

bool pip_installed(int index)
{
    if (index < 0 || index >= PIP_COUNT)
        return false;
    return g_pip[index].installed;
}

bool pip_install(const char *name, char *msg, size_t msg_size)
{
    package_t *py = pkg_find("python");
    if (!py || !py->installed) {
        ksnprintf(msg, msg_size,
                  "pip: Python не установлен. Сначала: pkg install python\n");
        return false;
    }
    pip_pkg_t *p = NULL;
    for (int i = 0; i < PIP_COUNT; i++)
        if (strcmp(g_pip[i].name, name) == 0)
            p = &g_pip[i];
    if (!p) {
        ksnprintf(msg, msg_size,
                  "pip: пакет «%s» не найден в локальном индексе\n", name);
        return false;
    }
    if (p->installed) {
        ksnprintf(msg, msg_size, "Requirement already satisfied: %s==%s\n",
                  p->name, p->version);
        return true;
    }
    p->installed = true;
    ksnprintf(msg, msg_size,
              "Collecting %s==%s\n"
              "  Downloading %s-%s-py3-none-any.whl (%u KB)\n"
              "Installing collected packages: %s\n"
              "Successfully installed %s-%s\n"
              "Примечание: это учебная имитация, реального Python-рантайма нет.\n",
              p->name, p->version, p->name, p->version, p->size_kb,
              p->name, p->name, p->version);
    return true;
}

bool pip_remove(const char *name, char *msg, size_t msg_size)
{
    for (int i = 0; i < PIP_COUNT; i++) {
        if (strcmp(g_pip[i].name, name) == 0) {
            if (!g_pip[i].installed) {
                ksnprintf(msg, msg_size,
                          "WARNING: Skipping %s as it is not installed.\n", name);
                return false;
            }
            g_pip[i].installed = false;
            ksnprintf(msg, msg_size, "Successfully uninstalled %s-%s\n",
                      name, g_pip[i].version);
            return true;
        }
    }
    ksnprintf(msg, msg_size, "pip: «%s» не установлен\n", name);
    return false;
}
