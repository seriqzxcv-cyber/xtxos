#include "shell.h"
#include "console.h"
#include "gfx.h"
#include "string.h"
#include "io.h"
#include "pit.h"
#include "rtc.h"
#include "heap.h"
#include "cpuid.h"
#include "pkg.h"
#include "ui.h"

typedef struct __attribute__((packed)) e820_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t acpi;
} e820_entry_t;

static void prompt_path(shell_t *sh, char *out, size_t size)
{
    char full[256];
    fs_path(sh->cwd, full, sizeof(full));
    const char *home = "/home/user";
    size_t hl = strlen(home);
    if (strncmp(full, home, hl) == 0) {
        ksnprintf(out, size, "~%s", full + hl);
    } else {
        strncpy(out, full, size - 1);
        out[size - 1] = 0;
    }
}

void shell_prompt(shell_t *sh)
{
    char p[256];
    prompt_path(sh, p, sizeof(p));
    console_puts(sh->con, "xtx", C_GREEN, 0);
    console_puts(sh->con, "@", C_DIM, 0);
    console_puts(sh->con, "xtxos", C_CYAN, 0);
    console_puts(sh->con, ":", C_DIM, 0);
    console_puts(sh->con, p, C_BLUE, 0);
    console_puts(sh->con, "$ ", C_DIM, 0);
    sh->prompt_cols = sh->con->cx;
    sh->prompt_row = sh->con->cy;
    sh->line[0] = 0;
    sh->len = sh->pos = 0;
    sh->hist_view = -1;
}

void shell_init(shell_t *sh, console_t *con, boot_info_t *boot)
{
    memset(sh, 0, sizeof(*sh));
    sh->con = con;
    sh->boot = boot;
    sh->cwd = fs_resolve(fs_root(), "/home/user");
    sh->hist_count = 0;
    sh->hist_view = -1;
    shell_prompt(sh);
}

static void redraw_line(shell_t *sh)
{
    console_t *c = sh->con;
    c->cx = sh->prompt_cols;
    c->cy = sh->prompt_row;
    console_erase_to_eol(c);
    for (int i = 0; i < sh->len; i++) {
        char utf[8];
        int n = utf8_encode(sh->line[i], utf);
        utf[n] = 0;
        console_puts(c, utf, C_FG, 0);
    }
    c->cx = sh->prompt_cols + sh->pos;
    c->cy = sh->prompt_row;
}

static int max_len(shell_t *sh)
{
    int m = sh->con->cols - sh->prompt_cols - 1;
    if (m > 255)
        m = 255;
    return m;
}

static void history_add(shell_t *sh)
{
    if (sh->len == 0)
        return;
    if (sh->hist_count > 0) {
        int last = (sh->hist_count - 1) % 24;
        if (sh->hist_len[last] == sh->len &&
            memcmp(sh->hist[last], sh->line, (size_t)sh->len * sizeof(uint32_t)) == 0)
            return;
    }
    int slot = sh->hist_count % 24;
    memcpy(sh->hist[slot], sh->line, (size_t)sh->len * sizeof(uint32_t));
    sh->hist_len[slot] = sh->len;
    sh->hist_count++;
    sh->hist_view = -1;
}

static void history_recall(shell_t *sh, int dir)
{
    if (sh->hist_count == 0)
        return;
    int idx;
    if (sh->hist_view < 0)
        idx = sh->hist_count - 1;
    else
        idx = sh->hist_view;

    idx += dir;
    if (idx < 0)
        idx = 0;
    if (idx >= sh->hist_count)
        idx = sh->hist_count - 1;
    sh->hist_view = idx;

    int slot = idx % 24;
    sh->len = sh->hist_len[slot];
    memcpy(sh->line, sh->hist[slot], (size_t)sh->len * sizeof(uint32_t));
    sh->pos = sh->len;
    redraw_line(sh);
}

static void beep(void)
{
    uint32_t div = 1193182u / 880u;
    outb(0x43, 0xB6);
    outb(0x42, (uint8_t)(div & 0xFF));
    outb(0x42, (uint8_t)((div >> 8) & 0xFF));
    uint8_t tmp = inb(0x61);
    outb(0x61, (uint8_t)(tmp | 3));
    pit_sleep_ms(120);
    outb(0x61, (uint8_t)(inb(0x61) & 0xFC));
}

