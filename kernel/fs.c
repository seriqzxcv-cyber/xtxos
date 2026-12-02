#include "fs.h"
#include "string.h"
#include "heap.h"
#include "user.h"

#define FS_MAX_NODES 384

static void chown_tree(fs_node_t *n, uint32_t uid, uint16_t mode);

static fs_node_t g_nodes[FS_MAX_NODES];
static int g_node_count;
static fs_node_t *g_root;

static fs_node_t *alloc_node(void)
{
    if (g_node_count >= FS_MAX_NODES)
        return NULL;
    fs_node_t *n = &g_nodes[g_node_count++];
    memset(n, 0, sizeof(*n));
    return n;
}

static fs_node_t *make(fs_node_t *parent, const char *name, bool dir, const char *content)
{
    fs_node_t *n = alloc_node();
    if (!n)
        return NULL;
    strncpy(n->name, name, sizeof(n->name) - 1);
    n->dir = dir;
    n->parent = parent;
    n->content = content;
    n->size = content ? (uint32_t)strlen(content) : 0;
    n->uid = 0;
    n->mode = dir ? 0755 : 0644;
    if (parent) {
        if (!parent->first_child) {
            parent->first_child = n;
        } else {
            fs_node_t *it = parent->first_child;
            while (it->next)
                it = it->next;
            it->next = n;
        }
    }
    return n;
}

static fs_node_t *mkdir(fs_node_t *parent, const char *name)
{
    return make(parent, name, true, NULL);
}

static fs_node_t *file(fs_node_t *parent, const char *name, const char *content)
{
    return make(parent, name, false, content);
}

static fs_node_t *find(fs_node_t *dir, const char *name)
{
    for (fs_node_t *n = dir->first_child; n; n = n->next) {
        if (strcmp(n->name, name) == 0)
            return n;
    }
    return NULL;
}

void fs_init(void)
{
    g_node_count = 0;
    g_root = alloc_node();
    strcpy(g_root->name, "/");
    g_root->dir = true;
    g_root->parent = NULL;

    fs_node_t *home = mkdir(g_root, "home");
    fs_node_t *user = mkdir(home, "user");
    fs_node_t *docs = mkdir(user, "Документы");
    mkdir(user, "Картинки");
    mkdir(user, "Загрузки");
    fs_node_t *etc = mkdir(g_root, "etc");
    fs_node_t *system = mkdir(g_root, "system");
    mkdir(g_root, "tmp");
    mkdir(g_root, "opt");

    /* Unix-like tree: package files are installed below these roots. */
    fs_node_t *usr = mkdir(g_root, "usr");
    mkdir(usr, "bin");
    mkdir(usr, "lib");
    mkdir(usr, "include");
    mkdir(usr, "games");
    fs_node_t *share = mkdir(usr, "share");
    mkdir(share, "applications");
    mkdir(share, "doc");
    mkdir(share, "fonts");
    mkdir(share, "themes");
    mkdir(share, "wallpapers");

    fs_node_t *var = mkdir(g_root, "var");
    fs_node_t *varlib = mkdir(var, "lib");
    fs_node_t *pkgdir = mkdir(varlib, "pkg");
    mkdir(pkgdir, "lists");
    fs_node_t *varcache = mkdir(var, "cache");
    mkdir(varcache, "pkg");

    fs_node_t *etc_pkg = mkdir(etc, "pkg");
    (void)etc_pkg;

    file(docs, "Заметки.txt",
         "XTXOS — операционная система, написанная с нуля.\n"
         "Ядро: собственный загрузчик, VBE-графика, PS/2, PIT.\n"
         "Оболочка: консоль и графический рабочий стол.\n");
    file(docs, "Идеи.md",
         "# Идеи\n\n"
         "- Гибридный интерфейс macOS + Windows\n"
         "- Окна со скруглениями и тенями\n"
         "- Док с magnification\n"
         "- Светлая и тёмная темы\n");
    file(user, "readme.md",
         "# Добро пожаловать в XTXOS\n\n"
         "Это виртуальная файловая система демонстрационной ОС.\n"
         "Она живёт в памяти ядра и доступна из оболочки и приложения «Файлы».\n");
    file(user, ".profile", "# XTXOS user profile\nexport LANG=ru_RU.UTF-8\n");
    file(etc, "os-release",
         "NAME=\"XTXOS\"\nVERSION=\"0.4\"\nID=xtxos\n"
         "PRETTY_NAME=\"XTXOS 0.4\"\nHOME_URL=\"https://xtxos.local\"\n");
    file(etc, "hostname", "xtx-book\n");
    file(system, "version", "XTXOS 0.4\nbuild: custom kernel, no libc\n");
    file(system, "kernel.bin", "ELF32 raw kernel image\n");
    chown_tree(user, 1000, 0700);
    (void)find;
}

