#ifndef XTX_FS_H
#define XTX_FS_H

#include "types.h"

typedef struct fs_node {
    char name[64];
    bool dir;
    struct fs_node *parent;
    struct fs_node *first_child;
    struct fs_node *next;
    const char *content;
    uint32_t size;
} fs_node_t;

void fs_init(void);
fs_node_t *fs_root(void);
fs_node_t *fs_find(fs_node_t *dir, const char *name);
fs_node_t *fs_resolve(fs_node_t *cwd, const char *path);
void fs_path(fs_node_t *node, char *buf, size_t size);
int fs_count(fs_node_t *dir);

/* mutations (in-memory RAM filesystem) */
fs_node_t *fs_create(fs_node_t *parent, const char *name, bool dir,
                     const char *content);
bool fs_write(fs_node_t *node, const char *content);
bool fs_remove(fs_node_t *node);

/* path helpers used by the package manager and install scripts */
fs_node_t *fs_mkdir_p(const char *path);
fs_node_t *fs_write_file(const char *path, const char *content);
bool fs_append(fs_node_t *node, const char *text);

#endif