static void print_help(shell_t *sh)
{
    console_t *c = sh->con;
    console_puts(c, "\nКоманды:\n", C_YELLOW, 0);
    console_puts(c, "  help              этот список\n", C_FG, 0);
    console_puts(c, "  clear             очистить экран\n", C_FG, 0);
    console_puts(c, "  echo <текст>      вывести текст\n", C_FG, 0);
    console_puts(c, "  info              сведения о системе\n", C_FG, 0);
    console_puts(c, "  mem               карта памяти\n", C_FG, 0);
    console_puts(c, "  uptime            время работы\n", C_FG, 0);
    console_puts(c, "  date / time       дата и время\n", C_FG, 0);
    console_puts(c, "  pwd / ls / cd     файловая система\n", C_FG, 0);
    console_puts(c, "  cat <файл>        показать файл\n", C_FG, 0);
    console_puts(c, "  mkdir <имя>       создать каталог\n", C_FG, 0);
    console_puts(c, "  touch <имя>       создать пустой файл\n", C_FG, 0);
    console_puts(c, "  write <файл> <текст>  записать файл\n", C_FG, 0);
    console_puts(c, "  rm <путь>         удалить файл/пустой каталог\n", C_FG, 0);
    console_puts(c, "  pkg [list|install|remove|info|search] <имя>  менеджер пакетов\n", C_FG, 0);
    console_puts(c, "  pip [install|uninstall|list] <имя> имитация Python-пакетов\n", C_FG, 0);
    console_puts(c, "  layout            переключить раскладку (Ctrl+Space)\n", C_FG, 0);
    console_puts(c, "  beep              писк спикера\n", C_FG, 0);
    console_puts(c, "  gui               запустить графическую оболочку\n", C_GREEN, 0);
    console_puts(c, "  reboot / halt     перезагрузка / остановка\n", C_FG, 0);
}

static void print_uptime(shell_t *sh)
{
    uint32_t s = pit_uptime_ms() / 1000;
    uint32_t d = s / 86400, h = (s / 3600) % 24, m = (s / 60) % 60, sec = s % 60;
    if (d)
        console_printf(sh->con, C_FG, 0, "Время работы: %u д %u ч %u мин %u с\n", d, h, m, sec);
    else if (h)
        console_printf(sh->con, C_FG, 0, "Время работы: %u ч %u мин %u с\n", h, m, sec);
    else
        console_printf(sh->con, C_FG, 0, "Время работы: %u мин %u с\n", m, sec);
}

static void cmd_info(shell_t *sh)
{
    char brand[64] = "", vendor[16] = "";
    cpu_brand(brand, sizeof(brand));
    cpu_vendor(vendor, sizeof(vendor));
    if (!brand[0])
        strcpy(brand, "XTX Virtual CPU");

    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nXTXOS 0.2\n");
    console_printf(c, C_FG, 0, "  Ядро:        32-bit x86, плоская модель, без libc\n");
    console_printf(c, C_FG, 0, "  Процессор:   %s (%s)\n", brand, vendor);
    console_printf(c, C_FG, 0, "  Экран:       %ux%u, %u bpp, VBE 0x%x\n",
                   sh->boot->width, sh->boot->height, sh->boot->bpp, sh->boot->vbe_mode);
    console_printf(c, C_FG, 0, "  Память:      %u записей E820, куча %u/%u КБ\n",
                   sh->boot->e820_count, heap_used() / 1024, heap_size() / 1024);
    console_printf(c, C_FG, 0, "  Ядро:        %u секторов (%u КБ)\n",
                   sh->boot->kernel_sectors, sh->boot->kernel_sectors / 2);
    console_printf(c, C_FG, 0, "  Загрузчик:   XTX stage1 + stage2, 8 МБ raw-образ\n");
    console_printf(c, C_FG, 0, "  Шрифты:      Adwaita Sans/Mono, кириллица, 4bpp AA\n");
    print_uptime(sh);
    console_printf(c, C_DIM, 0, "  Сборка:      собственный тулчейн GCC + GNU as\n");
}

static void cmd_mem(shell_t *sh)
{
    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nКарта физической памяти (E820):\n");
    e820_entry_t *e = (e820_entry_t *)(uintptr_t)sh->boot->e820_addr;
    static const char *types[] = { "?", "Usable", "Reserved", "ACPI", "NVS", "Unusable" };
    for (uint32_t i = 0; i < sh->boot->e820_count; i++) {
        uint32_t base = (uint32_t)e[i].base;
        uint32_t len = (uint32_t)e[i].length;
        const char *t = e[i].type <= 5 ? types[e[i].type] : "?";
        console_printf(c, C_FG, 0, "  %08x  %8u КБ  %s\n", base, len / 1024, t);
    }
    console_printf(c, C_FG, 0, "\n  Куча ядра:   %u / %u КБ\n", heap_used() / 1024, heap_size() / 1024);
    console_printf(c, C_FG, 0, "  Back buffer: 1280x800x32 @ 0x1000000 (4 МБ)\n");
    console_printf(c, C_FG, 0, "  Обои:        1280x800x32 @ 0x1400000 (4 МБ)\n");
}

