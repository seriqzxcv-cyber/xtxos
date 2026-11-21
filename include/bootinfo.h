#ifndef XTX_BOOTINFO_H
#define XTX_BOOTINFO_H

#include "types.h"

#define BOOTINFO_ADDR  0x4000
#define BOOTINFO_MAGIC 0x4F585458u /* 'XTXO' */

typedef struct boot_info {
    uint32_t magic;
    uint32_t fb_addr;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint32_t bpp;
    uint32_t vbe_mode;
    uint32_t kernel_sectors;
    uint32_t mem_kb;
    uint32_t e820_count;
    uint32_t e820_addr;
    uint32_t reserved[8];
} boot_info_t;

#endif
