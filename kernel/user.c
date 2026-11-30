#include "user.h"
#include "fs.h"
#include "string.h"
#include "heap.h"
#include "pit.h"

static user_t g_users[USER_MAX];
static int g_user_count;
static int g_current;
static bool g_elevated;
static uint32_t g_elevated_until;

#define ELEVATE_MS 120000u

static uint32_t hash_password(const char *name, const char *password)
{
    uint32_t h = 2166136261u;
    const char *s = name;
    for (; *s; s++)
        h = (h ^ (uint8_t)*s) * 16777619u;
    h = (h ^ ':') * 16777619u;
    for (; *password; password++)
        h = (h ^ (uint8_t)*password) * 16777619u;
    return h;
}

static void hash_string(uint32_t h, char *out, size_t size)
{
    ksnprintf(out, size, "%08x", h);
}

static uint32_t parse_hex(const char *s)
{
    uint32_t v = 0;
    while (*s) {
        char c = *s++;
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static bool valid_name(const char *name)
{
    if (!name || !*name || strlen(name) >= USER_NAME_MAX)
        return false;
    for (const char *s = name; *s; s++) {
        char c = *s;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    }
    return true;
}

static user_t *blank(void)
{
    if (g_user_count >= USER_MAX)
        return NULL;
    user_t *u = &g_users[g_user_count++];
    memset(u, 0, sizeof(*u));
    return u;
}

static void install_defaults(void)
{
    g_user_count = 0;
    user_t *root = blank();
    strcpy(root->name, "root");
    root->uid = root->gid = 0;
    strcpy(root->home, "/root");
    root->superuser = true;
    root->pass_hash = hash_password("root", "root");

    user_t *u = blank();
    strcpy(u->name, "user");
    u->uid = u->gid = 1000;
    strcpy(u->home, "/home/user");
    u->pass_hash = hash_password("user", "user");

    fs_mkdir_p("/root");
    user_save();
}

static int parse_line(char *line, char **fields, int max)
{
    int n = 0;
    char *p = line;
    while (n < max) {
        fields[n++] = p;
        char *c = strchr(p, ':');
        if (!c)
            break;
        *c = 0;
        p = c + 1;
    }
    return n;
}

void user_init(void)
{
    g_current = 0;
    g_elevated = false;
    g_elevated_until = 0;

    fs_node_t *db = fs_resolve(fs_root(), "/etc/passwd");
    if (!db || !db->content || !strstr(db->content, "root:")) {
        install_defaults();
        user_login_default();
        return;
    }

    char buf[1024];
    strncpy(buf, db->content, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    char *line = buf;
    while (*line && g_user_count < USER_MAX) {
        char *e = strchr(line, '\n');
        if (e)
            *e = 0;
        char *f[6];
        int n = parse_line(line, f, 6);
        if (n >= 5 && valid_name(f[0])) {
            user_t *u = blank();
            if (u) {
                strncpy(u->name, f[0], USER_NAME_MAX - 1);
                u->uid = (uint32_t)atoi(f[1]);
                u->gid = (uint32_t)atoi(f[2]);
                strncpy(u->home, f[3], USER_HOME_MAX - 1);
                u->superuser = strcmp(f[4], "1") == 0;
            }
        }
        if (!e)
            break;
        line = e + 1;
    }

    fs_node_t *shadow = fs_resolve(fs_root(), "/etc/shadow");
    if (shadow && shadow->content) {
        char sb[1024];
        strncpy(sb, shadow->content, sizeof(sb) - 1);
        sb[sizeof(sb) - 1] = 0;
        char *sl = sb;
        while (*sl) {
            char *e = strchr(sl, '\n');
            if (e)
                *e = 0;
            char *f[2];
            int n = parse_line(sl, f, 2);
            if (n >= 2) {
                user_t *u = user_find(f[0]);
                if (u)
                    u->pass_hash = parse_hex(f[1]);
            }
            if (!e)
                break;
            sl = e + 1;
        }
    }
    if (g_user_count == 0)
        install_defaults();

    user_login_default();
}

void user_save(void)
{
    char pw[1024], sh[1024];
    pw[0] = sh[0] = 0;
    int pn = 0, sn = 0;
    for (int i = 0; i < g_user_count; i++) {
        user_t *u = &g_users[i];
        pn += ksnprintf(pw + pn, sizeof(pw) - (size_t)pn,
                        "%s:%u:%u:%s:%d\n", u->name, u->uid, u->gid,
                        u->home, u->superuser ? 1 : 0);
        char h[16];
        hash_string(u->pass_hash, h, sizeof(h));
        sn += ksnprintf(sh + sn, sizeof(sh) - (size_t)sn,
                        "%s:%s\n", u->name, h);
    }
    fs_write_file("/etc/passwd", pw);
    fs_write_file("/etc/shadow", sh);
    fs_node_t *p = fs_resolve(fs_root(), "/etc/passwd");
    fs_node_t *s = fs_resolve(fs_root(), "/etc/shadow");
    fs_chown(p, 0, 0644);
    fs_chown(s, 0, 0600);
}

int user_count(void) { return g_user_count; }

user_t *user_at(int index)
{
    return (index >= 0 && index < g_user_count) ? &g_users[index] : NULL;
}

user_t *user_find(const char *name)
{
    for (int i = 0; i < g_user_count; i++)
        if (strcmp(g_users[i].name, name) == 0)
            return &g_users[i];
    return NULL;
}

user_t *user_current(void)
{
    return &g_users[g_current];
}

uint32_t user_current_uid(void)
{
    return g_users[g_current].uid;
}

bool user_is_root(void)
{
    if (g_users[g_current].superuser)
        return true;
    if (!g_elevated)
        return false;
    if (pit_uptime_ms() > g_elevated_until) {
        g_elevated = false;
        return false;
    }
    return g_users[g_current].uid != 0 ? true : false;
}

bool user_elevated(void)
{
    return user_is_root() && !g_users[g_current].superuser;
}

void user_elevate(void)
{
    g_elevated = true;
    g_elevated_until = pit_uptime_ms() + ELEVATE_MS;
}

void user_drop_elevation(void)
{
    g_elevated = false;
    g_elevated_until = 0;
}

void user_touch_elevation(void)
{
    if (g_elevated)
        g_elevated_until = pit_uptime_ms() + ELEVATE_MS;
}

bool user_check_password(user_t *u, const char *password)
{
    if (!u || !password || !*password)
        return false;
    return u->pass_hash == hash_password(u->name, password);
}

bool user_add(const char *name, const char *password, bool superuser,
              char *msg, size_t cap)
{
    if (!valid_name(name)) {
        ksnprintf(msg, cap, "Некорректное имя пользователя: %s\n", name);
        return false;
    }
    if (user_find(name)) {
        ksnprintf(msg, cap, "Пользователь %s уже существует.\n", name);
        return false;
    }
    if (!password || !*password) {
        ksnprintf(msg, cap, "Пароль не может быть пустым.\n");
        return false;
    }
    user_t *u = blank();
    if (!u) {
        ksnprintf(msg, cap, "Достигнут лимит пользователей (%d).\n", USER_MAX);
        return false;
    }
    memset(u, 0, sizeof(*u));
    strcpy(u->name, name);
    u->superuser = superuser;
    if (superuser) {
        u->uid = u->gid = 0;
    } else {
        uint32_t uid = 1000;
        for (;;) {
            bool used = false;
            for (int i = 0; i < g_user_count; i++)
                if (g_users[i].uid == uid)
                    used = true;
            if (!used)
                break;
            uid++;
        }
        u->uid = u->gid = uid;
    }
    if (superuser)
        ksnprintf(u->home, sizeof(u->home), "/root/%s", name);
    else
        ksnprintf(u->home, sizeof(u->home), "/home/%s", name);
    u->pass_hash = hash_password(name, password);
    fs_mkdir_p(u->home);
    fs_node_t *home = fs_resolve(fs_root(), u->home);
    fs_chown(home, u->uid, 0700);
    user_save();
    ksnprintf(msg, cap, "Пользователь %s создан (uid %u, %s).\n",
              name, u->uid, superuser ? "суперпользователь" : "обычный");
    return true;
}

bool user_del(const char *name, char *msg, size_t cap)
{
    user_t *u = user_find(name);
    if (!u) {
        ksnprintf(msg, cap, "Пользователь %s не найден.\n", name);
        return false;
    }
    if (u->uid == 0) {
        ksnprintf(msg, cap, "Нельзя удалить суперпользователя %s.\n", name);
        return false;
    }
    if (u == user_current()) {
        ksnprintf(msg, cap, "Нельзя удалить текущего пользователя.\n");
        return false;
    }
    int idx = (int)(u - g_users);
    for (int i = idx; i < g_user_count - 1; i++)
        g_users[i] = g_users[i + 1];
    g_user_count--;
    if (g_current >= g_user_count)
        g_current = g_user_count - 1;
    user_save();
    ksnprintf(msg, cap, "Пользователь %s удалён.\n", name);
    return true;
}

bool user_set_password(user_t *u, const char *password)
{
    if (!u || !password || !*password)
        return false;
    u->pass_hash = hash_password(u->name, password);
    user_save();
    return true;
}

bool user_login(const char *name, char *msg, size_t cap)
{
    user_t *u = user_find(name);
    if (!u) {
        ksnprintf(msg, cap, "Пользователь %s не найден.\n", name);
        return false;
    }
    g_current = (int)(u - g_users);
    g_elevated = false;
    g_elevated_until = 0;
    ksnprintf(msg, cap, "Вошли как %s (uid %u).\n", u->name, u->uid);
    return true;
}

void user_login_default(void)
{
    user_t *u = user_find("user");
    g_current = u ? (int)(u - g_users) : 0;
    g_elevated = false;
    g_elevated_until = 0;
}