static void cmd_ls(shell_t *sh, const char *arg)
{
    fs_node_t *n = arg && *arg ? fs_resolve(sh->cwd, arg) : sh->cwd;
    if (!n) {
        console_printf(sh->con, C_RED, 0, "ls: нет такого пути: %s\n", arg);
        return;
    }
    if (!n->dir) {
        console_printf(sh->con, C_FG, 0, "%s\n", n->name);
        return;
    }
    int count = 0;
    for (fs_node_t *it = n->first_child; it; it = it->next) {
        if (it->dir)
            console_printf(sh->con, C_BLUE, 0, "  %s/\n", it->name);
        else
            console_printf(sh->con, C_FG, 0, "  %s  (%u B)\n", it->name, it->size);
        count++;
    }
    if (!count)
        console_puts(sh->con, "  (пусто)\n", C_DIM, 0);
}

static void cmd_cat(shell_t *sh, const char *arg)
{
    if (!arg || !*arg) {
        console_puts(sh->con, "cat: укажите файл\n", C_RED, 0);
        return;
    }
    fs_node_t *n = fs_resolve(sh->cwd, arg);
    if (!n) {
        console_printf(sh->con, C_RED, 0, "cat: нет такого файла: %s\n", arg);
        return;
    }
    if (n->dir) {
        console_printf(sh->con, C_RED, 0, "cat: это каталог\n");
        return;
    }
    console_puts(sh->con, n->content ? n->content : "", C_FG, 0);
    if (n->content && n->content[0] && n->content[strlen(n->content) - 1] != '\n')
        console_putc(sh->con, '\n', C_FG, 0);
}

static void cmd_cd(shell_t *sh, const char *arg)
{
    fs_node_t *n = arg && *arg ? fs_resolve(sh->cwd, arg) : fs_resolve(fs_root(), "/home/user");
    if (!n) {
        console_printf(sh->con, C_RED, 0, "cd: нет такого каталога: %s\n", arg);
        return;
    }
    if (!n->dir) {
        console_printf(sh->con, C_RED, 0, "cd: это не каталог\n");
        return;
    }
    sh->cwd = n;
}

/* split "dir/sub/name" into its parent directory and the final name */
static bool split_path(shell_t *sh, const char *path,
                       fs_node_t **parent, char *name, size_t name_size)
{
    if (!path || !*path)
        return false;
    const char *last = NULL;
    for (const char *p = path; *p; p++)
        if (*p == '/')
            last = p;
    if (!last) {
        *parent = sh->cwd;
        strncpy(name, path, name_size - 1);
    } else {
        char dirbuf[256];
        size_t n = (size_t)(last - path);
        if (n >= sizeof(dirbuf))
            return false;
        memcpy(dirbuf, path, n);
        dirbuf[n] = 0;
        *parent = dirbuf[0] == '/' ? fs_resolve(fs_root(), dirbuf)
                                   : fs_resolve(sh->cwd, dirbuf);
        if (!*parent || !(*parent)->dir)
            return false;
        strncpy(name, last + 1, name_size - 1);
    }
    name[name_size - 1] = 0;
    return *name != 0;
}

static void cmd_mkdir(shell_t *sh, const char *arg)
{
    if (!arg || !*arg) {
        console_puts(sh->con, "mkdir: укажите имя каталога\n", C_RED, 0);
        return;
    }
    fs_node_t *parent;
    char name[64];
    if (!split_path(sh, arg, &parent, name, sizeof(name)) ||
        !fs_create(parent, name, true, NULL)) {
        console_printf(sh->con, C_RED, 0, "mkdir: не удалось создать «%s»\n", arg);
        return;
    }
}

