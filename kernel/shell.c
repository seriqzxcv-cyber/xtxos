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
#include "version.h"
#include "ui.h"
#include "user.h"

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
    const char *home = user_current()->home;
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
    console_t *c = sh->con;
    if (sh->secret_mode) {
        const char *label = "Пароль: ";
        switch (sh->secret_mode) {
        case 1:
            console_printf(c, C_YELLOW, 0, "Пароль для %s: ", sh->secret_name);
            break;
        case 2: case 5:
            label = "Новый пароль: ";
            break;
        case 3: case 6:
            label = "Повторите пароль: ";
            break;
        case 4:
            label = "Текущий пароль: ";
            break;
        case 7:
            label = "Пароль root: ";
            break;
        default:
            break;
        }
        if (sh->secret_mode != 1)
            console_puts(c, label, C_YELLOW, 0);
    } else {
        char p[256];
        prompt_path(sh, p, sizeof(p));
        bool root = user_is_root();
        console_puts(c, root ? "root" : user_current()->name,
                     root ? C_RED : C_GREEN, 0);
        console_puts(c, "@", C_DIM, 0);
        console_puts(c, "xtxos", C_CYAN, 0);
        console_puts(c, ":", C_DIM, 0);
        console_puts(c, p, C_BLUE, 0);
        console_puts(c, root ? "# " : "$ ", C_DIM, 0);
    }
    sh->prompt_cols = c->cx;
    sh->prompt_row = c->cy;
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

static const char *const g_shell_commands[] = {
    "help", "clear", "echo", "info", "ver", "version", "notes", "release",
    "update", "upgrade-all", "tree", "history", "mem", "uptime", "date", "time",
    "pwd", "ls", "cd", "cat", "mkdir", "touch", "write", "rm", "pkg", "apt",
    "apt-get", "pip", "layout", "beep", "theme", "gui", "startx", "reboot",
    "halt", "poweroff", "cuda", "sudo", "whoami", "id", "users", "useradd",
    "userdel", "passwd", "su", "exit", "chmod", "chown"
};
#define SHELL_COMMAND_COUNT ((int)(sizeof(g_shell_commands) / sizeof(g_shell_commands[0])))

static const char *const g_pkg_commands[] = {
    "update", "list", "search", "info", "install", "remove", "upgrade",
    "autoremove", "download", "reinstall", "hold", "unhold", "cache",
    "files", "depends", "rdepends", "verify", "fix", "repo", "clean",
    "history", "help"
};
#define PKG_COMMAND_COUNT ((int)(sizeof(g_pkg_commands) / sizeof(g_pkg_commands[0])))

static void complete_from(shell_t *sh, const char *const *list,
                          int list_count, int start)
{
    char prefix[64];
    int n = 0;
    for (int i = start; i < sh->len && i < start + 63; i++) {
        uint32_t cp = sh->line[i];
        if (cp == ' ')
            break;
        if (cp >= 'A' && cp <= 'Z')
            cp += 32;
        prefix[n++] = (char)cp;
    }
    prefix[n] = 0;
    if (n == 0)
        return;

    const char *match = NULL;
    int count = 0;
    for (int i = 0; i < list_count; i++) {
        const char *cmd = list[i];
        if (strncmp(cmd, prefix, (size_t)n) != 0)
            continue;
        match = cmd;
        count++;
        if (count > 1)
            break;
    }

    if (count == 1) {
        int len = start;
        const char *s = match;
        while (*s && len < 255)
            sh->line[len++] = (uint32_t)*s++;
        sh->line[len++] = ' ';
        sh->len = sh->pos = len;
        redraw_line(sh);
        return;
    }

    if (count > 1) {
        console_t *c = sh->con;
        console_newline(c);
        for (int i = 0; i < list_count; i++)
            if (strncmp(list[i], prefix, (size_t)n) == 0)
                console_printf(c, C_DIM, 0, "  %s", list[i]);
        console_putc(c, '\n', C_DIM, 0);
        c->cx = sh->prompt_cols;
        c->cy = sh->prompt_row;
        redraw_line(sh);
    }
}

