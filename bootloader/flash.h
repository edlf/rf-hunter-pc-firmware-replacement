/* SPDX-License-Identifier: GPL-3.0-only */
/* Writing flash, and restarting. Functions, so to be included after the entry function, which has to come first. */
#include "boot.h"

static void flash_wait(void) {
  while (!(FLASH_CMD & FLASH_DONE));
  FLASH_CMD &= (uint8_t)~FLASH_DONE;
}

/* These two leave register page 1 on. */
static void flash_erase(uint16_t address) {
  SFR_PAGE = 1;
  FLASH_HI = address >> 8;
  FLASH_LO = 0;
  FLASH_CMD = FLASH_ERASE_1;
  FLASH_CMD = FLASH_ERASE_2;
  flash_wait();
}

/* Twice, as the official bootloader does. Can only clear bits. Returns whether the byte is right now. */
static uint8_t flash_write(uint16_t address, uint8_t value) {
  uint8_t i;

  SFR_PAGE = 1;
  for (i = 2; i; i--) {
    FLASH_HI = address >> 8;
    FLASH_LO = (uint8_t)address;
    FLASH_DATA = value;
    FLASH_CMD = FLASH_WRITE_1;
    FLASH_CMD = FLASH_WRITE_2;
    flash_wait();
  }
  return CODE(address) == value;
}

/* The watchdog restarts the chip. */
static void restart(void) {
  SFR_PAGE = 1;
  WATCHDOG = 0xFA;
  RESET_TIME = 0x07;
  RESET_CTL = 0x01;
  RESET_CTL = 0x09;
  WATCHDOG = 0x00;
  for (;;);
}