static void cmd_touch(shell_t *sh, const char *arg)
{
    if (!arg || !*arg) {
        console_puts(sh->con, "touch: укажите имя файла\n", C_RED, 0);
        return;
    }
    fs_node_t *n = fs_resolve(sh->cwd, arg);
    if (n) {
        if (n->dir)
            console_puts(sh->con, "touch: это каталог\n", C_RED, 0);
        return;
    }
    fs_node_t *parent;
    char name[64];
    if (!split_path(sh, arg, &parent, name, sizeof(name)) ||
        !fs_create(parent, name, false, NULL))
        console_printf(sh->con, C_RED, 0, "touch: не удалось создать «%s»\n", arg);
}

static void cmd_rm(shell_t *sh, const char *arg)
{
    if (!arg || !*arg) {
        console_puts(sh->con, "rm: укажите путь\n", C_RED, 0);
        return;
    }
    fs_node_t *n = fs_resolve(sh->cwd, arg);
    if (!n) {
        console_printf(sh->con, C_RED, 0, "rm: нет такого пути: %s\n", arg);
        return;
    }
    if (!fs_remove(n)) {
        console_puts(sh->con, "rm: каталог не пуст или это корень\n", C_RED, 0);
        return;
    }
}

static void cmd_write(shell_t *sh, const char *path, const char *text)
{
    if (!path || !*path) {
        console_puts(sh->con, "write: укажите файл\n", C_RED, 0);
        return;
    }
    fs_node_t *n = fs_resolve(sh->cwd, path);
    if (n) {
        if (n->dir || !fs_write(n, text ? text : "")) {
            console_puts(sh->con, "write: не удалось записать файл\n", C_RED, 0);
            return;
        }
        return;
    }
    fs_node_t *parent;
    char name[64];
    if (!split_path(sh, path, &parent, name, sizeof(name)) ||
        !fs_create(parent, name, false, text ? text : ""))
        console_printf(sh->con, C_RED, 0, "write: не удалось создать «%s»\n", path);
}

static void cmd_pkg(shell_t *sh, int argc, char **argv)
{
    console_t *c = sh->con;
    char msg[512];
    if (argc < 2 || strcmp(argv[1], "list") == 0) {
        console_printf(c, C_YELLOW, 0, "\nПакеты XTXOS:\n");
        for (int i = 0; i < pkg_count(); i++) {
            package_t *p = pkg_at(i);
            console_printf(c, p->installed ? C_GREEN : C_FG, 0, "  %-12s %-8s %6u КБ  %s\n",
                           p->name, p->version, p->size_kb,
                           p->installed ? "установлен" : "не установлен");
            console_printf(c, C_DIM, 0, "               %s\n", p->summary);
        }
        console_puts(c, "\nУстановить: pkg install firefox\n", C_DIM, 0);
        return;
    }
    if (strcmp(argv[1], "install") == 0 || strcmp(argv[1], "add") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_install(argv[2], msg, sizeof(msg))) {
            console_puts(c, msg, C_FG, 0);
            package_t *p = pkg_find(argv[2]);
            if (p && p->app == APP_BROWSER)
                console_puts(c, "Ярлык Firefox теперь открывает браузер.\n", C_GREEN, 0);
        } else {
            console_puts(c, msg, C_RED, 0);
        }
        return;
    }
    if (strcmp(argv[1], "remove") == 0 || strcmp(argv[1], "rm") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_remove(argv[2], msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(argv[1], "search") == 0 && argc >= 3) {
        for (int i = 0; i < pkg_count(); i++) {
            package_t *p = pkg_at(i);
            if (strstr(p->name, argv[2]) || strstr(p->summary, argv[2]))
                console_printf(c, C_FG, 0, "  %s %s — %s\n", p->name, p->version, p->summary);
        }
        return;
    }
    if (strcmp(argv[1], "info") == 0 && argc >= 3) {
        package_t *p = pkg_find(argv[2]);
        if (!p) {
            console_printf(c, C_RED, 0, "pkg: пакет «%s» не найден\n", argv[2]);
            return;
        }
        console_printf(c, C_YELLOW, 0, "%s %s\n", p->name, p->version);
        console_printf(c, C_FG, 0, "  %s\n", p->summary);
        console_printf(c, C_DIM, 0, "  размер: %u КБ\n", p->size_kb);
        console_printf(c, C_DIM, 0, "  зависимость: %s\n", p->dep ? p->dep : "нет");
        console_printf(c, p->installed ? C_GREEN : C_DIM, 0, "  статус: %s\n",
                       p->installed ? "установлен" : "не установлен");
        return;
    }
    console_puts(c, "pkg: команды list, install, remove, info, search\n", C_DIM, 0);
}

