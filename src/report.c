/* SPDX-License-Identifier: GPL-3.0-only */
/* The reports to the host, one builder per mode: buttons and sticks (from input.c) in the way that this kind of
 * controller sends them. usb_reports.h has names for the bytes. */
#include "hunter106.h"

#include <stddef.h>

static void ep_send(uint8_t len) {
  EP1_LEN = len;
  EP1_CTL = EP_WAITING;
}

/* d-pad bits -> direction: 0 up, clockwise to 7, 8 none */
static void dpad_direction(void) {
  const uint8_t dpad = g_dpad_bits;
  uint8_t       direction = 8;

  if (dpad & DPAD_UP) {
    direction = (dpad & DPAD_RIGHT) ? 1 : (dpad & DPAD_LEFT) ? 7 : 0;
  } else if (dpad & DPAD_DOWN) {
    direction = (dpad & DPAD_RIGHT) ? 3 : (dpad & DPAD_LEFT) ? 5 : 4;
  } else if (dpad & DPAD_LEFT) {
    direction = 6;
  } else if (dpad & DPAD_RIGHT) {
    direction = 2;
  }
  g_dpad = direction;
}

/* ---- both Xbox modes ---- */

/* `buttons`: d-pad, Start, Back and the stick clicks */
static uint8_t xbox_buttons(void) {
  const uint8_t other = g_buttons_other;
  uint8_t       bits = g_dpad_bits;

  if (other & BTN_START) {
    bits |= B1_START;
  }
  if (other & BTN_BACK) {
    bits |= B1_BACK;
  }
  if (other & BTN_LS) {
    bits |= B1_LS;
  }
  if (other & BTN_RS) {
    bits |= B1_RS;
  }
  return bits;
}

/* A stick axis, 0-255 -> 16 bits with sign: both middle values give 0, the end 0x7FFF. */
static void put_axis(volatile __xdata struct xbox_axis* axis, uint8_t value) {
  value = value == STICK_CENTRE_Y ? 0 : value ^ 0x80;
  axis->low = value == 0x7F ? 0xFF : 0;
  axis->high = value;
}

/* ---- Xbox 360 ---- */

/* sent first after each connection to the host */
static const __code uint8_t k_x360_hello[4][3] = {
    {1, 3, 0x0E},
    {2, 3, 0   },
    {3, 3, 3   },
    {8, 3, 0   }
};

static void x360_report(void) {
  uint8_t face, other, extra, bits, i;

  i = g_x360_hello;
  if (i < sizeof k_x360_hello / sizeof k_x360_hello[0]) {
    g_report.bytes[0] = k_x360_hello[i][0];
    g_report.bytes[1] = k_x360_hello[i][1];
    g_report.bytes[2] = k_x360_hello[i][2];
    g_x360_hello = i + 1;
    ep_send(sizeof k_x360_hello[0]);
    return;
  }

  g_report.x360.id = 0;
  g_report.x360.length = X360_INPUT_LEN;
  g_report.x360.buttons = xbox_buttons();

  face = g_buttons_face;
  bits = 0;
  if (face & BTN_A) {
    bits |= B2_A;
  }
  if (face & BTN_B) {
    bits |= B2_B;
  }
  if (face & BTN_X) {
    bits |= B2_X;
  }
  if (face & BTN_Y) {
    bits |= B2_Y;
  }
  if (face & BTN_LB) {
    bits |= B2_LB;
  }
  if (face & BTN_RB) {
    bits |= B2_RB;
  }
  extra = g_extra;
  if (extra & EX_LB) {
    bits |= B2_LB;
  }
  if (extra & EX_RB) {
    bits |= B2_RB;
  }
  if (extra & EX_GUIDE) {
    bits |= B2_GUIDE;
  }
  g_report.x360.buttons2 = bits;

  other = g_buttons_other;
  g_report.x360.trigger_l = (other & BTN_LT) ? g_analog[AN_LT] : 0;
  g_report.x360.trigger_r = (other & BTN_RT) ? g_analog[AN_RT] : 0;

  put_axis(&g_report.x360.left_x, g_analog[LX]);
  put_axis(&g_report.x360.left_y, ~g_analog[LY]); /* up is positive here */
  put_axis(&g_report.x360.right_x, g_analog[RX]);
  put_axis(&g_report.x360.right_y, ~g_analog[RY]);
  for (i = 0; i != sizeof g_report.x360.unused; i++) {
    g_report.x360.unused[i] = 0;
  }
  ep_send(X360_INPUT_LEN);
}

/* ---- original Xbox ---- */

