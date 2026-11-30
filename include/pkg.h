#ifndef XTX_PKG_H
#define XTX_PKG_H

#include "types.h"

#define PKG_MAX_PACKAGES 16
#define PKG_MAX_DEPS     4
#define PKG_MAX_FILES    8
#define PKG_MAX_CONFLICTS 2

typedef struct pkg_file {
    const char *path;
    const char *content;
} pkg_file_t;

typedef struct package {
    const char *name;
    const char *version;             /* candidate version in the repository */
    const char *repo;                /* "main", "extra" */
    const char *maintainer;
    const char *summary;
    const char *description;
    uint32_t size_kb;                /* installed size */
    uint32_t download_kb;            /* archive size */
    int app;                         /* APP_* unlocked by this package, or -1 */
    bool essential;                  /* cannot be removed */
    uint8_t dep_count;
    const char *deps[PKG_MAX_DEPS];  /* "name" or "name>=1.2" */
    uint8_t conflict_count;
    const char *conflicts[PKG_MAX_CONFLICTS];
    uint8_t file_count;
    pkg_file_t files[PKG_MAX_FILES];

    /* runtime state */
    bool installed;
    bool auto_installed;             /* pulled in as a dependency */
    bool held;                       /* pinned: not upgraded or removed */
    const char *installed_version;   /* may be older than version */
} package_t;

void pkg_init(void);

/* repository / query */
int pkg_count(void);
package_t *pkg_at(int index);
package_t *pkg_find(const char *name);
bool pkg_app_installed(int app);
int pkg_installed_count(void);
int pkg_upgradable_count(void);
int pkg_held_count(void);
bool pkg_upgradable(package_t *p);
uint32_t pkg_checksum(package_t *p);
int pkg_total_installed_kb(void);

/* transactions (apt-like) */
bool pkg_install(const char *name, char *msg, size_t msg_size);
bool pkg_install_many(const char **names, int count, char *msg, size_t msg_size);
bool pkg_remove(const char *name, char *msg, size_t msg_size);
bool pkg_remove_many(const char **names, int count, char *msg, size_t msg_size);
bool pkg_upgrade(char *msg, size_t msg_size);
bool pkg_upgrade_dry_run(char *msg, size_t msg_size);
bool pkg_autoremove(char *msg, size_t msg_size);
bool pkg_update_repos(char *msg, size_t msg_size);
bool pkg_download(const char *name, char *msg, size_t msg_size);
bool pkg_reinstall(const char *name, char *msg, size_t msg_size);
bool pkg_hold(const char *name, bool hold, char *msg, size_t msg_size);
bool pkg_cache_list(char *msg, size_t msg_size);
bool pkg_verify(const char *name, char *msg, size_t msg_size);
bool pkg_fix(char *msg, size_t msg_size);

/* reverse dependencies for `pkg rdepends` and the GUI */
int pkg_reverse_dep_count(package_t *p, bool installed_only);
package_t *pkg_reverse_dep(package_t *p, int index, bool installed_only);

/* pip: still an imitation, kept for the README demo */
int pip_count(void);
const char *pip_name(int index);
const char *pip_version(int index);
bool pip_installed(int index);
bool pip_install(const char *name, char *msg, size_t msg_size);
bool pip_remove(const char *name, char *msg, size_t msg_size);

#endif