static void shell_complete(shell_t *sh)
{
    int word_end = 0;
    while (word_end < sh->len && sh->line[word_end] != ' ')
        word_end++;

    /* Complete pkg/apt subcommands after the command name. */
    if (word_end < sh->len && sh->pos > word_end) {
        char cmd[16];
        int n = word_end < 15 ? word_end : 15;
        for (int i = 0; i < n; i++) {
            uint32_t cp = sh->line[i];
            if (cp >= 'A' && cp <= 'Z')
                cp += 32;
            cmd[i] = (char)cp;
        }
        cmd[n] = 0;
        if (strcmp(cmd, "pkg") == 0 || strcmp(cmd, "apt") == 0 ||
            strcmp(cmd, "apt-get") == 0) {
            complete_from(sh, g_pkg_commands, PKG_COMMAND_COUNT, word_end + 1);
            return;
        }
    }

    complete_from(sh, g_shell_commands, SHELL_COMMAND_COUNT, 0);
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
    console_puts(c, "  ver / notes       версия и заметки выпуска 0.4\n", C_FG, 0);
    console_puts(c, "  update            проверить и установить обновления\n", C_FG, 0);
    console_puts(c, "  tree              дерево RAM-файловой системы\n", C_FG, 0);
    console_puts(c, "  history           история команд\n", C_FG, 0);
    console_puts(c, "  mem               карта памяти\n", C_FG, 0);
    console_puts(c, "  uptime            время работы\n", C_FG, 0);
    console_puts(c, "  date / time       дата и время\n", C_FG, 0);
    console_puts(c, "  pwd / ls [-l] / cd  файловая система и права\n", C_FG, 0);
    console_puts(c, "  cat <файл>        показать файл\n", C_FG, 0);
    console_puts(c, "  mkdir <имя>       создать каталог\n", C_FG, 0);
    console_puts(c, "  touch <имя>       создать пустой файл\n", C_FG, 0);
    console_puts(c, "  write <файл> <текст>  записать файл\n", C_FG, 0);
    console_puts(c, "  rm <путь>         удалить файл/пустой каталог\n", C_FG, 0);
    console_puts(c, "  pkg / apt <команда>  менеджер пакетов (pkg help)\n", C_FG, 0);
    console_puts(c, "  cuda [команда]     права root по паролю (sudo-подобно)\n", C_FG, 0);
    console_puts(c, "  whoami / id        текущий пользователь и UID\n", C_FG, 0);
    console_puts(c, "  useradd <имя> [-r] создать пользователя (root, запрос пароля)\n", C_FG, 0);
    console_puts(c, "  userdel <имя>      удалить пользователя (root)\n", C_FG, 0);
    console_puts(c, "  passwd [имя]       сменить пароль (root — любому)\n", C_FG, 0);
    console_puts(c, "  su <имя>           сменить пользователя по паролю\n", C_FG, 0);
    console_puts(c, "  chmod <режим> <путь> · chown <имя> <путь> (root)\n", C_FG, 0);
    console_puts(c, "  users / exit       список пользователей / выход\n", C_FG, 0);
    console_puts(c, "  pip [install|uninstall|list] <имя> имитация Python-пакетов\n", C_FG, 0);
    console_puts(c, "  layout            переключить раскладку (Ctrl+Space)\n", C_FG, 0);
    console_puts(c, "  beep              писк спикера\n", C_FG, 0);
    console_puts(c, "  gui               запустить графическую оболочку\n", C_GREEN, 0);
    console_puts(c, "  reboot / halt     перезагрузка / остановка\n", C_FG, 0);
    console_puts(c, "  Tab               дополнение имени команды\n", C_DIM, 0);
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

static void tree_node(console_t *c, fs_node_t *n, int depth)
{
    if (!n || depth > 10)
        return;
    for (fs_node_t *it = n->first_child; it; it = it->next) {
        for (int i = 0; i < depth; i++)
            console_puts(c, "  ", C_DIM, 0);
        if (it->dir) {
            console_printf(c, C_BLUE, 0, "%s/\n", it->name);
            tree_node(c, it, depth + 1);
        } else {
            console_printf(c, C_FG, 0, "%s (%u B)\n", it->name, it->size);
        }
    }
}

static void cmd_tree(shell_t *sh)
{
    console_puts(sh->con, "\nДерево RAM-файловой системы:\n", C_YELLOW, 0);
    tree_node(sh->con, fs_root(), 0);
}

static void cmd_history(shell_t *sh)
{
    console_t *c = sh->con;
    if (sh->hist_count == 0) {
        console_puts(c, "История команд пуста.\n", C_DIM, 0);
        return;
    }
    int total = sh->hist_count;
    int start = total > 24 ? total - 24 : 0;
    console_printf(c, C_YELLOW, 0, "\nИстория команд (%d):\n", total);
    for (int i = start; i < total; i++) {
        int slot = i % 24;
        char utf[1024];
        int n = 0;
        for (int k = 0; k < sh->hist_len[slot] && n < 1000; k++)
            n += utf8_encode(sh->hist[slot][k], utf + n);
        utf[n] = 0;
        console_printf(c, C_DIM, 0, "%4d  %s\n", i + 1, utf);
    }
}

static void cmd_ver(shell_t *sh)
{
    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nXTXOS %s\n", XTX_VERSION);
    console_printf(c, C_FG, 0, "  Сборка:     %s\n", XTX_BUILD_DATE);
    console_printf(c, C_FG, 0, "  Ядро:       32-bit x86, плоская модель, без libc\n");
    console_printf(c, C_FG, 0, "  Пакеты:     %d установлено из %d\n",
                   pkg_installed_count(), pkg_count());
    console_printf(c, C_DIM, 0, "  Заметки:    notes\n");
}

static void cmd_update(shell_t *sh)
{
    console_t *c = sh->con;
    char msg[4096], msg2[2048];
    console_puts(c, "\nПроверка обновлений XTXOS…\n", C_YELLOW, 0);
    pkg_update_repos(msg, sizeof(msg));
    console_puts(c, msg, C_FG, 0);
    pkg_upgrade(msg2, sizeof(msg2));
    console_puts(c, msg2, C_FG, 0);
    console_printf(c, C_GREEN, 0,
                   "Система актуальна: XTXOS %s\n", XTX_VERSION);
}

static void cmd_info(shell_t *sh)
{
    char brand[64] = "", vendor[16] = "";
    cpu_brand(brand, sizeof(brand));
    cpu_vendor(vendor, sizeof(vendor));
    if (!brand[0])
        strcpy(brand, "XTX Virtual CPU");

    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nXTXOS 0.4\n");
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

static char mode_bit(uint16_t mode, uint16_t bit, char c)
{
    return (mode & bit) ? c : '-';
}

static const char *owner_name(uint32_t uid)
{
    for (int i = 0; i < user_count(); i++)
        if (user_at(i)->uid == uid)
            return user_at(i)->name;
    return "?";
}

static void cmd_ls(shell_t *sh, const char *arg, bool long_format)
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
        if (long_format) {
            char perms[11];
            perms[0] = it->dir ? 'd' : '-';
            perms[1] = mode_bit(it->mode, 0400, 'r');
            perms[2] = mode_bit(it->mode, 0200, 'w');
            perms[3] = mode_bit(it->mode, 0100, 'x');
            perms[4] = mode_bit(it->mode, 0040, 'r');
            perms[5] = mode_bit(it->mode, 0020, 'w');
            perms[6] = mode_bit(it->mode, 0010, 'x');
            perms[7] = mode_bit(it->mode, 0004, 'r');
            perms[8] = mode_bit(it->mode, 0002, 'w');
            perms[9] = mode_bit(it->mode, 0001, 'x');
            perms[10] = 0;
            console_printf(sh->con, it->uid == 0 ? C_YELLOW : C_FG, 0,
                           "  %s  %-12s %8u B  %s%s\n", perms,
                           owner_name(it->uid), it->size, it->name,
                           it->dir ? "/" : "");
        } else if (it->dir) {
            console_printf(sh->con, C_BLUE, 0, "  %s/\n", it->name);
        } else {
            console_printf(sh->con, C_FG, 0, "  %s  (%u B)\n", it->name, it->size);
        }
        count++;
    }
    if (!count)
        console_puts(sh->con, "  (пусто)\n", C_DIM, 0);
}