/* Every report is also kept for GET_REPORT. */
static void send_last_report(uint8_t length) {
  uint8_t i;

  b_last_report = 1;
  for (i = 0; i != length; i++) {
    g_report.bytes[i] = g_last_report.bytes[i];
  }
  ep_send(length);
}

/* The correction for sticks that stop short. It has a flash page of its own: k_correction_mark, then the values
 * of g_stick_scale. "flash.py calibration" writes it, and an update leaves this page alone. Without a valid
 * one nothing is corrected. */
#define CORRECTION ((code_ptr)0x7A00)
enum { MARK_LEN = 8, NO_CHANGE = 128, MOST = 192 };
static const __code char k_correction_mark[] = "STICKCAL";

void stick_scale_load(void) {
  uint8_t i, scale, valid = 1;

  for (i = 0; i != sizeof g_stick_scale; i++) {
    scale = CORRECTION[MARK_LEN + i];
    if (CORRECTION[i] != k_correction_mark[i] || scale < NO_CHANGE || scale > MOST) {
      valid = 0;
    }
    g_stick_scale[i] = scale;
  }
  if (valid) {
    return;
  }
  for (i = 0; i != sizeof g_stick_scale; i++) {
    g_stick_scale[i] = NO_CHANGE;
  }
}

/* How much further a stick goes on a diagonal, in 1/1024: 1024 * 0.30 * sin(pi*x/r) * sin(pi*y/r), by
 * 128 * the shorter axis / the longer one. x, y: distances from the centre, r: of both together. As in the
 * firmware for the Xbox dongle; without it the corners fall short in many games. */
// clang-format off
static const __code uint8_t k_corner[129] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
    3, 3, 4, 5, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15, 17, 18,
    20, 22, 23, 25, 27, 29, 31, 33, 35, 37, 40, 42, 44, 47, 49, 52,
    54, 57, 60, 62, 65, 68, 71, 73, 76, 79, 82, 85, 87, 90, 93, 96,
    99, 101, 104, 107, 110, 113, 115, 118, 121, 123, 126, 128, 131, 133, 136, 138,
    141, 143, 145, 147, 150, 152, 154, 156, 158, 160, 162, 163, 165, 167, 169, 170,
    172, 173, 175, 176, 177, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189,
    189, 190, 191, 191, 192, 192, 193, 193, 193, 194, 194, 194, 194, 194, 194, 194,
    194,
};
// clang-format on

/* Distance from the centre, 0-127, with the correction. */
static uint8_t stick_distance(uint8_t value, uint8_t scale) {
  uint16_t distance;

  if (value & 0x80) {
    value &= 0x7F;
    scale++;
  } else {
    value = 0x7F - value;
  }
  distance = (uint16_t)value * g_stick_scale[scale] >> 7;
  return distance > 127 ? 127 : distance;
}

static uint8_t stick_further(uint8_t value, uint8_t distance, uint8_t extra) {
  distance += (uint16_t)distance * extra >> 10;
  if (distance > 127) {
    distance = 127;
  }
  return (value & 0x80) ? 0x80 + distance : 0x7F - distance;
}

/* at: where its X is in the report; Y follows. x: the same in g_analog. scale: the first of its four in g_stick_scale. */
static void xbox_stick(uint8_t at, uint8_t x, uint8_t scale) {
  const uint8_t value_x = g_analog[x];
  uint8_t       value_y, dx, dy, longer, extra = 0;

  x++;
  value_y = g_analog[x];
  dx = stick_distance(value_x, scale);
  scale += 2;
  dy = stick_distance(value_y, scale);
  longer = dx > dy ? dx : dy;
  if (longer) {
    extra = k_corner[(((uint16_t)(dx > dy ? dy : dx) << 7) + (longer >> 1)) / longer];
  }
  put_axis((volatile __xdata struct xbox_axis*)&g_last_report.bytes[at], stick_further(value_x, dx, extra));
  put_axis((volatile __xdata struct xbox_axis*)&g_last_report.bytes[at + sizeof(struct xbox_axis)],
           ~stick_further(value_y, dy, extra)); /* up is positive here */
}

/* The first and last 4 steps are cut off, so that a trigger surely reaches 0 and 255. */
static uint8_t xbox_trigger(uint8_t value) {
  if (value <= 4) {
    return 0;
  }
  if (value >= 251) {
    return 255;
  }
  return (uint16_t)(value - 4) * 255 / 247;
}

/* Nearly the Xbox 360 report, but how hard the buttons are pressed instead of bits. No Home.
 * Sticks and triggers are corrected as in the firmware for the Xbox dongle, only here. */
