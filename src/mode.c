/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB mode: which device the dongle is. Buttons held for a second change it, and it is saved in the flash.
 * Also the start of USB, and the LED. */
#include "hunter106.h"

static __sbit __at(0x97) PIN_LED; /* page 0 */
static __sfr  __at(0xAA) SFR_AA;  /* page 0, use not known */
static __sfr  __at(0xB0) SFR_B0;

/* in rounds */
enum { LED_OFF_AFTER = 8000 /* about a minute */, UNPLUGGED_FOR = 40, HELD = 126 /* 1 second */ };

/* On while a controller is connected, else blinking, and off after a while. */
void led_update(void) {
  SFR_PAGE = 0;
  PIN_LED = 0;
  if (g_link & LINK_CONNECTED) {
    b_led_off = 0;
    g_led_rounds = 0;
    PIN_LED = 1;
    return;
  }
  if (++g_led_rounds >= LED_OFF_AFTER) {
    b_led_off = 1;
  }
  if (!b_led_off && (g_tick & ((g_link & LINK_LOST) ? 0x08 : 0x20))) {
    PIN_LED = 1;
  }
}

/* ---- writing flash ---- */

/* All of these need interrupts off, and leave register page 0 on. */
static void flash_finish(void) {
  while (!(FLASH_CMD & FLASH_DONE));
  FLASH_CMD &= (uint8_t)~FLASH_DONE;
  SFR_PAGE = 0;
}

/* Can only change 1 bits to 0. */
static void flash_write(uint16_t address, uint8_t value) {
  SFR_PAGE = 1;
  FLASH_HI = address >> 8;
  FLASH_LO = (uint8_t)address;
  FLASH_DATA = value;
  FLASH_CMD = FLASH_WRITE_1;
  FLASH_CMD = FLASH_WRITE_2;
  flash_finish();
}

void flash_clear(uint16_t address) {
  flash_write(address, 0);
}

/* ---- the saved mode ---- */

/* A flash page that the firmware doesn't use. Each change of mode writes one more byte; the last one
 * counts. Only when the page is full is it erased, because flash wears out. Writing new firmware
 * erases it too. */
#define SAVED ((code_ptr)0x7C00)
#define SAVED_END ((code_ptr)0x7E00) /* the start-up checksum is in the next page */
enum { EMPTY = 0xFF };

static code_ptr first_empty(void) {
  code_ptr place = SAVED;

  while (place != SAVED_END && *place != EMPTY) {
    place++;
  }
  return place;
}

/* Xbox 360 if nothing is saved, or rubbish. */
static uint8_t saved_mode(void) {
  const code_ptr empty = first_empty();
  uint8_t        mode;

  if (empty == SAVED) {
    return MODE_X360;
  }
  mode = empty[-1];
  return mode < MODES ? mode : MODE_X360;
}

static void erase_saved(void) {
  SFR_PAGE = 1;
  FLASH_HI = (uint16_t)SAVED >> 8;
  FLASH_LO = 0;
  FLASH_CMD = FLASH_ERASE_1;
  FLASH_CMD = FLASH_ERASE_2;
  flash_finish();
}

static void save_mode(void) {
  code_ptr place = first_empty();

  INT_ON = 0;
  if (place == SAVED_END) {
    place = SAVED;
    erase_saved();
  }
  flash_write((uint16_t)place, g_mode);
  INT_ON = 1;
}

/* ---- changing it ---- */

/* The mode whose buttons are held: Home and one other button, and nothing else but the d-pad. MODES if
 * none. A and B as on the Hunter dongle for the original Xbox. */
static uint8_t mode_held(void) {
  const uint8_t face = g_buttons_face, other = g_buttons_other;

  if ((g_extra & EX_BUTTONS) != EX_GUIDE) {
    return MODES;
  }
  if (other == (BTN_GUIDE | BTN_START) && !face) {
    return MODE_XBOX;
  }
  if (other != BTN_GUIDE) {
    return MODES;
  }
  switch (face) {
    case BTN_A:
      return MODE_DINPUT;
    case BTN_B:
      return MODE_X360;
    case BTN_X:
      return MODE_PS3;
    case BTN_Y:
      return MODE_SWITCH;
    default:
      return MODES;
  }
}

/* Once per round. Acts once, when the buttons have been held for a second. */
void mode_buttons(void) {
  const uint8_t mode = mode_held();

  if (mode != g_held_mode) {
    g_held_mode = mode;
    g_held_time = 0;
  }
  if (mode == MODES || g_held_time == HELD) {
    return;
  }
  if (++g_held_time != HELD || mode == g_mode) { /* no reconnect if it is the mode already */
    return;
  }
  b_last_report = 0;
  g_rumble_big = g_rumble_small = 0;
  g_mode = mode;
  save_mode();
  g_unplug_time = 0;
  b_reconnect = 1;
}

/* After a change of mode: off the USB for a moment, so that the host looks again. */
void usb_replug(void) {
  if (!b_reconnect) {
    return;
  }
  SFR_PAGE = 1;
  if (g_unplug_time++ < UNPLUGGED_FOR) {
    USB_CTL &= (uint8_t)~USB_CONNECTED;
  } else {
    b_reconnect = 0;
    g_unplug_time = 0;
    USB_CTL |= USB_CONNECTED;
  }
  SFR_PAGE = 0;
}

void usb_start(void) {
  g_mode = saved_mode();
  SFR_PAGE = 0;
  SFR_AA = 3;
  SFR_B0 |= 0x10;
  SFR_PAGE = 1;
  USB_CTL = 0;
  USB_CTL = USB_ON | USB_CONNECTED;
  SFR_PAGE = 0;
}
