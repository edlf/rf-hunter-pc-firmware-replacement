/* SPDX-License-Identifier: GPL-3.0-only */
/* A packet from the controller -> buttons, sticks and triggers, which report.c makes the USB reports from. */
#include "hunter106.h"

/* A packet from the controller. Its button bits are 0 = pressed. The sticks are passed on as they come. */
void input_unpack(void) {
  const uint8_t extra = ~g_packet.input.extra;
  const uint8_t dpad_and_misc = ~g_packet.input.dpad_and_misc;
  const uint8_t face_and_shoulders = ~g_packet.input.face_and_shoulders;
  uint8_t       bits, pressure, i;

  g_extra = extra;

  bits = 0;
  if (face_and_shoulders & IN2_A) {
    bits |= BTN_A;
  }
  if (face_and_shoulders & IN2_B) {
    bits |= BTN_B;
  }
  if (face_and_shoulders & IN2_X) {
    bits |= BTN_X;
  }
  if (face_and_shoulders & IN2_Y) {
    bits |= BTN_Y;
  }
  if (face_and_shoulders & IN2_LB) {
    bits |= BTN_LB;
  }
  if (face_and_shoulders & IN2_RB) {
    bits |= BTN_RB;
  }
  g_buttons_face = bits;

  bits = face_and_shoulders & (IN2_LT | IN2_RT); /* the same two bits as BTN_LT and BTN_RT */
  if (dpad_and_misc & IN1_BACK) {
    bits |= BTN_BACK;
  }
  if (dpad_and_misc & IN1_START) {
    bits |= BTN_START;
  }
  if (dpad_and_misc & IN1_LS) {
    bits |= BTN_LS;
  }
  if (dpad_and_misc & IN1_RS) {
    bits |= BTN_RS;
  }
  if (extra & EX_GUIDE) {
    bits |= BTN_GUIDE;
  }
  g_buttons_other = bits;

  bits = 0;
  if ((dpad_and_misc & (IN1_UP | IN1_DOWN)) != (IN1_UP | IN1_DOWN) &&
      (dpad_and_misc & (IN1_LEFT | IN1_RIGHT)) != (IN1_LEFT | IN1_RIGHT)) { /* opposite directions: none */
    if (dpad_and_misc & IN1_UP) {
      bits |= DPAD_UP;
    }
    if (dpad_and_misc & IN1_RIGHT) {
      bits |= DPAD_RIGHT;
    }
    if (dpad_and_misc & IN1_DOWN) {
      bits |= DPAD_DOWN;
    }
    if (dpad_and_misc & IN1_LEFT) {
      bits |= DPAD_LEFT;
    }
  }
  g_dpad_bits = bits;

  for (i = 0; i != sizeof g_packet.input.analog; i++) { /* all but the last two */
    g_analog[i] = g_packet.input.analog[i];
  }
  g_analog[AN_LB] = (g_buttons_face & BTN_LB) ? 0xFF : 0;
  g_analog[AN_RB] = (g_buttons_face & BTN_RB) ? 0xFF : 0;
  for (i = 0; i != 4; i++) { /* pressed at all: at least 0x51 */
    pressure = g_analog[AN_Y + i];
    if (pressure) {
      g_analog[AN_Y + i] = pressure >= 0xAF ? 0xFF : pressure + 0x50;
    }
  }
}

/* No controller: nothing pressed, sticks centred, no rumble. */
void input_neutral(void) {
  uint8_t i;

  g_extra = 0;
  g_buttons_face = 0;
  g_buttons_other = 0;
  g_dpad_bits = 0;
  for (i = 0; i != sizeof g_analog; i++) {
    g_analog[i] = 0;
  }
  g_analog[RX] = g_analog[LX] = STICK_CENTRE_X;
  g_analog[RY] = g_analog[LY] = STICK_CENTRE_Y;
  g_rumble_big = g_rumble_small = 0;
}