static void xbox_report(void) {
  const uint8_t face = g_buttons_face;

  g_last_report.xbox.id = 0;
  g_last_report.xbox.length = XBOX_INPUT_LEN;
  g_last_report.xbox.buttons = xbox_buttons();
  g_last_report.xbox.unused = 0;
  g_last_report.xbox.a = g_analog[AN_A];
  g_last_report.xbox.b = g_analog[AN_B];
  g_last_report.xbox.x = g_analog[AN_X];
  g_last_report.xbox.y = g_analog[AN_Y];
  g_last_report.xbox.black = (face & BTN_RB) ? 0xFF : g_analog[AN_BLACK];
  g_last_report.xbox.white = (face & BTN_LB) ? 0xFF : g_analog[AN_WHITE];
  g_last_report.xbox.trigger_l = xbox_trigger(g_analog[AN_LT]);
  g_last_report.xbox.trigger_r = xbox_trigger(g_analog[AN_RT]);
  xbox_stick(offsetof(struct xbox_report, left_x), LX, 0);
  xbox_stick(offsetof(struct xbox_report, right_x), RX, 4);
  send_last_report(XBOX_INPUT_LEN);
}

/* ---- DirectInput and PS3 ---- */

/* there is no sensor: always the same */
static const __code uint8_t k_motion[8] = {0, 2, 0x80, 1, 0, 2, 0, 2};

static void ps3_report(void) {
  uint8_t face, other, bits, i;

  face = g_buttons_face;
  bits = 0;
  if (g_mode == MODE_DINPUT) {
    if (face & BTN_Y) {
      bits |= DI_Y;
    }
    if (face & BTN_B) {
      bits |= DI_B;
    }
    if (face & BTN_A) {
      bits |= DI_A;
    }
    if (face & BTN_X) {
      bits |= DI_X;
    }
  } else { /* PS3: the other way round */
    if (face & BTN_X) {
      bits |= PS3_X;
    }
    if (face & BTN_A) {
      bits |= PS3_A;
    }
    if (face & BTN_B) {
      bits |= PS3_B;
    }
    if (face & BTN_Y) {
      bits |= PS3_Y;
    }
  }
  if (face & BTN_LB) {
    bits |= P1_LB;
  }
  if (face & BTN_RB) {
    bits |= P1_RB;
  }
  other = g_buttons_other;
  if (other & BTN_LT) {
    bits |= P1_LT;
  }
  if (other & BTN_RT) {
    bits |= P1_RT;
  }
  g_last_report.ps3.buttons1 = bits;

  bits = g_extra << 4; /* guide, LB, RB */
  if (other & BTN_BACK) {
    bits |= P2_BACK;
  }
  if (other & BTN_START) {
    bits |= P2_START;
  }
  if (other & BTN_LS) {
    bits |= P2_LS;
  }
  if (other & BTN_RS) {
    bits |= P2_RS;
  }
  g_last_report.ps3.buttons2 = bits;

  g_last_report.ps3.dpad = g_dpad;
  g_last_report.ps3.left_x = g_analog[LX];
  g_last_report.ps3.left_y = g_analog[LY];
  g_last_report.ps3.right_x = g_analog[RX];
  g_last_report.ps3.right_y = g_analog[RY];
  for (i = 0; i != sizeof g_last_report.ps3.pressure; i++) {
    g_last_report.ps3.pressure[i] = g_analog[PRESSURE + i];
  }
  g_last_report.ps3.pressure_lb = g_analog[AN_LB];
  g_last_report.ps3.pressure_rb = g_analog[AN_RB];
  g_last_report.ps3.trigger_l = g_analog[AN_LT];
  g_last_report.ps3.trigger_r = g_analog[AN_RT];
  for (i = 0; i != sizeof k_motion; i++) {
    g_last_report.ps3.motion[i] = k_motion[i];
  }
  send_last_report(PS3_INPUT_LEN);
}

/* ---- Switch ---- */

