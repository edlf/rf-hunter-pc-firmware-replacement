/* SPDX-License-Identifier: GPL-3.0-only */
/* What the bootloader and its installer share: where things are in the flash. */
#ifndef BOOT_H
#define BOOT_H

#include "../src/registers.h"

#include <stdint.h>

typedef const __code uint8_t* code_ptr;
#define CODE(address) (*(code_ptr)(address))
#define CODE16(address) (CODE(address) | (uint16_t)CODE((address) + 1) << 8)

/* flash */
#define BOOT 0x0200        /* the bootloader's code; below it: a jump here, interrupt vectors, and tables */
#define BOOT_SUM 0x09FE    /* check() of everything before; build_bootloader.py writes it */
#define APP 0x0A00         /* the firmware */
#define SAVED 0x7C00       /* the firmware changes this page itself (mode.c), so it isn't checked */
#define RECORD 0x7FF0      /* check() of the firmware, 2 bytes; written by FINISH */
#define RECORD_MARK 0x7FF2 /* RECORD_IS_THERE. Not there: written by the official bootloader */
#define TRIES 0x7FF4       /* 5 bytes: one is cleared at each start that isn't confirmed */
#define TRIES_END 0x7FF9
#define CONFIRMED 0x7FF9 /* the firmware clears this when a host uses it */
#define CONFIRMS 0x7FFA  /* WILL_CONFIRM: the firmware does that. Without it, nothing is counted */
#define APP_SUM 0x7FFE   /* sum of the first 256 bytes of the firmware, as in the official bootloader */
#define FLASH_END 0x8000
#define PAGE_SIZE 512
enum { RECORD_IS_THERE = 0xC3, WILL_CONFIRM = 0x5A };

#endif
