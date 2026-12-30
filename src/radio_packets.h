/* SPDX-License-Identifier: GPL-3.0-only */
/* What the dongle and the controller send each other. radio.c describes when. The names are those of our
 * firmware for the Xbox dongle, which uses nearly the same packets. */
#ifndef RADIO_PACKETS_H
#define RADIO_PACKETS_H

#include <stdint.h>

/* Every packet starts with this, in both directions. */
struct packet_header {
  uint8_t dongle_id[3]; /* g_dongle_id */
  uint8_t mark;         /* PACKET_MARK */
  uint8_t type;
};
enum { PACKET_MARK = 0x69 };
/* The controller answers a beacon and a poll with the same type. */
enum {
  PACKET_POLL = 0x01, /* "send me the controls" */
  PACKET_CONFIRM_ANSWER = 0x10,
  PACKET_CONFIRM = 0x11,
  PACKET_BEACON = 0x90,
  PACKET_BEACON_LOST = 0x95 /* the connection was lost, or just after the start */
};

/* ---- looking for a controller ---- */
struct beacon {
  struct packet_header header;
  uint8_t              hop_lfsr[3]; /* from here on, both sides work out the same channels */
  uint8_t              zero;
};
struct beacon_answer {
  struct packet_header header;
  uint8_t              is_new[3]; /* all 0: the controller already knows this dongle */
  uint8_t              controller_id[4];
};

/* ---- telling it that it was heard ---- */
struct confirm {
  struct packet_header header;
  uint8_t              pattern[3]; /* CONFIRM_PATTERN */
  uint8_t              controller_id0;
  uint8_t              hop_lfsr_low;
};
struct confirm_answer {
  struct packet_header header;
  uint8_t              pattern[3];
  uint8_t              unknown;
};
enum { CONFIRM_PATTERN = 0x5A };

/* ---- connected ---- */
struct poll {
  struct packet_header header;
  uint8_t              lights; /* LIGHT_* */
  uint8_t              rumble_big, rumble_small;
  uint8_t              controller_id0;
  uint8_t              hop_lfsr_low; /* without bit 1 */
};
/* The controller's four lights. LIGHTS_ON is always there. */
enum { LIGHT_1 = 0x04, LIGHT_2 = 0x08, LIGHT_3 = 0x10, LIGHT_4 = 0x20, LIGHTS_ON = 0x40 };

struct controller_input {
  struct packet_header header;
  uint8_t              extra;              /* these three: 0 = pressed */
  uint8_t              dpad_and_misc;      /* IN1_* */
  uint8_t              face_and_shoulders; /* IN2_* */
  uint8_t              analog[16];         /* the first 16 of g_analog, in the same order */
  uint8_t              unknown;
};
enum { IN1_BACK = 0x01, IN1_LS = 0x02, IN1_RS = 0x04, IN1_START = 0x08, IN1_UP = 0x10, IN1_RIGHT = 0x20, IN1_DOWN = 0x40, IN1_LEFT = 0x80 };
enum { IN2_LT = 0x01, IN2_RT = 0x02, IN2_LB = 0x04, IN2_RB = 0x08, IN2_Y = 0x10, IN2_B = 0x20, IN2_A = 0x40, IN2_X = 0x80 };

union radio_packet {
  uint8_t                 bytes[25];
  struct packet_header    header;
  struct beacon           beacon;
  struct beacon_answer    beacon_answer;
  struct confirm          confirm;
  struct confirm_answer   confirm_answer;
  struct poll             poll;
  struct controller_input input;
};
_Static_assert(sizeof(struct beacon) == 9 && sizeof(struct beacon_answer) == 12 && sizeof(struct confirm) == 10 && sizeof(struct confirm_answer) == 9 &&
                   sizeof(struct poll) == 10 && sizeof(struct controller_input) == 25,
               "the lengths of the packets");

#endif
