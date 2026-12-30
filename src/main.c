/* SPDX-License-Identifier: GPL-3.0-only */
/* Start values, the main loop and the way into update mode. */
#define DEFINE_SHARED /* the shared variables are made here */
#include "hunter106.h"

/* start.c has set all variables to 0. */
void start_values(void) {
  input_neutral();
  stick_scale_load();
  g_dongle_id[0] = g_chip_id[1];
  g_dongle_id[1] = g_chip_id[2];
  g_dongle_id[2] = g_chip_id[3];
  g_address[0] = 0x98; /* one of Nintendo's */
  g_address[1] = 0xB6;
  g_address[2] = g_chip_id[0] ^ 0x54;
  g_address[3] = g_dongle_id[0];
  g_address[4] = g_dongle_id[1];
  g_address[5] = g_dongle_id[2];
}

#define START_SUM 0x7FFE /* the start-up checksum, 2 bytes */

/* Clears the start-up checksum, so that the bootloader stays in update mode, and restarts the
 * chip. THE ONLY WAY BACK over USB on a build without the safety net. */
void update_mode(void) {
  INT_ON = 0;
  flash_clear(START_SUM);
  flash_clear(START_SUM + 1);
  SFR_PAGE = 1;
  WATCHDOG = 0xFA;
  RESET_CTL = 0x00;
  RESET_TIME = 0x07;
  RESET_CTL = 0x01;
  RESET_CTL = 0x09;
  WATCHDOG = 0x00;
  for (;;);
}

static void main_round(void) {
  SFR_PAGE = 1;
  if (ROUND_TIMER & TIMER_DONE) {
    ROUND_TIMER = TIMER_RUN; /* restart it */
    SFR_PAGE = 0;
    g_tick++;
    radio_hop();
    radio_tick();
    led_update();
    rumble_timeout();
    usb_replug();
    mode_buttons();
    if (g_update_asked == UPDATE_ASKED) {
      update_mode();
    }
    if (g_usb_state == USB_IN_USE) {
      report_send();
      host_poll();
    }
  }
  SFR_PAGE = 0;
}

void main_program(void) {
  start_values();
  radio_init();
  INT_ON = 1;
  usb_start();
  for (;;) {
    main_round();
  }
}
