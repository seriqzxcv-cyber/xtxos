#include "pkg.h"
#include "ui.h"
#include "string.h"

static package_t g_packages[] = {
    { "firefox", "128.0", "Демо-браузер с локальными страницами (не Mozilla)", 45000,
      APP_BROWSER, "python", false },
    { "python", "3.12.4", "Учебная имитация Python-рантайма для pip", 120000, -1, NULL, true },
    { "xtx-sdk", "0.2", "Заголовки, примеры и инструменты сборки приложений", 8000, -1, NULL, false },
    { "fonts-extra", "1.0", "Дополнительные пиксельные шрифты и иконки", 2400, -1, NULL, false },
};
#define PKG_COUNT ((int)(sizeof(g_packages) / sizeof(g_packages[0])))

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

void pkg_init(void)
{
    for (int i = 0; i < PKG_COUNT; i++)
        g_packages[i].installed = (strcmp(g_packages[i].name, "python") == 0);
    for (int i = 0; i < PIP_COUNT; i++)
        g_pip[i].installed = false;
}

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

/* Install the whole dependency chain.  Returns how many packages were
 * pulled in; each one gets a line in the installation log. */
static int install_deps(package_t *p, char *msg, size_t cap, int depth)
{
    if (!p->dep || depth > 8)
        return 0;
    package_t *d = pkg_find(p->dep);
    if (!d || d->installed)
        return 0;
    int n = install_deps(d, msg, cap, depth + 1);
    d->installed = true;
    msg_append(msg, cap, "  + %s %s (зависимость)\n", d->name, d->version);
    return n + 1;
}

bool pkg_install(const char *name, char *msg, size_t msg_size)
{
    package_t *p = pkg_find(name);
    if (!p) {
        ksnprintf(msg, msg_size, "pkg: пакет «%s» не найден\n", name);
        return false;
    }
    if (p->installed) {
        ksnprintf(msg, msg_size, "%s уже установлен (%s)\n", p->name, p->version);
        return true;
    }
    if (!msg || msg_size < 8)
        return false;

    msg[0] = 0;
    msg_append(msg, msg_size, "Установка %s %s …\n", p->name, p->version);
    msg_append(msg, msg_size, "  разрешение зависимостей\n");
    install_deps(p, msg, msg_size, 0);
    msg_append(msg, msg_size, "  загрузка %u КБ из локального репозитория\n", p->size_kb);
    msg_append(msg, msg_size, "  распаковка и установка\n");
    if (p->app >= 0)
        msg_append(msg, msg_size, "  регистрация приложения: %s\n", ui_app_name(p->app));
    p->installed = true;
    msg_append(msg, msg_size, "Готово. %s %s установлен.\n", p->name, p->version);
    return true;
}

bool pkg_remove(const char *name, char *msg, size_t msg_size)
{
    package_t *p = pkg_find(name);
    if (!p) {
        ksnprintf(msg, msg_size, "pkg: пакет «%s» не найден\n", name);
        return false;
    }
    if (!p->installed) {
        ksnprintf(msg, msg_size, "%s не установлен\n", p->name);
        return false;
    }
    /* refuse to break packages that still depend on this one */
    for (int i = 0; i < PKG_COUNT; i++) {
        package_t *r = &g_packages[i];
        if (r->installed && r->dep && strcmp(r->dep, p->name) == 0) {
            ksnprintf(msg, msg_size, "нельзя удалить %s: от него зависит %s\n",
                      p->name, r->name);
            return false;
        }
    }
    if (strcmp(p->name, "python") == 0) {
        ksnprintf(msg, msg_size, "python нельзя удалить: от него зависит pip\n");
        return false;
    }
    p->installed = false;
    ksnprintf(msg, msg_size, "Пакет %s удалён\n", p->name);
    return true;
}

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
        ksnprintf(msg, msg_size, "pip: Python не установлен. Сначала: pkg install python\n");
        return false;
    }
    pip_pkg_t *p = NULL;
    for (int i = 0; i < PIP_COUNT; i++)
        if (strcmp(g_pip[i].name, name) == 0)
            p = &g_pip[i];
    if (!p) {
        ksnprintf(msg, msg_size, "pip: пакет «%s» не найден в локальном индексе\n", name);
        return false;
    }
    if (p->installed) {
        ksnprintf(msg, msg_size, "Requirement already satisfied: %s==%s\n", p->name, p->version);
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
                ksnprintf(msg, msg_size, "WARNING: Skipping %s as it is not installed.\n", name);
                return false;
            }
            g_pip[i].installed = false;
            ksnprintf(msg, msg_size, "Successfully uninstalled %s-%s\n", name, g_pip[i].version);
            return true;
        }
    }
    ksnprintf(msg, msg_size, "pip: «%s» не установлен\n", name);
    return false;
}