static void cmd_pip(shell_t *sh, int argc, char **argv)
{
    console_t *c = sh->con;
    char msg[512];
    if (argc < 2 || strcmp(argv[1], "list") == 0 || strcmp(argv[1], "freeze") == 0) {
        console_puts(c, "\npip (учебная имитация, Python-рантайма нет)\n", C_YELLOW, 0);
        for (int i = 0; i < pip_count(); i++)
            console_printf(c, pip_installed(i) ? C_GREEN : C_DIM, 0, "  %s==%s  %s\n",
                           pip_name(i), pip_version(i),
                           pip_installed(i) ? "installed" : "not installed");
        return;
    }
    if (strcmp(argv[1], "install") == 0) {
        if (argc < 3) {
            console_puts(c, "pip: укажите пакет, например pip install requests\n", C_RED, 0);
            return;
        }
        if (pip_install(argv[2], msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(argv[1], "uninstall") == 0 || strcmp(argv[1], "remove") == 0) {
        if (argc < 3)
            return;
        if (pip_remove(argv[2], msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    console_puts(c, "pip: команды install, uninstall, list\n", C_DIM, 0);
}

static void next_arg(const char **p, char *out, size_t cap)
{
    const char *s = *p;
    while (*s == ' ')
        s++;
    size_t n = 0;
    while (*s && *s != ' ' && n + 1 < cap)
        out[n++] = *s++;
    out[n] = 0;
    while (*s == ' ')
        s++;
    *p = s;
}

static void execute(shell_t *sh, char *utf)
{
    char cmdline[1024];
    strncpy(cmdline, utf, sizeof(cmdline) - 1);
    cmdline[sizeof(cmdline) - 1] = 0;

    char *argv[8] = { 0 };
    int argc = 0;
    char *p = cmdline;
    while (*p && argc < 8) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        argv[argc++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    if (argc == 0)
        return;

    char cmd[32];
    strncpy(cmd, argv[0], sizeof(cmd) - 1);
    cmd[sizeof(cmd) - 1] = 0;
    for (char *q = cmd; *q; q++)
        if (*q >= 'A' && *q <= 'Z')
            *q = (char)(*q + 32);

    if (strcmp(cmd, "help") == 0) {
        print_help(sh);
    } else if (strcmp(cmd, "clear") == 0) {
        console_clear(sh->con);
    } else if (strcmp(cmd, "echo") == 0) {
        const char *rest = utf;
        while (*rest && *rest != ' ')
            rest++;
        while (*rest == ' ')
            rest++;
        console_puts(sh->con, rest, C_FG, 0);
        console_putc(sh->con, '\n', C_FG, 0);
    } else if (strcmp(cmd, "info") == 0) {
        cmd_info(sh);
    } else if (strcmp(cmd, "mem") == 0) {
        cmd_mem(sh);
    } else if (strcmp(cmd, "uptime") == 0) {
        print_uptime(sh);
    } else if (strcmp(cmd, "date") == 0) {
        datetime_t dt;
        rtc_read(&dt);
        console_printf(sh->con, C_FG, 0, "%d %s %d г.\n", dt.day, month_name_ru(dt.month), dt.year);
    } else if (strcmp(cmd, "time") == 0) {
        datetime_t dt;
        rtc_read(&dt);
        console_printf(sh->con, C_FG, 0, "%02d:%02d:%02d\n", dt.hour, dt.minute, dt.second);
    } else if (strcmp(cmd, "pwd") == 0) {
        char path[256];
        fs_path(sh->cwd, path, sizeof(path));
        console_printf(sh->con, C_FG, 0, "%s\n", path);
    } else if (strcmp(cmd, "ls") == 0) {
        cmd_ls(sh, argc > 1 ? argv[1] : NULL);
    } else if (strcmp(cmd, "cd") == 0) {
        cmd_cd(sh, argc > 1 ? argv[1] : NULL);
    } else if (strcmp(cmd, "cat") == 0) {
        cmd_cat(sh, argc > 1 ? argv[1] : NULL);
    } else if (strcmp(cmd, "mkdir") == 0) {
        cmd_mkdir(sh, argc > 1 ? argv[1] : NULL);
    } else if (strcmp(cmd, "touch") == 0) {
        cmd_touch(sh, argc > 1 ? argv[1] : NULL);
    } else if (strcmp(cmd, "rm") == 0) {
        cmd_rm(sh, argc > 1 ? argv[1] : NULL);
    } else if (strcmp(cmd, "write") == 0) {
        const char *p = utf;
        char skip[32], path[128];
        next_arg(&p, skip, sizeof(skip));
        next_arg(&p, path, sizeof(path));
        cmd_write(sh, path, p);
    } else if (strcmp(cmd, "pkg") == 0) {
        cmd_pkg(sh, argc, argv);
    } else if (strcmp(cmd, "pip") == 0) {
        cmd_pip(sh, argc, argv);
    } else if (strcmp(cmd, "layout") == 0) {
        keyboard_set_layout(!keyboard_layout());
        console_printf(sh->con, C_CYAN, 0, "Раскладка: %s\n", keyboard_layout() ? "RU" : "US");
    } else if (strcmp(cmd, "beep") == 0) {
        beep();
    } else if (strcmp(cmd, "theme") == 0) {
        console_puts(sh->con, "Тема применяется в графической оболочке (gui).\n", C_DIM, 0);
    } else if (strcmp(cmd, "gui") == 0 || strcmp(cmd, "startx") == 0) {
        sh->gui_request = true;
    } else if (strcmp(cmd, "reboot") == 0) {
        console_puts(sh->con, "Перезагрузка...\n", C_YELLOW, 0);
        console_render(sh->con);
        gfx_present();
        pit_sleep_ms(120);
        outb(0x64, 0xFE);
        for (;;)
            hlt();
    } else if (strcmp(cmd, "halt") == 0 || strcmp(cmd, "poweroff") == 0) {
        console_puts(sh->con, "Система остановлена. Можно выключить QEMU.\n", C_YELLOW, 0);
        console_render(sh->con);
        gfx_present();
        cli();
        for (;;)
            hlt();
    } else {
        console_printf(sh->con, C_RED, 0, "%s: команда не найдена. Введите help.\n", argv[0]);
    }
}

static void submit(shell_t *sh)
{
    console_newline(sh->con);
    if (sh->len == 0) {
        shell_prompt(sh);
        return;
    }

    char utf[1024];
    int n = 0;
    for (int i = 0; i < sh->len && n < 1000; i++) {
        n += utf8_encode(sh->line[i], utf + n);
    }
    utf[n] = 0;

    history_add(sh);
    execute(sh, utf);
    shell_prompt(sh);
}

void shell_key(shell_t *sh, key_event_t *ev)
{
    if (ev->ctrl && (ev->ch == 'c' || ev->ch == 'C')) {
        console_puts(sh->con, "^C\n", C_RED, 0);
        shell_prompt(sh);
        return;
    }
    if (ev->ctrl && (ev->ch == 'l' || ev->ch == 'L')) {
        console_clear(sh->con);
        sh->prompt_cols = 0;
        sh->prompt_row = 0;
        shell_prompt(sh);
        return;
    }
    if (ev->ctrl && (ev->ch == 'u' || ev->ch == 'U')) {
        sh->len = sh->pos = 0;
        redraw_line(sh);
        return;
    }

    switch (ev->code) {
    case '\n':
        submit(sh);
        return;
    case '\b':
        if (sh->pos > 0) {
            for (int i = sh->pos - 1; i < sh->len - 1; i++)
                sh->line[i] = sh->line[i + 1];
            sh->pos--;
            sh->len--;
            redraw_line(sh);
        }
        return;
    case KEY_DELETE:
        if (sh->pos < sh->len) {
            for (int i = sh->pos; i < sh->len - 1; i++)
                sh->line[i] = sh->line[i + 1];
            sh->len--;
            redraw_line(sh);
        }
        return;
    case KEY_LEFT:
        if (sh->pos > 0) {
            sh->pos--;
            redraw_line(sh);
        }
        return;
    case KEY_RIGHT:
        if (sh->pos < sh->len) {
            sh->pos++;
            redraw_line(sh);
        }
        return;
    case KEY_UP:
        history_recall(sh, -1);
        return;
    case KEY_DOWN:
        history_recall(sh, 1);
        return;
    case KEY_HOME:
        sh->pos = 0;
        redraw_line(sh);
        return;
    case KEY_END:
        sh->pos = sh->len;
        redraw_line(sh);
        return;
    default:
        break;
    }

    uint32_t ch = ev->ch;
    if (ch < 0x20)
        return;
    if (sh->len >= max_len(sh))
        return;
    for (int i = sh->len; i > sh->pos; i--)
        sh->line[i] = sh->line[i - 1];
    sh->line[sh->pos] = ch;
    sh->pos++;
    sh->len++;
    redraw_line(sh);
}
