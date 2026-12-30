/* SPDX-License-Identifier: GPL-3.0-only */
/* What the source files share: the state and the functions.
 *
 *   start.c    the first code: memory, pins, clocks
 *   main.c     the main loop, once per round
 *   radio.c    the link to the controller; packets: radio_packets.h
 *   input.c    a packet from it -> buttons and sticks
 *   report.c   buttons and sticks -> the report to the host, one builder per mode: usb_reports.h
 *   switch.c   answers to the Switch's commands
 *   host.c     what the host sends: rumble, and those commands
 *   mode.c     the USB mode, the LED
 *   usb.c      requests on endpoint 0, in the USB interrupt; what it answers: usb_data.h */
#ifndef HUNTER106_H
#define HUNTER106_H

#include "radio_packets.h"
#include "registers.h"
#include "usb_reports.h"

#include <stdint.h>

/* Names: g_ variable, b_ flag (one bit), k_ table in flash, s_ USB text, R_ a field of a USB
 * request. "Round": one pass of the main loop, about 8 ms. */

typedef const __code uint8_t* code_ptr;

/* Shared variables: listed here once, made in main.c. All are 0 at the start. */
#ifdef DEFINE_SHARED
#define SHARED
#else
#define SHARED extern
#endif

/* ---- USB endpoints 1 and 2; endpoint 0 is in usb.c ---- */

static volatile __xdata __at(0x8000) union report g_report;   /* to the host */
static volatile __xdata __at(0x80C0) union message g_message; /* from the host */

/* ---- controller ---- */

SHARED __xdata union radio_packet g_packet; /* the one being sent or received */

SHARED __xdata uint8_t g_buttons_face;
enum { BTN_A = 0x01, BTN_B = 0x02, BTN_X = 0x08, BTN_Y = 0x10, BTN_LB = 0x40, BTN_RB = 0x80 };
SHARED __xdata uint8_t g_buttons_other;
enum {
  BTN_LT = 0x01,
  BTN_RT = 0x02,
  BTN_BACK = 0x04,
  BTN_START = 0x08,
  BTN_GUIDE = 0x10,
  BTN_LS = 0x20, /* stick clicks */
  BTN_RS = 0x40
};
SHARED __xdata uint8_t g_extra;
enum {
  EX_GUIDE = 0x01,
  EX_BUTTONS = 0x0F, /* all that may be buttons */
  EX_LB = 0x02,      /* perhaps White and Black; not known when the controller sends them */
  EX_RB = 0x04       /* Capture on the Switch */
};
SHARED __xdata uint8_t g_dpad_bits; /* never opposite ones together */
enum { DPAD_UP = 0x01, DPAD_DOWN = 0x02, DPAD_LEFT = 0x04, DPAD_RIGHT = 0x08 };
SHARED __xdata uint8_t g_dpad;       /* 0 up, clockwise to 7, 8 none; made for each report */
SHARED __xdata uint8_t g_analog[18]; /* 0 to 255, in this order: */
enum {
  // clang-format off
    RX, RY, LX, LY,                         /* sticks: 0 = left or up */
    PRESSURE,                               /* 8 bytes, how hard d-pad and buttons are pressed */
    AN_Y = 8, AN_B, AN_A, AN_X,             /* the last four of them */
    AN_WHITE, AN_BLACK,
    AN_LT, AN_RT, AN_LB, AN_RB              /* triggers and shoulder buttons */
  // clang-format on
};
enum { STICK_CENTRE_X = 0x80, STICK_CENTRE_Y = 0x7F }; /* what a stick at rest is reported as */

/* ---- radio link ---- */

SHARED __data uint8_t g_hop_lfsr[3]; /* 24-bit random number behind the channel hopping, high byte first */
SHARED __data uint8_t g_link;        /* state, see radio.c */
enum {
  LINK_SEARCH = 0x01, /* low half; the lowest set bit counts */
  LINK_CONFIRM = 0x02,
  LINK_CONNECTED = 0x04,
  LINK_LOST = 0x08 /* only the packet type while searching */
};
SHARED __data uint8_t  g_dongle_id[3];     /* this dongle */
SHARED __xdata uint8_t g_chip_id[4];       /* from the chip, different for each dongle */
SHARED __xdata uint8_t g_controller_id[4]; /* the controller */
SHARED __xdata uint8_t g_controller_id0;   /* first byte of the last ID received */
SHARED __xdata uint8_t g_channel;
SHARED __xdata uint8_t g_misses;
SHARED __xdata uint8_t g_no_input_yet;
SHARED __xdata uint8_t g_tick; /* counts rounds */

