/* SPDX-License-Identifier: GPL-3.0-only */
/* The registers of the microcontroller, for the firmware and the bootloader. Those of USB endpoint 0
 * are in usb_endpoint0.h, and the pins are where they are used.
 *
 * There is no data sheet for this chip. The names say what the official firmware uses a register for;
 * start.c and the bootloader also write many that nobody has a name for: those are R and the address. */
#ifndef REGISTERS_H
#define REGISTERS_H

#include <stdint.h>

/* Most registers are on one of two pages. */
static __sbit __at(0xD1) SFR_PAGE;   /* the page: 0 or 1 */
static __sbit __at(0xAF) INT_ON;     /* all interrupts; page 0 */
static __sfr  __at(0xA8) INT_ENABLE; /* the byte that INT_ON is in */

/* ---- everything from here on: page 1 ---- */

static __sfr __at(0x85) WATCHDOG;  /* probably; 0 is written while waiting */
static __sfr __at(0x84) RESET_CTL; /* these two: a watchdog that restarts the chip */
static __sfr __at(0x86) RESET_TIME;

/* ---- USB ---- */
static __sfr __at(0x80) USB_CTL;
enum {
  USB_CONNECTED = 0x01, /* write 0: off the bus */
  USB_ON = 0x0C,        /* unknown; always written with USB_CONNECTED */
  USB_RESUME = 0x20,    /* these three: it happened; write 0 to clear */
  USB_SUSPEND = 0x40,
  USB_RESET = 0x80
};
static __sfr __at(0x90) EP1_CTL; /* endpoint 1: to the host */
static __sfr __at(0x91) EP1_LEN;
static __sfr __at(0x98) EP2_CTL; /* endpoint 2: from the host in the firmware, to it in the bootloader */
static __sfr __at(0x99) EP2_LEN;
enum {
  EP_WAITING = 0x01, /* to the host. Write: send; read: the host hasn't read it yet */
  EP_ARRIVED = 0x80, /* from the host */
  EP_HALT_IN = 0x10, /* stopped by the host */
  EP_HALT_OUT = 0x20
};

/* ---- timers ---- */
static __sfr __at(0xE1) ROUND_TIMER; /* start.c sets it up; it runs out every 8 ms */
static __sfr __at(0xF1) TIMER_CTL;   /* the other one, for radio.c */
static __sfr __at(0xF2) TIMER_COUNT_A;
static __sfr __at(0xF3) TIMER_COUNT_B;
static __sfr __at(0xF4) TIMER_LIMIT_LO;
static __sfr __at(0xF5) TIMER_LIMIT_HI;
enum { TIMER_STOP = 0x70, TIMER_RUN = 0x71, TIMER_DONE = 0x80 };

/* ---- flash ----
 * A command is two values, one after the other. */
static __sfr __at(0xDF) FLASH_HI; /* address */
static __sfr __at(0xDE) FLASH_LO;
static __sfr __at(0xDD) FLASH_DATA;
static __sfr __at(0xDC) FLASH_CMD;
enum {
  FLASH_WRITE_1 = 0x5D,
  FLASH_WRITE_2 = 0x74,
  FLASH_ERASE_1 = 0x77, /* the whole page of 512 bytes */
  FLASH_ERASE_2 = 0x3B,
  FLASH_READ_1 = 0x74,
  FLASH_READ_2 = 0x16,
  FLASH_DONE = 0x80
};

#endif
