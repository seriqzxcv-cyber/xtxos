#ifndef XTX_SHELL_H
#define XTX_SHELL_H

#include "console.h"
#include "keyboard.h"
#include "bootinfo.h"
#include "fs.h"

typedef struct shell {
    console_t *con;
    fs_node_t *cwd;
    uint32_t line[256];
    int len, pos;
    uint32_t hist[24][256];
    int hist_len[24];
    int hist_count;
    int hist_view;
    int prompt_cols, prompt_row;
    bool request_gui;
    boot_info_t *boot;
    bool gui_request;

    /* interactive password prompts (sudo-style cuda, su, useradd, passwd) */
    int secret_mode;             /* 0 — нет, 1..7 — см. shell.c */
    char secret_name[24];
    char secret_buf[64];
    char secret_first[64];
    int secret_len;
    bool secret_root;
    char secret_command[512];
} shell_t;

void shell_init(shell_t *sh, console_t *con, boot_info_t *boot);
void shell_prompt(shell_t *sh);
void shell_key(shell_t *sh, key_event_t *ev);

#endif