static void chown_tree(fs_node_t *n, uint32_t uid, uint16_t mode)
{
    if (!n)
        return;
    fs_chown(n, uid, n->dir ? mode : (uint16_t)(mode & 0600));
    for (fs_node_t *c = n->first_child; c; c = c->next)
        chown_tree(c, uid, mode);
}

fs_node_t *fs_root(void) { return g_root; }

fs_node_t *fs_find(fs_node_t *dir, const char *name)
{
    if (!dir || !dir->dir)
        return NULL;
    if (strcmp(name, ".") == 0)
        return dir;
    if (strcmp(name, "..") == 0)
        return dir->parent ? dir->parent : dir;
    for (fs_node_t *n = dir->first_child; n; n = n->next) {
        if (strcmp(n->name, name) == 0)
            return n;
    }
    return NULL;
}

fs_node_t *fs_resolve(fs_node_t *cwd, const char *path)
{
    if (!path || !*path)
        return cwd;
    if (strcmp(path, "~") == 0)
        path = "/home/user";

    fs_node_t *cur = cwd;
    if (path[0] == '/') {
        cur = g_root;
        while (*path == '/')
            path++;
    }

    char part[64];
    while (*path) {
        int n = 0;
        while (*path && *path != '/' && n < 63)
            part[n++] = *path++;
        part[n] = 0;
        while (*path == '/')
            path++;
        if (!n)
            continue;
        cur = fs_find(cur, part);
        if (!cur)
            return NULL;
    }
    return cur;
}

void fs_path(fs_node_t *node, char *buf, size_t size)
{
    if (!node || size == 0)
        return;
    const char *parts[32];
    int count = 0;
    for (fs_node_t *n = node; n && n->parent && count < 32; n = n->parent)
        parts[count++] = n->name;

    size_t pos = 0;
    buf[pos++] = '/';
    for (int i = count - 1; i >= 0 && pos < size - 1; i--) {
        const char *p = parts[i];
        while (*p && pos < size - 1)
            buf[pos++] = *p++;
        if (i > 0 && pos < size - 1)
            buf[pos++] = '/';
    }
    buf[pos] = 0;
}

int fs_count(fs_node_t *dir)
{
    int n = 0;
    for (fs_node_t *it = dir->first_child; it; it = it->next)
        n++;
    return n;
}

/* ---------------------------------------------------------------- */
/* mutations                                                         */
/* ---------------------------------------------------------------- */

static char *dup_string(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = kmalloc(n);
    if (!p)
        return NULL;
    memcpy(p, s, n);
    return p;
}

fs_node_t *fs_create(fs_node_t *parent, const char *name, bool dir,
                     const char *content)
{
    if (!parent || !parent->dir || !name || !*name)
        return NULL;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || strchr(name, '/'))
        return NULL;
    if (find(parent, name))
        return NULL;

    fs_node_t *n = alloc_node();
    if (!n)
        return NULL;
    strncpy(n->name, name, sizeof(n->name) - 1);
    n->dir = dir;
    n->parent = parent;
    if (content && !dir) {
        char *copy = dup_string(content);
        if (!copy)
            return NULL;
        n->content = copy;
        n->size = (uint32_t)strlen(copy);
    }

    if (!parent->first_child) {
        parent->first_child = n;
    } else {
        fs_node_t *it = parent->first_child;
        while (it->next)
            it = it->next;
        it->next = n;
    }
    return n;
}

