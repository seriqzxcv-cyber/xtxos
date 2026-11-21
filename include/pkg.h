#ifndef XTX_PKG_H
#define XTX_PKG_H

#include "types.h"

typedef struct package {
    const char *name;
    const char *version;
    const char *summary;
    uint32_t size_kb;
    int app;                 /* APP_* that becomes available, or -1 */
    const char *dep;         /* dependency name, or NULL */
    bool installed;
} package_t;

void pkg_init(void);
int pkg_count(void);
package_t *pkg_at(int index);
package_t *pkg_find(const char *name);
bool pkg_install(const char *name, char *msg, size_t msg_size);
bool pkg_remove(const char *name, char *msg, size_t msg_size);
bool pkg_app_installed(int app);

int pip_count(void);
const char *pip_name(int index);
const char *pip_version(int index);
bool pip_installed(int index);
bool pip_install(const char *name, char *msg, size_t msg_size);
bool pip_remove(const char *name, char *msg, size_t msg_size);

#endif
