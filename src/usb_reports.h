/* SPDX-License-Identifier: GPL-3.0-only */
/* The reports to the host, which report.c and switch.c fill in, and the messages from it, which host.c reads. */
#ifndef USB_REPORTS_H
#define USB_REPORTS_H

#include <stdint.h>

/* A stick axis in an Xbox report: a signed 16-bit number, low byte first. */
struct xbox_axis {
  uint8_t low, high;
};
/* `buttons` in both Xbox reports. Its other bits are the d-pad's: DPAD_* */
enum { B1_START = 0x10, B1_BACK = 0x20, B1_LS = 0x40, B1_RS = 0x80 };

/* ---- Xbox 360 ---- */
struct x360_report {
  uint8_t          id, length;
  uint8_t          buttons;  /* B1_* */
  uint8_t          buttons2; /* B2_* */
  uint8_t          trigger_l, trigger_r;
  struct xbox_axis left_x, left_y, right_x, right_y;
  uint8_t          unused[6];
};
enum { B2_LB = 0x01, B2_RB = 0x02, B2_GUIDE = 0x04, B2_A = 0x10, B2_B = 0x20, B2_X = 0x40, B2_Y = 0x80 };
struct x360_rumble {
  uint8_t id, length;
  uint8_t unknown;
  uint8_t big, small;
  uint8_t unused[3];
};

/* ---- original Xbox ---- */
struct xbox_report {
  uint8_t          id, length;
  uint8_t          buttons; /* B1_* */
  uint8_t          unused;
  uint8_t          a, b, x, y, black, white; /* 0 = released, 0xFF = fully pressed */
  uint8_t          trigger_l, trigger_r;
  struct xbox_axis left_x, left_y, right_x, right_y;
};
/* the strength of the motors: 16-bit numbers, low byte first */
struct xbox_rumble {
  uint8_t id, length;
  uint8_t big_low, big;
  uint8_t small_low, small;
};

/* ---- PlayStation 3 and DirectInput ---- */
struct ps3_report {
  uint8_t buttons1; /* PS3_* in PS3 mode, DI_* in DirectInput mode, and P1_* in both */
  uint8_t buttons2; /* P2_*, and g_extra in the upper half */
  uint8_t dpad;     /* 0 up, clockwise to 7, 8 none */
  uint8_t left_x, left_y, right_x, right_y;
  uint8_t pressure[8]; /* as in g_analog */
  uint8_t pressure_lb, pressure_rb, trigger_l, trigger_r;
  uint8_t motion[8]; /* always the same: there is no sensor */
};
enum { PS3_X = 0x01, PS3_A = 0x02, PS3_B = 0x04, PS3_Y = 0x08 };
enum { DI_Y = 0x01, DI_B = 0x02, DI_A = 0x04, DI_X = 0x08 };
enum { P1_LB = 0x10, P1_RB = 0x20, P1_LT = 0x40, P1_RT = 0x80 };
enum { P2_BACK = 0x01, P2_START = 0x02, P2_LS = 0x04, P2_RS = 0x08 };
struct ps3_rumble {
  uint8_t id; /* PS3_RUMBLE */
  uint8_t unknown;
  uint8_t small, big;
};
enum { PS3_RUMBLE = 0x02 };

/* ---- Switch ---- */
enum { SW_REPORT_COMMAND = 0x21, SW_REPORT_INPUT = 0x30, SW_REPORT_USB = 0x81 }; /* to the console */
enum { SW_OUT_COMMAND = 0x01, SW_OUT_RUMBLE = 0x10, SW_OUT_USB = 0x80 };         /* from it */

struct switch_report {
  uint8_t id;
  uint8_t timer;
  uint8_t battery;
  uint8_t buttons_right; /* SR_* */
  uint8_t buttons_both;  /* SB_* */
  uint8_t buttons_left;  /* SL_* */
  uint8_t left[3];       /* sticks: X and Y have 12 bits each */
  uint8_t right[3];
  uint8_t body[37]; /* vibrator byte, then motion data or the answer to a command: acknowledge, command, data */
};
/* The console's names for the buttons: its A is where our B is, and its X is our Y. */
enum { SR_Y = 0x01, SR_X = 0x02, SR_B = 0x04, SR_A = 0x08, SR_R = 0x40, SR_ZR = 0x80 };
enum {
  SB_MINUS = 0x01,
  SB_PLUS = 0x02,
  SB_RIGHT_STICK = 0x04,
  SB_LEFT_STICK = 0x08,
  SB_HOME = 0x10,
  SB_CAPTURE = 0x20,
  SB_USB = 0x80 /* connected by cable */
};
enum { SL_DOWN = 0x01, SL_UP = 0x02, SL_RIGHT = 0x04, SL_LEFT = 0x08, SL_L = 0x40, SL_ZL = 0x80 };

/* what switch.c works on, before it is copied to the endpoint */
union switch_buffer {
  uint8_t              bytes[49];
  struct switch_report report;
};

/* the greeting over USB, before the normal reports */
struct switch_usb_reply {
  uint8_t id, command;
  uint8_t status;
  uint8_t kind; /* 3 = Pro Controller */
  uint8_t address[6];
};

/* its answer to the greeting; SW_USB_HANDSHAKE wants one back */
struct switch_usb_command {
  uint8_t id, command;
};
enum { SW_USB_ADDRESS = 0x01, SW_USB_HANDSHAKE = 0x02 };

struct switch_message {
  uint8_t id; /* SW_OUT_* */
  uint8_t counter;
  uint8_t rumble_big[4]; /* see switch_motor */
  uint8_t rumble_small[4];
  uint8_t command;
  union {
    struct {
      uint8_t address_lo, address_hi, address_unused[2], length;
      uint8_t data[26];
    } flash;
    struct {
      uint8_t step;
      uint8_t address[6]; /* the console's */
    } pair;
  } body;
};

/* ---- all of them ---- */
union report {
  uint8_t                 bytes[64];
  struct x360_report      x360;
  struct switch_report    sw;
  struct switch_usb_reply sw_usb;
};
/* those that are kept for GET_REPORT */
union kept_report {
  uint8_t            bytes[27];
  struct xbox_report xbox;
  struct ps3_report  ps3;
};
union message {
  uint8_t                   bytes[64];
  struct x360_rumble        x360;
  struct xbox_rumble        xbox;
  struct ps3_rumble         ps3;
  struct switch_message     sw;
  struct switch_usb_command sw_usb;
};

/* lengths */
enum { X360_INPUT_LEN = 20, XBOX_INPUT_LEN = 20, PS3_INPUT_LEN = 27, SWITCH_INPUT_LEN = 64 };
enum { X360_RUMBLE_LEN = 8, XBOX_RUMBLE_LEN = 6 };
_Static_assert(sizeof(struct x360_report) == X360_INPUT_LEN && sizeof(struct x360_rumble) == X360_RUMBLE_LEN && sizeof(struct xbox_report) == XBOX_INPUT_LEN &&
                   sizeof(struct xbox_rumble) == XBOX_RUMBLE_LEN && sizeof(struct ps3_report) == PS3_INPUT_LEN && sizeof(struct switch_report) == 49,
               "the lengths of the reports");

#endif