/* An input report up to the sticks, in g_sw. */
void switch_build(uint8_t id) {
  const uint8_t face = g_buttons_face, other = g_buttons_other, extra = g_extra, dpad = g_dpad_bits;
  uint8_t       bits, stick;

  g_sw.report.id = id;
  g_sw.report.timer = g_sw_timer;
  g_sw.report.battery = 0x60;

  bits = 0;
  if (face & BTN_B) {
    bits |= SR_A;
  }
  if (face & BTN_A) {
    bits |= SR_B;
  }
  if (face & BTN_Y) {
    bits |= SR_X;
  }
  if (face & BTN_X) {
    bits |= SR_Y;
  }
  if (face & BTN_RB) {
    bits |= SR_R;
  }
  if (other & BTN_RT) {
    bits |= SR_ZR;
  }
  g_sw.report.buttons_right = bits;

  bits = SB_USB;
  if (other & BTN_BACK) {
    bits |= SB_MINUS;
  }
  if (other & BTN_START) {
    bits |= SB_PLUS;
  }
  if (other & BTN_LS) {
    bits |= SB_LEFT_STICK;
  }
  if (other & BTN_RS) {
    bits |= SB_RIGHT_STICK;
  }
  if (extra & EX_GUIDE) {
    bits |= SB_HOME;
  }
  if (extra & EX_RB) {
    bits |= SB_CAPTURE;
  }
  g_sw.report.buttons_both = bits;

  bits = 0;
  if (face & BTN_LB) {
    bits |= SL_L;
  }
  if (other & BTN_LT) {
    bits |= SL_ZL;
  }
  if (dpad & DPAD_UP) {
    bits |= SL_UP;
  }
  if (dpad & DPAD_DOWN) {
    bits |= SL_DOWN;
  }
  if (dpad & DPAD_LEFT) {
    bits |= SL_LEFT;
  }
  if (dpad & DPAD_RIGHT) {
    bits |= SL_RIGHT;
  }
  g_sw.report.buttons_left = bits;

  stick = g_analog[LX]; /* 12 bits each, the value times 16 */
  g_sw.report.left[0] = stick << 4;
  g_sw.report.left[1] = stick >> 4;
  g_sw.report.left[2] = ~g_analog[LY];
  stick = g_analog[RX];
  g_sw.report.right[0] = stick << 4;
  g_sw.report.right[1] = stick >> 4;
  g_sw.report.right[2] = ~g_analog[RY];
}

/* Sends what was built in g_sw as the answer to a command. */
static void switch_reply(void) {
  uint8_t i;

  for (i = 0; i != sizeof g_sw; i++) {
    g_report.bytes[i] = g_sw.bytes[i];
  }
  ep_send(SWITCH_INPUT_LEN);
}

static void switch_report(void) {
  uint8_t i;

  for (i = 0; i != SWITCH_INPUT_LEN; i++) {
    g_report.bytes[i] = 0;
  }
  for (i = 0; i != sizeof g_sw; i++) {
    g_sw.bytes[i] = 0;
  }

  if (b_sw_command) {
    b_sw_command = 0;
    switch_command();
    switch_reply();
    return;
  }
  if (b_sw_usb_reply) {
    g_report.sw_usb.id = SW_REPORT_USB;
    g_report.sw_usb.command = g_sw_usb_cmd;
    ep_send(SWITCH_INPUT_LEN);
    b_sw_usb_reply = 0;
    return;
  }
  if (!b_sw_hello_sent) { /* "here is a Pro Controller", with its address */
    g_report.sw_usb.id = SW_REPORT_USB;
    g_report.sw_usb.command = SW_USB_ADDRESS;
    g_report.sw_usb.status = 0;
    g_report.sw_usb.kind = 3;
    for (i = 0; i != 6; i++) {
      g_report.sw_usb.address[i] = g_address[5 - i];
    }
    ep_send(SWITCH_INPUT_LEN);
    b_sw_hello_sent = 1;
    return;
  }
  g_sw_timer++;
  g_sw_count++;
  switch_build(SW_REPORT_INPUT);
  for (i = 0; i != offsetof(struct switch_report, body); i++) {
    g_report.bytes[i] = g_sw.bytes[i];
  }
  if (g_sw_count > 3) {
    g_sw_count = 0;
  }
  g_report.sw.body[0] = g_sw_count + 9; /* motion data follows: all 0, there is no sensor */
  if (b_sw_calibrated) {
    if (++g_sw_calibrated > 2) {
      g_sw_calibrated = 0;
      b_sw_calibrated = 0;
    }
    g_report.sw.left[1] = 0;
  }
  ep_send(SWITCH_INPUT_LEN);
}

/* ---- all modes ---- */

/* Once per round: if the host has read the last report, build the next one. */
void report_send(void) {
  SFR_PAGE = 1;
  if (!(EP1_CTL & EP_WAITING)) {
    dpad_direction();
    switch (g_mode) {
      case MODE_X360:
        x360_report();
        break;
      case MODE_SWITCH:
        switch_report();
        break;
      case MODE_XBOX:
        xbox_report();
        break;
      default:
        ps3_report();
        break;
    }
  }
  SFR_PAGE = 0;
}