bool fs_write(fs_node_t *node, const char *content)
{
    if (!node || node->dir || !content)
        return false;
    char *copy = dup_string(content);
    if (!copy)
        return false;
    node->content = copy;
    node->size = (uint32_t)strlen(copy);
    return true;
}

bool fs_remove(fs_node_t *node)
{
    if (!node || !node->parent)
        return false;
    if (node->dir && node->first_child)
        return false;

    fs_node_t **link = &node->parent->first_child;
    while (*link && *link != node)
        link = &(*link)->next;
    if (!*link)
        return false;
    *link = node->next;
    node->next = NULL;
    node->parent = NULL;
    return true;
}

/* ---------------------------------------------------------------- */
/* path helpers (installer)                                          */
/* ---------------------------------------------------------------- */

fs_node_t *fs_mkdir_p(const char *path)
{
    if (!path || path[0] != '/')
        return NULL;

    fs_node_t *cur = g_root;
    const char *p = path;
    while (*p == '/')
        p++;

    char part[64];
    while (*p) {
        int n = 0;
        while (*p && *p != '/' && n < 63)
            part[n++] = *p++;
        part[n] = 0;
        while (*p == '/')
            p++;
        if (!n)
            continue;

        fs_node_t *next = find(cur, part);
        if (next) {
            if (!next->dir)
                return NULL;
            cur = next;
        } else {
            next = mkdir(cur, part);
            if (!next)
                return NULL;
            cur = next;
        }
    }
    return cur;
}

/* Split an absolute path into the parent directory node and final name. */
static fs_node_t *path_parent(const char *path, char *name, size_t name_size)
{
    if (!path || path[0] != '/')
        return NULL;

    const char *last = NULL;
    for (const char *p = path; *p; p++)
        if (*p == '/')
            last = p;
    if (!last || !last[1])
        return NULL;

    strncpy(name, last + 1, name_size - 1);
    name[name_size - 1] = 0;
    if (last == path)
        return g_root;

    char dir[256];
    size_t n = (size_t)(last - path);
    if (n >= sizeof(dir))
        return NULL;
    memcpy(dir, path, n);
    dir[n] = 0;
    return fs_mkdir_p(dir);
}

fs_node_t *fs_write_file(const char *path, const char *content)
{
    char name[64];
    fs_node_t *parent = path_parent(path, name, sizeof(name));
    if (!parent || !parent->dir)
        return NULL;

    fs_node_t *n = find(parent, name);
    if (n) {
        if (n->dir)
            return NULL;
        if (!fs_write(n, content ? content : ""))
            return NULL;
        return n;
    }
    return fs_create(parent, name, false, content ? content : "");
}

bool fs_append(fs_node_t *node, const char *text)
{
    if (!node || node->dir || !text)
        return false;

    size_t old = node->content ? strlen(node->content) : 0;
    size_t add = strlen(text);
    char *buf = kmalloc(old + add + 1);
    if (!buf)
        return false;
    if (old)
        memcpy(buf, node->content, old);
    memcpy(buf + old, text, add + 1);
    node->content = buf;
    node->size = (uint32_t)(old + add);
    return true;
}

void fs_chown(fs_node_t *node, uint32_t uid, uint16_t mode)
{
    if (!node)
        return;
    node->uid = uid;
    node->mode = mode;
}

bool fs_can_read(fs_node_t *node)
{
    if (!node)
        return false;
    if (user_is_root())
        return true;
    if (node->uid == user_current_uid())
        return (node->mode & 0400) != 0;
    return (node->mode & 0004) != 0;
}

bool fs_can_write(fs_node_t *node)
{
    if (!node)
        return false;
    if (user_is_root())
        return true;
    if (node->uid == user_current_uid())
        return (node->mode & 0200) != 0;
    return (node->mode & 0002) != 0;
}
