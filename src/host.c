/* SPDX-License-Identifier: GPL-3.0-only */
/* What the PC or console sends: rumble and Switch commands. */
#include "hunter106.h"

enum { RUMBLE_ROUNDS = 50 }; /* the Switch's rumble stops after this, 0.4 seconds */

/* About 1 ms on the real chip. */
static void wait_1ms(void) {
  uint16_t passes = 1900;

  SFR_PAGE = 1;
  WATCHDOG = 0;
  SFR_PAGE = 0;
  do {
    __asm__("nop\n nop\n nop\n nop");
  } while (--passes);
}

/* One motor of the Switch's rumble data (4 bytes): 0 = off. The first five are ways to say "off". */
static uint8_t switch_motor(const __xdata uint8_t* data) {
  const uint8_t high_freq = data[0], low_freq = data[2], low_strength = data[3]; /* a high and a low frequency */
  uint8_t       strength;

  if (high_freq == 0 && data[1] == 1 && low_freq == 0x40 && low_strength == 0x40) {
    return 0;
  }
  if (low_strength == 0x80 && (high_freq == 0x80 || high_freq == 0x81 || (high_freq & 0xF0) == 0x70)) {
    return 0;
  }
  if (low_freq != 0x40 && low_strength == 0x40) {
    return 0;
  }
  strength = data[1] & 0xFE;
  if (!strength) {
    strength = (low_strength & 0x3F) << 1;
  }
  return strength;
}

/* the console's commands */
enum {
  CMD_PAIR = 0x01,
  CMD_INFO,
  CMD_REPORT_TYPE,
  CMD_BUTTON_TIMES,
  CMD_SHIPPING = 0x08,
  CMD_READ_FLASH = 0x10,
  CMD_WRITE_FLASH,
  CMD_NFC_SETUP = 0x21,
  CMD_NFC_STATE,
  CMD_LIGHTS = 0x30,
  CMD_MOTION = 0x40,
  CMD_RUMBLE = 0x48
};

/* SW_OUT_COMMAND. g_sw_cmd = the answer to give. */
static void switch_subcommand(void) {
  const uint8_t command = g_message.sw.command;
  uint8_t       answer = 0, i, count, step, value;

  switch (command) {
    case CMD_INFO:
      answer = SW_INFO;
      break;
    case CMD_SHIPPING:
      answer = SW_SHIPPING;
      break;
    case CMD_REPORT_TYPE:
      answer = SW_REPORT_TYPE;
      break;
    case CMD_BUTTON_TIMES:
      answer = SW_BUTTON_TIMES;
      break;
    case CMD_READ_FLASH:
      answer = SW_READ_FLASH;
      g_flash_lo = g_message.sw.body.flash.address_lo;
      g_flash_hi = g_message.sw.body.flash.address_hi;
      g_flash_len = g_message.sw.body.flash.length;
      break;
    case CMD_RUMBLE:
      answer = SW_RUMBLE_ON;
      break;
    case CMD_MOTION:
      answer = SW_MOTION_ON;
      break;
    case CMD_LIGHTS:
      answer = SW_LIGHTS;
      break; /* not shown: the lights show the mode */
    case CMD_NFC_STATE:
      answer = SW_NFC_STATE;
      break;
    case CMD_NFC_SETUP:
      answer = SW_NFC_SETUP;
      break;
    case CMD_WRITE_FLASH:
      answer = SW_WRITE_FLASH;
      count = g_message.sw.body.flash.length;
      if (count > sizeof g_flash_written) {
        count = sizeof g_flash_written;
      }
      for (i = 0; i < count; i++) {
        g_flash_written[i] = g_message.sw.body.flash.data[i];
      }
      break;
    case CMD_PAIR:
      step = g_message.sw.body.pair.step;
      if (step == 2) {
        answer = SW_PAIR_2;
      } else if (step == 3) {
        answer = SW_PAIR_3;
      } else if (step == 1 || step == 4) { /* the console's address; 4: is it still the same? */
        answer = step == 1 ? SW_PAIR_1 : SW_PAIR_3;
        for (i = 0; i != 6; i++) {
          value = g_message.sw.body.pair.address[i];
          if (g_console_address[i] != value) {
            answer = SW_PAIR_1;
          }
          g_console_address[i] = value;
        }
      }
      break;
  }
  g_sw_cmd = answer;
  b_sw_command = answer != 0;
}

static void switch_output(void) {
  const uint8_t report = g_message.sw.id;

  if (report == SW_OUT_USB) {
    g_sw_usb_cmd = g_message.sw_usb.command;
    if (g_sw_usb_cmd == SW_USB_HANDSHAKE) {
      b_sw_usb_reply = 1;
    }
  } else if (report == SW_OUT_COMMAND) {
    switch_subcommand();
  } else if (report == SW_OUT_RUMBLE) { /* only on or off */
    g_rumble_big = switch_motor(g_message.sw.rumble_big) ? 0xFF : 0;
    g_rumble_small = switch_motor(g_message.sw.rumble_small) ? 0xFF : 0;
    if (g_rumble_big | g_rumble_small) {
      g_rumble_time = RUMBLE_ROUNDS;
    }
  }
}

void host_poll(void) {
  SFR_PAGE = 1;
  if (!(EP2_CTL & EP_ARRIVED)) {
    SFR_PAGE = 0;
    return;
  }
  EP2_CTL &= (uint8_t)~EP_ARRIVED;

  if (g_mode == MODE_X360) {
    if (g_message.x360.id == 0 && g_message.x360.length == X360_RUMBLE_LEN) {
      g_rumble_big = g_message.x360.big;
      g_rumble_small = SMALL_MOTOR_ON(g_message.x360.small);
    }
  } else if (g_mode == MODE_SWITCH) {
    switch_output();
  } else if (g_mode == MODE_XBOX) {
    if (g_message.xbox.id == 0 && g_message.xbox.length == XBOX_RUMBLE_LEN) { /* can also come as SET_REPORT: usb.c */
      g_rumble_big = g_message.xbox.big;
      g_rumble_small = SMALL_MOTOR_ON(g_message.xbox.small);
    }
  } else if (g_message.ps3.id == PS3_RUMBLE) { /* DirectInput too */
    g_rumble_big = g_message.ps3.big;
    g_rumble_small = g_message.ps3.small > 0x40;
  }

  SFR_PAGE = 1; /* ready for the next message */
  EP2_LEN = 0;
  EP2_CTL = 5;
  wait_1ms();
  SFR_PAGE = 1;
  EP2_CTL = 2;
  SFR_PAGE = 0;
}

/* Once per round. The Switch keeps sending while it wants rumble, so it stops by itself. */
void rumble_timeout(void) {
  if (g_mode != MODE_SWITCH) {
    return;
  }
  if (g_rumble_time) {
    g_rumble_time--;
  } else {
    g_rumble_big = 0;
    g_rumble_small = 0;
  }
}
