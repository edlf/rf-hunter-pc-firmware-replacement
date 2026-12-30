/* SPDX-License-Identifier: GPL-3.0-only */
/* USB endpoint 0, where the requests arrive, for the firmware (usb.c) and the bootloader. */
#ifndef USB_ENDPOINT0_H
#define USB_ENDPOINT0_H

#include "registers.h"

/* register page 1 */
static __sfr __at(0x88) EP0_CTL;
enum {
  EP0_SEND = 0x01,
  EP0_RECEIVE = 0x02,
  EP0_ACCEPT = 0x06, /* done, no data */
  EP0_END = 0x0A,    /* done, after sending data */
  EP0_REFUSE = 0x1F
};
static __sbit __at(0x8F) EP0_EVENT; /* a packet came, or was sent */
static __sbit __at(0x8C) EP0_STOP;  /* the host broke off */
static __sfr  __at(0x89) EP0_LEN;
static __sfr  __at(0x8A) USB_ADDRESS;

static volatile __idata __at(0x60) uint8_t g_ep0[64]; /* the endpoint's buffer, for both directions */

/* A request fills the first 8 bytes of it. The numbers are in usb_descriptors.h. */
#define R_TYPE g_ep0[0]
#define R_REQUEST g_ep0[1]
#define R_VALUE_LO g_ep0[2]
#define R_VALUE_HI g_ep0[3]
#define R_INDEX_LO g_ep0[4]
#define R_INDEX_HI g_ep0[5]
#define R_LENGTH_LO g_ep0[6]
#define R_LENGTH_HI g_ep0[7]

#endif
