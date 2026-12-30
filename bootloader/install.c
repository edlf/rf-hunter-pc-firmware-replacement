/* SPDX-License-Identifier: GPL-3.0-only */
/* Replaces the bootloader of the Hunter PC dongle. It runs in the place of the firmware, started by the old
 * bootloader. Afterwards the dongle is in update mode with the new one.
 *
 * Unplugging it meanwhile is survivable at every step, because the dongle then starts this again:
 *   pages 0x0200, 0x0400, 0x0800  the old start code doesn't need them. It is in page 0x0000, and one function
 *                                 of it in 0x0600
 *   page 0x0000                   empty flash is FF, which the 8051 executes as "mov r7,a". So with this page
 *                                 empty it runs on into 0x0200, the new start code. The jump there is written
 *                                 as 00 (nop) at address 1, then the opcode at address 0: right after each byte
 *   page 0x0600                   the new start code sees that the bootloader isn't complete, and starts this
 * What remains is a power cut within the erasing or writing of a byte itself: nobody knows what is read then. */
#include "boot.h"

extern const __code uint8_t k_new[APP]; /* made by build_bootloader.py */

#define OLD 0x5000                                                      /* copy of the old bootloader */
#define STARTED 0x7D00                                                  /* not FF: the copy is complete, and we have begun to write */
#define UNDO 0x7D01                                                     /* not FF: it didn't work, put the old one back */
static const __code uint8_t k_order[] = {0x02, 0x04, 0x08, 0x00, 0x06}; /* pages, high byte */

// clang-format off
void entry(void) __naked
{
    __asm
        clr     _SFR_PAGE
        mov     _INT_ENABLE,#0
        mov     psw,#0
        mov     sp,#0xC0
        ljmp    _install
    __endasm;
}
// clang-format on

#include "flash.h"

/* The official bootloader: only this one is replaced. Bytes that the check program may have cleared count as FF. */
static uint8_t is_official(void) {
  uint16_t at = 0;
  uint8_t  sum = 0, sum_of_sums = 0; /* check() in boot.c */

  do {
    sum += at == TEST_1 || at == TEST_2 ? 0xFF : CODE(at);
    sum_of_sums += sum;
  } while (++at != APP);
  return ((uint16_t)sum_of_sums << 8 | sum) == OFFICIAL_CHECK;
}

static uint8_t same_page(uint16_t page, code_ptr wanted) {
  uint16_t i = 0;

  do {
    if (CODE(page + i) != wanted[page + i]) {
      return 0;
    }
  } while (++i != PAGE_SIZE);
  return 1;
}

static uint8_t empty(uint16_t page) {
  uint16_t i;

  for (i = 0; i != PAGE_SIZE; i++) {
    if (CODE(page + i) != 0xFF) {
      return 0;
    }
  }
  return 1;
}

/* Returns whether the page is right in the end. If it can't be erased, it stays as it was. */
static uint8_t write_page(uint16_t page, code_ptr wanted) {
  uint8_t  tries;
  uint16_t i;

  for (tries = 0; !same_page(page, wanted); tries++) {
    if (tries == 10) {
      return 0;
    }
    flash_erase(page);
    if (!empty(page)) {
      continue;
    }
    flash_write(page + 1, wanted[page + 1]);
    flash_write(page, wanted[page]);
    for (i = 2; i != PAGE_SIZE; i++) {
      if (wanted[page + i] != 0xFF) {
        flash_write(page + i, wanted[page + i]);
      }
    }
  }
  return 1;
}

/* The old bootloader, so that all this can be undone. */
static uint8_t keep_old(void) {
  uint16_t i;

  for (i = 0; i != APP; i++) {
    if (CODE(i) != 0xFF) {
      flash_write(OLD + i, CODE(i));
    }
  }
  for (i = 0; i != APP; i++) {
    if (CODE(i) != CODE(OLD + i)) {
      return 0;
    }
  }
  return 1;
}

void install(void) {
  uint8_t i;

  if (CODE(STARTED) == 0xFF && is_official() && keep_old()) {
    flash_write(STARTED, 0);
  }
  if (CODE(STARTED) != 0xFF && CODE(UNDO) == 0xFF) {
    for (i = 0; i != sizeof k_order; i++) {
      if (!write_page((uint16_t)k_order[i] << 8, k_new)) {
        flash_write(UNDO, 0); /* a page that the chip protects, or a broken one */
        break;
      }
    }
  }
  if (CODE(UNDO) != 0xFF) {
    for (i = sizeof k_order; i; i--) {
      write_page((uint16_t)k_order[i - 1] << 8, (code_ptr)OLD);
    }
  }

  /* Update mode: of the new bootloader, or of the old one if nothing was done or it was undone. */
  flash_write(APP_SUM, 0);
  flash_write(APP_SUM + 1, 0);
  restart();
}