static uint16_t parse_octal(const char *s)
{
    uint16_t v = 0;
    while (*s >= '0' && *s <= '7')
        v = (uint16_t)((v << 3) + (uint16_t)(*s++ - '0'));
    return v;
}

static void cmd_chmod(shell_t *sh, const char *mode, const char *path)
{
    if (!user_is_root()) {
        console_puts(sh->con, "chmod: нужны права root (cuda chmod ...)\n", C_RED, 0);
        return;
    }
    fs_node_t *n = path ? fs_resolve(sh->cwd, path) : NULL;
    if (!n || !mode) {
        console_puts(sh->con, "chmod: укажите режим и путь, например 600 file\n", C_RED, 0);
        return;
    }
    fs_chown(n, n->uid, parse_octal(mode));
    console_printf(sh->con, C_GREEN, 0, "Режим %s установлен: %s\n", mode, path);
}

static void cmd_chown(shell_t *sh, const char *owner, const char *path)
{
    if (!user_is_root()) {
        console_puts(sh->con, "chown: нужны права root (cuda chown ...)\n", C_RED, 0);
        return;
    }
    fs_node_t *n = path ? fs_resolve(sh->cwd, path) : NULL;
    user_t *u = owner ? user_find(owner) : NULL;
    if (!n || !u) {
        console_puts(sh->con, "chown: укажите пользователя и путь\n", C_RED, 0);
        return;
    }
    fs_chown(n, u->uid, n->mode);
    console_printf(sh->con, C_GREEN, 0, "Владелец %s установлен: %s\n", owner, path);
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
    if (!fs_can_read(n)) {
        console_printf(sh->con, C_RED, 0, "cat: доступ запрещён (права root)\n");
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
    if (!fs_can_read(n)) {
        console_printf(sh->con, C_RED, 0, "cd: доступ запрещён\n");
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
        !fs_can_write(parent) ||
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
        else if (!fs_can_write(n))
            console_puts(sh->con, "touch: доступ запрещён\n", C_RED, 0);
        return;
    }
    fs_node_t *parent;
    char name[64];
    if (!split_path(sh, arg, &parent, name, sizeof(name)) ||
        !fs_can_write(parent) ||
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
    if (!fs_can_write(n) || !fs_can_write(n->parent ? n->parent : n)) {
        console_puts(sh->con, "rm: доступ запрещён\n", C_RED, 0);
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
        if (!fs_can_write(n)) {
            console_puts(sh->con, "write: доступ запрещён\n", C_RED, 0);
            return;
        }
        if (n->dir || !fs_write(n, text ? text : "")) {
            console_puts(sh->con, "write: не удалось записать файл\n", C_RED, 0);
            return;
        }
        return;
    }
    fs_node_t *parent;
    char name[64];
    if (!split_path(sh, path, &parent, name, sizeof(name)) ||
        !fs_can_write(parent) ||
        !fs_create(parent, name, false, text ? text : ""))
        console_printf(sh->con, C_RED, 0, "write: не удалось создать «%s»\n", path);
}

static bool ci_contains(const char *hay, const char *needle)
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

static void dep_name_of(const char *dep, char *out, size_t cap)
{
    size_t n = 0;
    while (*dep == ' ')
        dep++;
    while (*dep && *dep != '<' && *dep != '>' && *dep != '=' && *dep != ' ' &&
           n + 1 < cap)
        out[n++] = *dep++;
    out[n] = 0;
}

static void pkg_list(shell_t *sh, int mode)
{
    console_t *c = sh->con;
    int shown = 0;

    console_puts(c, "\n", C_FG, 0);
    console_printf(c, C_YELLOW, 0, "Пакеты XTXOS · репозитории main и extra\n");
    for (int i = 0; i < pkg_count(); i++) {
        package_t *p = pkg_at(i);
        if (mode == 1 && !p->installed)
            continue;
        if (mode == 2 && !pkg_upgradable(p))
            continue;
        if (mode == 3 && p->installed)
            continue;
        if (mode == 4 && !p->held)
            continue;

        const char *marker = p->held ? "зак" : (!p->installed ? "   " :
                             (pkg_upgradable(p) ? "обн" : "уст"));
        uint32_t color = p->held ? C_YELLOW : (!p->installed ? C_DIM :
                         (pkg_upgradable(p) ? C_YELLOW : C_GREEN));
        console_printf(c, color, 0, "  [%s] %-14s %-8s %-5s ", marker, p->name,
                       p->installed ? p->installed_version : p->version, p->repo);
        console_printf(c, C_FG, 0, "%s\n", p->summary);
        if (pkg_upgradable(p))
            console_printf(c, C_YELLOW, 0, "             обновление: %s → %s\n",
                           p->installed_version, p->version);
        shown++;
    }
    if (!shown)
        console_puts(c, "  (в этой выборке нет пакетов)\n", C_DIM, 0);

    console_printf(c, C_DIM, 0,
                   "\nУстановлено %d из %d · доступно обновлений: %d · закреплено: %d\n",
                   pkg_installed_count(), pkg_count(), pkg_upgradable_count(),
                   pkg_held_count());
    console_puts(c, "Установка: pkg install <имя> · поиск: pkg search <текст>\n",
                 C_DIM, 0);
}

static void pkg_search(shell_t *sh, const char *term)
{
    console_t *c = sh->con;
    int found = 0;
    console_printf(c, C_YELLOW, 0, "\nПоиск: %s\n", term);
    for (int i = 0; i < pkg_count(); i++) {
        package_t *p = pkg_at(i);
        if (!ci_contains(p->name, term) && !ci_contains(p->summary, term) &&
            !ci_contains(p->description, term))
            continue;
        const char *marker = !p->installed ? "   " :
                             (pkg_upgradable(p) ? "обн" : "уст");
        uint32_t color = !p->installed ? C_DIM :
                         (pkg_upgradable(p) ? C_YELLOW : C_GREEN);
        console_printf(c, color, 0, "  [%s] %-14s %-8s ", marker, p->name,
                       p->installed ? p->installed_version : p->version);
        console_printf(c, C_FG, 0, "%s\n", p->summary);
        found++;
    }
    if (!found)
        console_printf(c, C_DIM, 0, "  По запросу «%s» ничего не найдено.\n", term);
}

static void pkg_info(shell_t *sh, package_t *p)
{
    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\n%s %s\n", p->name, p->version);
    console_printf(c, C_FG, 0, "  %s\n", p->summary);
    console_printf(c, C_DIM, 0, "  Репозиторий:       %s\n", p->repo);
    console_printf(c, C_DIM, 0, "  Сопровождающий:    %s\n", p->maintainer);
    console_printf(c, C_DIM, 0,
                   "  Размер:            %u КБ (загрузка %u КБ, файлов %u)\n",
                   p->size_kb, p->download_kb, p->file_count);
    console_printf(c, C_DIM, 0, "  Контрольная сумма: 0x%08x\n", pkg_checksum(p));

    if (!p->installed)
        console_puts(c, "  Статус:            не установлен\n", C_DIM, 0);
    else if (pkg_upgradable(p))
        console_printf(c, C_YELLOW, 0,
                       "  Статус:            установлен %s, доступно обновление\n",
                       p->installed_version);
    else
        console_printf(c, C_GREEN, 0, "  Статус:            установлен %s\n",
                       p->installed_version);

    if (p->dep_count) {
        console_puts(c, "  Зависимости:       ", C_DIM, 0);
        for (int i = 0; i < p->dep_count; i++)
            console_printf(c, C_FG, 0, "%s%s", i ? ", " : "", p->deps[i]);
        console_putc(c, '\n', C_DIM, 0);
        for (int i = 0; i < p->dep_count; i++) {
            char dn[32];
            dep_name_of(p->deps[i], dn, sizeof(dn));
            package_t *d = pkg_find(dn);
            if (d)
                console_printf(c, d->installed ? C_GREEN : C_DIM, 0,
                               "      %s — %s\n", d->name,
                               d->installed ? d->installed_version
                                            : "не установлен");
        }
    } else {
        console_puts(c, "  Зависимости:       нет\n", C_DIM, 0);
    }

    if (p->held)
        console_puts(c, "  Флаг:              held (обновление и удаление заблокированы)\n",
                     C_YELLOW, 0);

    if (p->conflict_count) {
        console_puts(c, "  Конфликты:         ", C_DIM, 0);
        for (int i = 0; i < p->conflict_count; i++)
            console_printf(c, C_FG, 0, "%s%s", i ? ", " : "", p->conflicts[i]);
        console_putc(c, '\n', C_DIM, 0);
    }

    console_printf(c, C_DIM, 0, "  Файлы (%u):\n", p->file_count);
    for (int i = 0; i < p->file_count; i++)
        console_printf(c, C_FG, 0, "      %-40s %u B\n", p->files[i].path,
                       (unsigned)strlen(p->files[i].content));

    console_puts(c, "  Описание:\n", C_DIM, 0);
    console_printf(c, C_FG, 0, "    %s\n", p->description);
}

static void pkg_files_cmd(shell_t *sh, package_t *p)
{
    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nФайлы пакета %s %s (%s):\n", p->name,
                   p->installed ? p->installed_version : p->version,
                   p->installed ? "установлен" : "не установлен");
    for (int i = 0; i < p->file_count; i++) {
        fs_node_t *n = fs_resolve(fs_root(), p->files[i].path);
        const char *state = !n ? "нет на диске" :
                            (n->dir ? "каталог" : "есть на диске");
        console_printf(c, C_FG, 0, "  %-40s %5u B  %s\n", p->files[i].path,
                       (unsigned)strlen(p->files[i].content), state);
    }
}

static void pkg_depends_cmd(shell_t *sh, package_t *p)
{
    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nЗависимости %s %s:\n", p->name, p->version);
    if (!p->dep_count) {
        console_puts(c, "  нет\n", C_DIM, 0);
        return;
    }
    for (int i = 0; i < p->dep_count; i++) {
        char dn[32];
        dep_name_of(p->deps[i], dn, sizeof(dn));
        package_t *d = pkg_find(dn);
        console_printf(c, C_FG, 0, "  %s", p->deps[i]);
        if (d)
            console_printf(c, d->installed ? C_GREEN : C_DIM, 0,
                           "  →  %s %s\n", d->name,
                           d->installed ? d->installed_version : "не установлен");
        else
            console_puts(c, "  →  НЕ НАЙДЕН В РЕПОЗИТОРИИ\n", C_RED, 0);
    }
}

static void pkg_rdepends_cmd(shell_t *sh, package_t *p)
{
    console_t *c = sh->con;
    int found = 0;
    console_printf(c, C_YELLOW, 0, "\nОбратные зависимости %s (кто требует его):\n",
                   p->name);
    for (int i = 0; i < pkg_count(); i++) {
        package_t *q = pkg_at(i);
        if (q == p)
            continue;
        for (int k = 0; k < q->dep_count; k++) {
            char dn[32];
            dep_name_of(q->deps[k], dn, sizeof(dn));
            if (strcmp(dn, p->name) != 0)
                continue;
            console_printf(c, q->installed ? C_GREEN : C_DIM, 0,
                           "  %-14s %-8s %s\n", q->name,
                           q->installed ? q->installed_version : q->version,
                           q->installed ? "установлен" : "не установлен");
            found++;
            break;
        }
    }
    if (!found)
        console_puts(c, "  нет\n", C_DIM, 0);
}

static void pkg_file_owner(shell_t *sh, const char *path)
{
    console_t *c = sh->con;
    console_printf(c, C_YELLOW, 0, "\nФайл: %s\n", path);
    int found = 0;
    for (int i = 0; i < pkg_count(); i++) {
        package_t *p = pkg_at(i);
        for (int k = 0; k < p->file_count; k++) {
            if (strcmp(p->files[k].path, path) != 0)
                continue;
            console_printf(c, p->installed ? C_GREEN : C_DIM, 0,
                           "  %s %s — %s\n", p->name,
                           p->installed ? p->installed_version : p->version,
                           p->installed ? "установлен" : "не установлен");
            found++;
            break;
        }
    }
    if (!found)
        console_puts(c, "  Ни один пакет не содержит этот файл.\n", C_DIM, 0);
}

static void pkg_dep_tree(shell_t *sh, package_t *p, int depth,
                         package_t **stack, int *count)
{
    if (!p || depth > 6)
        return;
    for (int i = 0; i < *count; i++)
        if (stack[i] == p)
            return;
    if (*count >= 8)
        return;
    char pad[16];
    int n = 0;
    while (n < 14 && n < depth * 2)
        pad[n++] = ' ';
    if (depth > 0)
        pad[n++] = 0;
    else
        pad[n++] = 0;
    stack[(*count)++] = p;
    console_printf(sh->con, p->installed ? C_GREEN : C_DIM, 0,
                   "  %s%s %s\n", pad, p->name,
                   p->installed ? p->installed_version : p->version);
    for (int i = 0; i < p->dep_count; i++) {
        char dn[32];
        dep_name_of(p->deps[i], dn, sizeof(dn));
        package_t *d = pkg_find(dn);
        if (d)
            pkg_dep_tree(sh, d, depth + 1, stack, count);
        else
            console_printf(sh->con, C_RED, 0, "  %s%s — не найден\n",
                           pad, dn);
    }
    (*count)--;
}

static void cmd_pkg(shell_t *sh, int argc, char **argv)
{
    console_t *c = sh->con;
    char msg[4096];
    const char *sub = argc >= 2 ? argv[1] : "help";

    static const char *const privileged[] = {
        "install", "add", "remove", "rm", "delete", "upgrade",
        "dist-upgrade", "autoremove", "update", "refresh", "download",
        "fetch", "reinstall", "hold", "unhold", "fix", "clean", "repo"
    };
    bool needs_root = false;
    for (unsigned i = 0; i < sizeof(privileged) / sizeof(privileged[0]); i++)
        if (strcmp(sub, privileged[i]) == 0)
            needs_root = true;
    if (needs_root && !user_is_root()) {
        console_puts(c, "pkg: insufficient privileges. Используйте cuda pkg ...\n",
                     C_RED, 0);
        return;
    }

    if (strcmp(sub, "help") == 0 || strcmp(sub, "--help") == 0 ||
        strcmp(sub, "-h") == 0) {
        console_puts(c, "\nМенеджер пакетов XTXOS · синтаксис как у apt\n", C_YELLOW, 0);
        console_puts(c, "  pkg update                     обновить индексы репозиториев\n", C_FG, 0);
        console_puts(c, "  pkg list [--installed|--available|--upgradable|--held]\n", C_FG, 0);
        console_puts(c, "  pkg search <текст>             поиск по имени и описанию\n", C_FG, 0);
        console_puts(c, "  pkg info <имя>                 сведения о пакете\n", C_FG, 0);
        console_puts(c, "  pkg install <имя...>           установить (с зависимостями)\n", C_FG, 0);
        console_puts(c, "  pkg remove <имя...>            удалить пакеты\n", C_FG, 0);
        console_puts(c, "  pkg upgrade                    обновить установленные\n", C_FG, 0);
        console_puts(c, "  pkg upgrade --dry-run          показать план без установки\n", C_FG, 0);
        console_puts(c, "  pkg autoremove                 удалить ненужные зависимости\n", C_FG, 0);
        console_puts(c, "  pkg download <имя>             загрузить архив в кэш\n", C_FG, 0);
        console_puts(c, "  pkg reinstall <имя>            переустановить файлы пакета\n", C_FG, 0);
        console_puts(c, "  pkg hold <имя>                 закрепить версию (unhold — снять)\n", C_FG, 0);
        console_puts(c, "  pkg cache                      показать кэш пакетов\n", C_FG, 0);
        console_puts(c, "  pkg files <имя>                файлы пакета\n", C_FG, 0);
        console_puts(c, "  pkg file <путь>                какой пакет содержит файл\n", C_FG, 0);
        console_puts(c, "  pkg depends <имя> [--tree]     зависимости / дерево зависимостей\n", C_FG, 0);
        console_puts(c, "  pkg rdepends <имя>             обратные зависимости\n", C_FG, 0);
        console_puts(c, "  pkg verify [имя]               проверить целостность файлов\n", C_FG, 0);
        console_puts(c, "  pkg fix                        восстановить изменённые файлы\n", C_FG, 0);
        console_puts(c, "  pkg repo                       репозитории и индексы\n", C_FG, 0);
        console_puts(c, "  pkg clean                      очистить кэш\n", C_FG, 0);
        console_puts(c, "  pkg history                    журнал транзакций\n", C_FG, 0);
        console_puts(c, "  apt / apt-get — синонимы pkg\n", C_DIM, 0);
        return;
    }

    if (strcmp(sub, "list") == 0 || strcmp(sub, "ls") == 0) {
        int mode = 0;
        if (argc >= 3) {
            if (strcmp(argv[2], "--installed") == 0 || strcmp(argv[2], "-i") == 0)
                mode = 1;
            else if (strcmp(argv[2], "--upgradable") == 0 ||
                     strcmp(argv[2], "--upgradeable") == 0 ||
                     strcmp(argv[2], "-u") == 0)
                mode = 2;
            else if (strcmp(argv[2], "--available") == 0)
                mode = 3;
            else if (strcmp(argv[2], "--held") == 0)
                mode = 4;
        }
        pkg_list(sh, mode);
        return;
    }
    if (strcmp(sub, "installed") == 0) {
        pkg_list(sh, 1);
        return;
    }
    if (strcmp(sub, "upgradable") == 0 || strcmp(sub, "upgradeable") == 0) {
        pkg_list(sh, 2);
        return;
    }
    if (strcmp(sub, "available") == 0) {
        pkg_list(sh, 3);
        return;
    }
    if (strcmp(sub, "search") == 0 || strcmp(sub, "find") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите строку поиска\n", C_RED, 0);
            return;
        }
        pkg_search(sh, argv[2]);
        return;
    }
    if (strcmp(sub, "info") == 0 || strcmp(sub, "show") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        package_t *p = pkg_find(argv[2]);
        if (!p) {
            console_printf(c, C_RED, 0, "pkg: пакет «%s» не найден\n", argv[2]);
            return;
        }
        pkg_info(sh, p);
        return;
    }
    if (strcmp(sub, "install") == 0 || strcmp(sub, "add") == 0) {
        const char *names[8];
        int n = 0;
        for (int i = 2; i < argc && n < 8; i++)
            if (argv[i][0] != '-')
                names[n++] = argv[i];
        if (!n) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_install_many(names, n, msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "remove") == 0 || strcmp(sub, "rm") == 0 ||
        strcmp(sub, "delete") == 0) {
        const char *names[8];
        int n = 0;
        for (int i = 2; i < argc && n < 8; i++)
            if (argv[i][0] != '-')
                names[n++] = argv[i];
        if (!n) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_remove_many(names, n, msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "upgrade") == 0 || strcmp(sub, "dist-upgrade") == 0) {
        bool dry = false;
        for (int i = 2; i < argc; i++)
            if (strcmp(argv[i], "--dry-run") == 0 || strcmp(argv[i], "-n") == 0)
                dry = true;
        bool ok = dry ? pkg_upgrade_dry_run(msg, sizeof(msg)) :
                        pkg_upgrade(msg, sizeof(msg));
        if (ok)
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "update") == 0 || strcmp(sub, "refresh") == 0) {
        if (pkg_update_repos(msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "autoremove") == 0) {
        if (pkg_autoremove(msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "download") == 0 || strcmp(sub, "fetch") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_download(argv[2], msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "reinstall") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_reinstall(argv[2], msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "hold") == 0 || strcmp(sub, "unhold") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        if (pkg_hold(argv[2], strcmp(sub, "hold") == 0, msg, sizeof(msg)))
            console_puts(c, msg, C_GREEN, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "cache") == 0) {
        if (pkg_cache_list(msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "verify") == 0 || strcmp(sub, "check") == 0) {
        bool ok = pkg_verify(argc >= 3 ? argv[2] : NULL, msg, sizeof(msg));
        console_puts(c, msg, ok ? C_FG : C_RED, 0);
        return;
    }
    if (strcmp(sub, "fix") == 0 || strcmp(sub, "repair") == 0) {
        if (pkg_fix(msg, sizeof(msg)))
            console_puts(c, msg, C_FG, 0);
        else
            console_puts(c, msg, C_RED, 0);
        return;
    }
    if (strcmp(sub, "files") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        package_t *p = pkg_find(argv[2]);
        if (!p) {
            console_printf(c, C_RED, 0, "pkg: пакет «%s» не найден\n", argv[2]);
            return;
        }
        pkg_files_cmd(sh, p);
        return;
    }
    if (strcmp(sub, "depends") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        package_t *p = pkg_find(argv[2]);
        if (!p) {
            console_printf(c, C_RED, 0, "pkg: пакет «%s» не найден\n", argv[2]);
            return;
        }
        if (argc >= 4 && strcmp(argv[3], "--tree") == 0) {
            package_t *stack[8];
            int count = 0;
            console_printf(c, C_YELLOW, 0, "\nДерево зависимостей %s:\n", p->name);
            pkg_dep_tree(sh, p, 0, stack, &count);
        } else {
            pkg_depends_cmd(sh, p);
        }
        return;
    }
    if (strcmp(sub, "file") == 0 || strcmp(sub, "owns") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите путь к файлу\n", C_RED, 0);
            return;
        }
        pkg_file_owner(sh, argv[2]);
        return;
    }
    if (strcmp(sub, "rdepends") == 0 || strcmp(sub, "rsearch") == 0) {
        if (argc < 3) {
            console_puts(c, "pkg: укажите имя пакета\n", C_RED, 0);
            return;
        }
        package_t *p = pkg_find(argv[2]);
        if (!p) {
            console_printf(c, C_RED, 0, "pkg: пакет «%s» не найден\n", argv[2]);
            return;
        }
        pkg_rdepends_cmd(sh, p);
        return;
    }
    if (strcmp(sub, "repo") == 0 || strcmp(sub, "repos") == 0 ||
        strcmp(sub, "sources") == 0) {
        int main_n = 0, extra_n = 0;
        for (int i = 0; i < pkg_count(); i++)
            if (strcmp(pkg_at(i)->repo, "main") == 0)
                main_n++;
            else
                extra_n++;
        console_puts(c, "\nРепозитории XTXOS:\n", C_YELLOW, 0);
        console_printf(c, C_FG, 0, "  main   http://repo.xtxos.local/xtxos        %d пакетов\n", main_n);
        console_printf(c, C_FG, 0, "  extra  http://repo.xtxos.local/xtxos-extra  %d пакетов\n", extra_n);
        console_puts(c, "  Конфигурация: /etc/pkg/repos.conf\n", C_DIM, 0);
        console_puts(c, "  Индексы:      /var/lib/pkg/lists/{main,extra}\n", C_DIM, 0);
        return;
    }
    if (strcmp(sub, "clean") == 0 || strcmp(sub, "clear-cache") == 0) {
        fs_node_t *dir = fs_resolve(fs_root(), "/var/cache/pkg");
        int removed = 0;
        if (dir && dir->dir) {
            fs_node_t *n = dir->first_child;
            while (n) {
                fs_node_t *next = n->next;
                if (!n->dir && fs_remove(n))
                    removed++;
                n = next;
            }
        }
        console_printf(c, C_FG, 0, "Кэш пакетов очищен. Удалено файлов: %d.\n",
                       removed);
        return;
    }
    if (strcmp(sub, "history") == 0 || strcmp(sub, "log") == 0) {
        fs_node_t *n = fs_resolve(fs_root(), "/var/lib/pkg/history.log");
        if (!n || !n->content || !n->content[0]) {
            console_puts(c, "Журнал транзакций пуст.\n", C_DIM, 0);
            return;
        }
        console_puts(c, n->content, C_FG, 0);
        return;
    }

    console_printf(c, C_RED, 0,
                   "pkg: неизвестная команда «%s». Введите pkg help.\n", sub);
}

static void cmd_pip(shell_t *sh, int argc, char **argv)
{
    console_t *c = sh->con;
    char msg[512];
    if (argc >= 2 && (strcmp(argv[1], "install") == 0 ||
                      strcmp(argv[1], "uninstall") == 0 ||
                      strcmp(argv[1], "remove") == 0) && !user_is_root()) {
        console_puts(c, "pip: insufficient privileges. Используйте cuda.\n", C_RED, 0);
        return;
    }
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

static void execute(shell_t *sh, char *utf);

static void secret_clear(shell_t *sh)
{
    sh->secret_mode = 0;
    sh->secret_buf[0] = 0;
    sh->secret_len = 0;
}

static void secret_begin(shell_t *sh, int mode, const char *name,
                         bool root, const char *command)
{
    sh->secret_mode = mode;
    if (name)
        strncpy(sh->secret_name, name, sizeof(sh->secret_name) - 1);
    else
        sh->secret_name[0] = 0;
    sh->secret_root = root;
    sh->secret_command[0] = 0;
    if (command)
        strncpy(sh->secret_command, command, sizeof(sh->secret_command) - 1);
    sh->secret_buf[0] = 0;
    sh->secret_len = 0;
    shell_prompt(sh);
}

static void secret_finish(shell_t *sh)
{
    int mode = sh->secret_mode;
    char pass[64];
    sh->secret_buf[sh->secret_len] = 0;
    strncpy(pass, sh->secret_buf, sizeof(pass) - 1);
    char msg[256];
    secret_clear(sh);

    if (mode == 1) {                       /* su */
        user_t *u = user_find(sh->secret_name);
        if (!u) {
            console_printf(sh->con, C_RED, 0, "su: пользователь не найден\n");
        } else if (!user_is_root() && !user_check_password(u, pass)) {
            console_puts(sh->con, "su: неверный пароль\n", C_RED, 0);
        } else {
            user_login(sh->secret_name, msg, sizeof(msg));
            sh->cwd = fs_resolve(fs_root(), user_current()->home);
            console_puts(sh->con, msg, C_GREEN, 0);
        }
    } else if (mode == 2) {                /* useradd: first password */
        strncpy(sh->secret_first, pass, sizeof(sh->secret_first) - 1);
        secret_begin(sh, 3, sh->secret_name, sh->secret_root, NULL);
        return;
    } else if (mode == 3) {                /* useradd: confirm */
        if (strcmp(pass, sh->secret_first) != 0) {
            console_puts(sh->con, "Пароли не совпадают. Пользователь не создан.\n", C_RED, 0);
        } else {
            if (user_add(sh->secret_name, sh->secret_first, sh->secret_root,
                         msg, sizeof(msg)))
                console_puts(sh->con, msg, C_GREEN, 0);
            else
                console_puts(sh->con, msg, C_RED, 0);
        }
    } else if (mode == 4) {                /* passwd: old password */
        if (!user_check_password(user_current(), pass)) {
            console_puts(sh->con, "passwd: неверный пароль\n", C_RED, 0);
        } else {
            secret_begin(sh, 5, sh->secret_name, false, NULL);
            return;
        }
    } else if (mode == 5) {                /* passwd: new */
        strncpy(sh->secret_first, pass, sizeof(sh->secret_first) - 1);
        secret_begin(sh, 6, sh->secret_name, false, NULL);
        return;
    } else if (mode == 6) {                /* passwd: confirm */
        user_t *u = sh->secret_name[0] ? user_find(sh->secret_name) : user_current();
        if (strcmp(pass, sh->secret_first) != 0) {
            console_puts(sh->con, "Пароли не совпадают.\n", C_RED, 0);
        } else if (!u || !user_set_password(u, sh->secret_first)) {
            console_puts(sh->con, "passwd: не удалось сменить пароль.\n", C_RED, 0);
        } else {
            console_printf(sh->con, C_GREEN, 0, "Пароль пользователя %s изменён.\n",
                           u->name);
        }
    } else if (mode == 7) {                /* cuda */
        user_t *root = user_find("root");
        if (!user_is_root()) {
            if (!root || !user_check_password(root, pass)) {
                console_puts(sh->con, "cuda: неверный пароль root\n", C_RED, 0);
                shell_prompt(sh);
                return;
            }
            user_elevate();
        }
        if (sh->secret_command[0]) {
            char command[512];
            strncpy(command, sh->secret_command, sizeof(command) - 1);
            execute(sh, command);
            user_touch_elevation();
        } else {
            console_puts(sh->con,
                         "Режим суперпользователя активен (timeout 2 мин). exit — выйти.\n",
                         C_GREEN, 0);
        }
    }
    if (!sh->secret_mode)
        shell_prompt(sh);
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
    } else if (strcmp(cmd, "ver") == 0 || strcmp(cmd, "version") == 0) {
        cmd_ver(sh);
    } else if (strcmp(cmd, "notes") == 0 || strcmp(cmd, "release") == 0) {
        console_puts(sh->con, xtx_release_notes(), C_FG, 0);
    } else if (strcmp(cmd, "update") == 0 || strcmp(cmd, "upgrade-all") == 0) {
        cmd_update(sh);
    } else if (strcmp(cmd, "tree") == 0) {
        cmd_tree(sh);
    } else if (strcmp(cmd, "history") == 0) {
        cmd_history(sh);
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
        bool long_format = argc >= 2 && strcmp(argv[1], "-l") == 0;
        cmd_ls(sh, long_format ? (argc >= 3 ? argv[2] : NULL) :
                    (argc >= 2 ? argv[1] : NULL), long_format);
    } else if (strcmp(cmd, "chmod") == 0) {
        cmd_chmod(sh, argc >= 2 ? argv[1] : NULL, argc >= 3 ? argv[2] : NULL);
    } else if (strcmp(cmd, "chown") == 0) {
        cmd_chown(sh, argc >= 2 ? argv[1] : NULL, argc >= 3 ? argv[2] : NULL);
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
    } else if (strcmp(cmd, "pkg") == 0 || strcmp(cmd, "apt") == 0 ||
               strcmp(cmd, "apt-get") == 0) {
        cmd_pkg(sh, argc, argv);
    } else if (strcmp(cmd, "pip") == 0) {
        cmd_pip(sh, argc, argv);
    } else if (strcmp(cmd, "layout") == 0) {
        keyboard_set_layout(!keyboard_layout());
        console_printf(sh->con, C_CYAN, 0, "Раскладка: %s\n", keyboard_layout() ? "RU" : "US");
    } else if (strcmp(cmd, "beep") == 0) {
        beep();
    } else if (strcmp(cmd, "whoami") == 0) {
        console_printf(sh->con, C_FG, 0, "%s (uid %u, gid %u)%s\n",
                       user_current()->name, user_current()->uid,
                       user_current()->gid,
                       user_is_root() ? " — root" : "");
    } else if (strcmp(cmd, "id") == 0) {
        console_printf(sh->con, C_FG, 0,
                       "uid=%u(%s) gid=%u home=%s %s\n",
                       user_current()->uid, user_current()->name,
                       user_current()->gid, user_current()->home,
                       user_is_root() ? "superuser" : "user");
    } else if (strcmp(cmd, "users") == 0) {
        console_puts(sh->con, "\nПользователи XTXOS:\n", C_YELLOW, 0);
        for (int i = 0; i < user_count(); i++) {
            user_t *u = user_at(i);
            console_printf(sh->con, u->superuser ? C_RED : C_GREEN, 0,
                           "  %-12s uid=%-5u %-18s %s\n",
                           u->name, u->uid, u->home,
                           u->superuser ? "суперпользователь" : "обычный");
        }
    } else if (strcmp(cmd, "useradd") == 0) {
        if (!user_is_root()) {
            console_puts(sh->con, "useradd: нужны права root (cuda useradd ...)\n", C_RED, 0);
        } else if (argc < 2) {
            console_puts(sh->con, "useradd: укажите имя пользователя\n", C_RED, 0);
        } else {
            bool root = false;
            const char *name = NULL;
            for (int i = 1; i < argc; i++) {
                if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--root") == 0)
                    root = true;
                else if (argv[i][0] != '-')
                    name = argv[i];
            }
            if (!name)
                console_puts(sh->con, "useradd: укажите имя\n", C_RED, 0);
            else
                secret_begin(sh, 2, name, root, NULL);
        }
    } else if (strcmp(cmd, "userdel") == 0) {
        char msg[256];
        if (!user_is_root())
            console_puts(sh->con, "userdel: нужны права root\n", C_RED, 0);
        else if (argc < 2)
            console_puts(sh->con, "userdel: укажите имя\n", C_RED, 0);
        else if (user_del(argv[1], msg, sizeof(msg)))
            console_puts(sh->con, msg, C_GREEN, 0);
        else
            console_puts(sh->con, msg, C_RED, 0);
    } else if (strcmp(cmd, "passwd") == 0) {
        const char *target = argc >= 2 ? argv[1] : user_current()->name;
        user_t *u = user_find(target);
        if (!u) {
            console_printf(sh->con, C_RED, 0, "passwd: пользователь %s не найден\n", target);
        } else if (u != user_current() && !user_is_root()) {
            console_puts(sh->con, "passwd: можно менять только свой пароль\n", C_RED, 0);
        } else if (user_is_root()) {
            secret_begin(sh, 5, u->name, false, NULL);
        } else {
            secret_begin(sh, 4, u->name, false, NULL);
        }
    } else if (strcmp(cmd, "su") == 0) {
        char msg[256];
        if (argc < 2) {
            console_puts(sh->con, "su: укажите пользователя\n", C_RED, 0);
        } else if (!user_find(argv[1])) {
            console_printf(sh->con, C_RED, 0, "su: пользователь %s не найден\n", argv[1]);
        } else if (user_is_root()) {
            user_login(argv[1], msg, sizeof(msg));
            sh->cwd = fs_resolve(fs_root(), user_current()->home);
            console_puts(sh->con, msg, C_GREEN, 0);
        } else {
            secret_begin(sh, 1, argv[1], false, NULL);
        }
    } else if (strcmp(cmd, "exit") == 0) {
        if (user_elevated()) {
            user_drop_elevation();
            console_puts(sh->con, "Права root сняты.\n", C_GREEN, 0);
        } else if (strcmp(user_current()->name, "user") != 0) {
            char msg[128];
            user_login("user", msg, sizeof(msg));
            sh->cwd = fs_resolve(fs_root(), user_current()->home);
            console_puts(sh->con, msg, C_GREEN, 0);
        } else {
            console_puts(sh->con, "Нет активной сессии для выхода.\n", C_DIM, 0);
        }
    } else if (strcmp(cmd, "cuda") == 0 || strcmp(cmd, "sudo") == 0) {
        char command[512];
        command[0] = 0;
        int pos = 0;
        for (int i = 1; i < argc; i++) {
            int n = strlen(argv[i]);
            if (pos + n + 2 >= (int)sizeof(command))
                break;
            if (pos) command[pos++] = ' ';
            strcpy(command + pos, argv[i]);
            pos += n;
        }
        command[pos] = 0;
        if (user_is_root()) {
            if (pos) {
                execute(sh, command);
            } else {
                console_puts(sh->con, "Вы уже суперпользователь.\n", C_DIM, 0);
            }
        } else {
            secret_begin(sh, 7, NULL, false, command);
        }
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
    if (sh->secret_mode) {
        if (ev->ctrl && (ev->ch == 'c' || ev->ch == 'C')) {
            console_puts(sh->con, "^C\n", C_RED, 0);
            secret_clear(sh);
            shell_prompt(sh);
            return;
        }
        if (ev->code == '\n') {
            console_newline(sh->con);
            secret_finish(sh);
            return;
        }
        if (ev->code == '\b') {
            if (sh->secret_len > 0) {
                sh->secret_len--;
                while (sh->secret_len > 0 &&
                       ((uint8_t)sh->secret_buf[sh->secret_len] & 0xC0) == 0x80)
                    sh->secret_len--;
                sh->secret_buf[sh->secret_len] = 0;
            }
            if (sh->len > 0) {
                sh->len--;
                sh->pos = sh->len;
            }
            redraw_line(sh);
            return;
        }
        if (ev->ch >= 32 && ev->ch < 0x10000) {
            char u[8];
            int n = utf8_encode(ev->ch, u);
            if (sh->secret_len + n < (int)sizeof(sh->secret_buf) - 1) {
                memcpy(sh->secret_buf + sh->secret_len, u, (size_t)n);
                sh->secret_len += n;
                sh->secret_buf[sh->secret_len] = 0;
            }
            for (int i = 0; i < n && sh->len < 255; i++)
                sh->line[sh->len++] = '*';
            sh->pos = sh->len;
            redraw_line(sh);
        }
        return;
    }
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

    if (ev->code == 9) {          /* Tab — complete command name */
        shell_complete(sh);
        return;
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
