#ifndef XTX_USER_H
#define XTX_USER_H

#include "types.h"

#define USER_MAX 8
#define USER_NAME_MAX 24
#define USER_HOME_MAX 96

typedef struct user {
    char name[USER_NAME_MAX];
    uint32_t uid;
    uint32_t gid;
    char home[USER_HOME_MAX];
    bool superuser;
    uint32_t pass_hash;
} user_t;

void user_init(void);
int user_count(void);
user_t *user_at(int index);
user_t *user_find(const char *name);
user_t *user_current(void);
uint32_t user_current_uid(void);

bool user_is_root(void);            /* superuser account or elevated session */
bool user_elevated(void);
void user_elevate(void);
void user_drop_elevation(void);
void user_touch_elevation(void);    /* refresh the sudo-style timestamp */

bool user_check_password(user_t *u, const char *password);
bool user_add(const char *name, const char *password, bool superuser,
              char *msg, size_t msg_size);
bool user_del(const char *name, char *msg, size_t msg_size);
bool user_set_password(user_t *u, const char *password);
bool user_login(const char *name, char *msg, size_t msg_size);
void user_login_default(void);
void user_save(void);

#endif