/* ---- USB mode ---- */

/* Chosen with buttons, see mode.c. The numbers are also what is saved. */
enum { MODE_X360, MODE_DINPUT, MODE_SWITCH, MODE_PS3, MODE_XBOX, MODES }; /* XBOX: the original one */
SHARED volatile __data uint8_t g_mode;
SHARED __bit                   b_reconnect; /* off the USB for a moment, so that the host looks again */
SHARED volatile __data uint8_t g_usb_state;
enum { USB_NEW, USB_HAS_ADDRESS, USB_IN_USE };
SHARED __xdata uint8_t                    g_x360_hello; /* start-up messages sent, 4 = done */
SHARED __xdata uint8_t                    g_held_mode;  /* the mode whose buttons are held */
SHARED __xdata uint8_t                    g_held_time;
SHARED __xdata uint8_t                    g_unplug_time;
SHARED volatile __xdata union kept_report g_last_report; /* not Xbox 360 and Switch; for GET_REPORT */
SHARED __bit                              b_last_report; /* there is one */
/* how much further each direction of the sticks goes, in 1/128: left, right, up, down of the left one, then of the right one */
SHARED __xdata uint8_t          g_stick_scale[8];
SHARED volatile __xdata uint8_t g_update_asked;
enum { UPDATE_ASKED = 0xA1 }; /* restart in update mode */

/* ---- LED, rumble ---- */

SHARED __bit            b_led_off;
SHARED __xdata uint16_t g_led_rounds;
SHARED __xdata uint8_t  g_rumble_big;
SHARED __xdata uint8_t  g_rumble_small;            /* this motor is only on or off */
#define SMALL_MOTOR_ON(strength) ((strength) > 24) /* both Xbox modes */
SHARED __xdata uint8_t g_rumble_time;

/* ---- Switch ---- */

SHARED __bit                       b_sw_command; /* a command waits for its answer */
SHARED __bit                       b_sw_usb_reply;
SHARED __bit                       b_sw_hello_sent;
SHARED __bit                       b_sw_calibrated; /* the stick calibration was just read */
SHARED __xdata union switch_buffer g_sw;            /* the report being built */
SHARED __data uint8_t              g_address[6];    /* the dongle's, last byte first */
SHARED __xdata uint8_t             g_flash_written[26];
SHARED __xdata uint8_t             g_console_address[6];
SHARED __xdata uint8_t             g_sw_usb_cmd;
SHARED __xdata uint8_t             g_sw_timer;
SHARED __xdata uint8_t             g_sw_count;
SHARED __xdata uint8_t             g_sw_calibrated; /* reports since then */
SHARED __xdata uint8_t             g_flash_lo;      /* what the console wants to read */
SHARED __xdata uint8_t             g_flash_hi;
SHARED __xdata uint8_t             g_flash_len;
SHARED __xdata uint8_t             g_sw_cmd; /* which answer to send, see switch.c */
enum {
  SW_INFO = 0x01,
  SW_SHIPPING = 0x02,
  SW_REPORT_TYPE = 0x03,
  SW_BUTTON_TIMES = 0x04,
  SW_READ_FLASH = 0x05,
  SW_RUMBLE_ON = 0x06,
  SW_MOTION_ON = 0x07,
  SW_LIGHTS = 0x08,
  SW_NFC_STATE = 0x09,
  SW_WRITE_FLASH = 0x0B,
  SW_PAIR_1 = 0x0D,
  SW_PAIR_2 = 0x0E,
  SW_PAIR_3 = 0x0F,
  SW_NFC_SETUP = 0x10
};

/* ---- functions ---- */

void main_program(void); /* main.c */
void start_values(void);
void update_mode(void);

void radio_init(void); /* radio.c */
void radio_hop(void);
void radio_tick(void);

void input_unpack(void); /* input.c */
void input_neutral(void);

void report_send(void); /* report.c */
void stick_scale_load(void);
void switch_build(uint8_t id);
void switch_command(void); /* switch.c */

void host_poll(void); /* host.c */
void rumble_timeout(void);

void led_update(void); /* mode.c */
void mode_buttons(void);
void usb_replug(void);
void usb_start(void);
void flash_clear(uint16_t address);

void usb_interrupt(void); /* usb.c */
#endif
