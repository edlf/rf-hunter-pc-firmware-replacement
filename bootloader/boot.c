/* SPDX-License-Identifier: GPL-3.0-only */
/* Bootloader for the Hunter PC dongle (BM-973). Speaks the protocol of the official one, so flash.py and the
 * official updater work with it. New: it refuses to overwrite itself, checks the whole firmware, can read the
 * flash back, says which dongle it is (string 2), and stops starting firmware that never gets as far as USB.
 *
 * With -DCHECK it is a program that runs in the place of the firmware and only looks: see build_bootloader.py.
 *
 * No interrupts: they all go to the firmware. The register values and their order are the official ones. */
#include "boot.h"
#include "../src/usb_descriptors.h"
#include "../src/usb_endpoint0.h"

static uint16_t check(uint16_t at, uint16_t end);
static void     start_firmware(void);
static void     main_program(void);

/* ---- the first page: everything up to start_firmware must lie below 0x0400 ----
 * The installer relies on it: with only this page written, a half-installed bootloader starts the installer. */

// clang-format off
void entry(void) __naked
{
    __asm
        clr     _SFR_PAGE
        mov     _INT_ENABLE,#0
        mov     psw,#0
        mov     sp,#0xC0
        mov     r0,#0xFF        ; clear internal RAM
    00001$:
        mov     @r0,#0
        djnz    r0,00001$
        ljmp    _begin
    __endasm;
}
// clang-format on

void begin(void) {
#ifndef CHECK
  if (check(0, BOOT_SUM) != CODE16(BOOT_SUM)) {
    start_firmware();
  }
#endif
  main_program();
}

/* Low byte: sum of all bytes. High byte: sum of all these sums, so the order counts too. */
static uint16_t check(uint16_t at, uint16_t end) {
  code_ptr data = (code_ptr)at;
  uint8_t  sum = 0, sum_of_sums = 0;

  do {
    sum += *data++;
    sum_of_sums += sum;
  } while (data != (code_ptr)end);
  return (uint16_t)sum_of_sums << 8 | sum;
}

/* As the official bootloader leaves the chip: RAM clear, register page 0, no interrupts. */
// clang-format off
static void start_firmware(void) __naked
{
    __asm
        mov     psw,#0
        mov     sp,#0xC0
        mov     r0,#0xFF
        clr     a
    00001$:
        mov     @r0,a
        djnz    r0,00001$
        ljmp    0x0A00
    __endasm;
}
// clang-format on
void first_page_end(void) __naked {
  __asm __endasm;
}

#include "flash.h"

/* ---- registers of start-up and USB ---- */

// clang-format off
#define REG(at) static __sfr __at(0x##at) R##at
REG(80); REG(84); REG(88); REG(8B); REG(8F); REG(90); REG(91); REG(92); REG(93); REG(97); REG(98);
REG(A0); REG(A1); REG(A2); REG(A3); REG(A9); REG(AA); REG(AB);
REG(B0); REG(B1); REG(B2); REG(B3); REG(BC); REG(BD); REG(BE); REG(BF); REG(C0); REG(C8); REG(D8);
REG(E1); REG(E2); REG(E3); REG(E8); REG(EC); REG(F1); REG(F8); REG(F9); REG(FA); REG(FB);
// clang-format on

static uint8_t g_usb_state;
enum { USB_NEW, USB_HAS_ADDRESS, USB_IN_USE };
static uint16_t g_read_at;
static uint8_t  g_idle;
static uint8_t  g_protocol; /* 0: report protocol (1 on the USB), valid after power-on */

/* ---- packets: B5 38, command, address (high, low), count, sum, data ---- */

enum { P_MAGIC_1 = 1, P_MAGIC_2, P_COMMAND, P_ADDRESS_HI, P_ADDRESS_LO, P_COUNT, P_SUM, P_DATA };
enum {
  DO_ERASE = 0x8A,
  DO_WRITE = 0x79,
  DO_FINISH = 0xA4,
  DO_READ = 0xB6,    /* new: feature report 4 reads from this address on */
  DO_TEST_BIT = 0xB7 /* only in the check program */
};
enum { MAGIC_1 = 0xB5, MAGIC_2 = 0x38, MAX_DATA = 56, PACKET_LEN = 64 };

/* ---- descriptors: the official ones, so that the same tools find it ---- */

enum { NAME_STRING = 2, EP2_ADDRESS = 0x82 };
/* numbers of the HID reports */
enum { MOUSE_REPORT = 1, INPUT_REPORT = 2, PACKET_REPORT = 3, READ_REPORT = 4 /* new */ };

#ifndef CHECK
#pragma constseg TABLES /* at 0x0100, behind the interrupt vectors */
#endif

static const __code struct usb_device_desc k_device = {
    .length = sizeof(struct usb_device_desc),
    .type = DESC_DEVICE,
    .usb_version = 0x0200,
    .packet_size = 64,
    .vendor = 0x2563,
    .product = 0x0059,
    .version = 0x0001,
    .configurations = 1,
};
enum { REPORT_DESC_LEN = 100 }; /* of k_report below */
// clang-format off
static const __code uint8_t k_config[] = {
    USB_CONFIG_DESC(34, USB_POWERED | USB_CAN_WAKE_HOST, 202),
    9, DESC_INTERFACE, 0, 0, 1, CLASS_HID, 1, 2, 0,     /* looks like a mouse: Windows has a driver for that */
    HID_DESC_OF(0x0110 /* HID 1.10 */, REPORT_DESC_LEN),
    USB_INTERRUPT_ENDPOINT_DESC(EP2_ADDRESS, 8, 10),
};
static const __code uint8_t k_report[] = {
    HID_USAGE_PAGE(PAGE_DESKTOP),
    HID_USAGE(USAGE_MOUSE),
    HID_COLLECTION(HID_APPLICATION),
        HID_REPORT_ID(MOUSE_REPORT),                    /* never sent */
        HID_USAGE(USAGE_POINTER),
        HID_COLLECTION(HID_PHYSICAL),
            HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(1), HID_USAGE_MAX(5),
            HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
            HID_REPORT_COUNT(5), HID_REPORT_SIZE(1), HID_INPUT(HID_VARIABLE),
            HID_REPORT_COUNT(1), HID_REPORT_SIZE(3), HID_INPUT(HID_CONSTANT | HID_VARIABLE),
            HID_USAGE_PAGE(PAGE_DESKTOP), HID_USAGE(USAGE_X), HID_USAGE(USAGE_Y), HID_USAGE(USAGE_WHEEL),
            HID_LOGICAL_MIN(0x80), HID_LOGICAL_MAX(0x7F),
            HID_REPORT_SIZE(8), HID_REPORT_COUNT(3), HID_INPUT(HID_VARIABLE | HID_RELATIVE),
        HID_END_COLLECTION,
    HID_END_COLLECTION,
    HID_USAGE_PAGE16(PAGE_VENDOR16),
    HID_USAGE(1),
    HID_COLLECTION(HID_APPLICATION),
        HID_REPORT_ID(PACKET_REPORT),                   /* the packets */
        HID_REPORT_COUNT(PACKET_LEN - 1), HID_REPORT_SIZE(8),
        HID_LOGICAL_MAX16(0xFF), HID_LOGICAL_MIN(0),
        HID_USAGE(1), HID_OUTPUT(HID_VARIABLE),
        HID_REPORT_ID(INPUT_REPORT),                    /* never sent */
        HID_REPORT_COUNT(7), HID_REPORT_SIZE(8),
        HID_LOGICAL_MAX16(0xFF), HID_LOGICAL_MIN(0),
        HID_USAGE(1), HID_INPUT(HID_VARIABLE),
        HID_REPORT_ID(READ_REPORT),
        HID_REPORT_COUNT(PACKET_LEN - 1), HID_USAGE(1), HID_FEATURE(HID_VARIABLE),
    HID_END_COLLECTION,
};
// clang-format on
_Static_assert(sizeof k_config == 34, "total length");
_Static_assert(sizeof k_report == REPORT_DESC_LEN, "REPORT_DESC_LEN");

static const __code uint8_t k_language[] = {4, DESC_STRING, LE16(0x0409)}; /* US English */
/* USB texts have 2 bytes per character. */
#define NAME_START 'H', 0, 'u', 0, 'n', 0, 't', 0, 'e', 0, 'r', 0, ' ', 0, 'P', 0, 'C', 0, ' ', 0, 'd', 0, 'o', 0, 'n', 0, 'g', 0, 'l', 0, 'e', 0, ' ', 0
#ifndef CHECK
enum { NAME_LEN = 48 }; /* "Hunter PC dongle boot 1" */
static const __code uint8_t k_name[] = {NAME_LEN, DESC_STRING, NAME_START, 'b', 0, 'o', 0, 'o', 0, 't', 0, ' ', 0, '1', 0};
#else
enum { NAME_LEN = 46 }; /* "Hunter PC dongle check" */
static const __code uint8_t k_name[] = {NAME_LEN, DESC_STRING, NAME_START, 'c', 0, 'h', 0, 'e', 0, 'c', 0, 'k', 0};
#endif
_Static_assert(sizeof k_name == NAME_LEN, "NAME_LEN");

/* Each byte that arrives stands for k_high[byte >> 3] * 8 + (byte & 7). */
static const __code uint8_t k_high[32] = {
    1, 0, 21, 20, 13, 12, 31, 30, 3, 2, 25, 24, 5, 4, 19, 18, 29, 28, 7, 6, 15, 14, 27, 26, 9, 8, 23, 22, 11, 10, 17, 16,
};

/* ---- start-up ---- */

/* Official delay loop. 0 means 256. */
static void delay(uint8_t passes) {
  uint8_t i, j;

  do {
    for (i = 20; i; i--) {
      for (j = 196; j; j--) {
        __asm__("nop");
      }
    }
  } while (--passes);
}

static void usb_start(void) {
  SFR_PAGE = 0;
  INT_ENABLE = 0;
  RA9 = 0;
  RAA = 0;
  RAB = 0;
  RBC = 0;
  RBD = 0;
  RBE = 0;
  RBF = 0;
  R84 |= 0x07; /* the clock */
  delay(1);
  R84 = 0x03;
  R97 = 0;
  WATCHDOG = 0;
  delay(0);

  SFR_PAGE = 1; /* off the USB */
  R80 = 0;
  RFA = 0x3F;
  RF9 = 0xC0;
  RF8 = 0;
  delay(16);

  SFR_PAGE = 0;
  RD8 = 0;
  R88 = 0;
  R98 = 0;
  RC0 = 0;
  RC8 = 0;
  RE8 = 0;
  RF8 = 0;
  R80 = 0;
  RE1 = 0;
  RE2 = 0;
  RE3 = 0;
  R90 = 0;
  R91 = 0;
  R92 = 0;
  R93 = 0;
  RA0 = 0xFF;
  RA1 = 0x0F;
  RA2 = 0;
  RA3 = 0;
  RB0 = 0;
  RB1 = 0;
  RB2 = 0;
  RB3 = 0;

  SFR_PAGE = 1;
  R80 = 0;
  R84 = 0;
  R80 = 0;
  R8B = 0;
  R8F = 0;
  RB0 = 0;
  RC0 = 0;
  RC8 = 0;
  RD8 = 0;
  RE1 = 0;
  RF1 = 0;
  RE8 = 0;
  REC = 0;
  RF8 = 0;
  RF9 = 0;
  RFA = 0;
  RFB = 0;
  delay(1);
  RF9 = 0x0C;
  RFA = 0xF3;
  RF8 = 0xF3;
  USB_CTL = USB_ON | USB_CONNECTED;
}

/* ---- answers ---- */

static void refuse(void) {
  EP0_CTL = EP0_REFUSE;
}

static void accept(void) {
  EP0_LEN = 0;
  EP0_CTL = EP0_ACCEPT;
}

/* One packet from g_ep0. 0: the host broke off. */
static uint8_t send_packet(uint8_t length) {
  EP0_LEN = length;
  EP0_CTL = EP0_SEND;
  while (!EP0_EVENT) {
    if (EP0_STOP || USB_CTL & USB_RESET) {
      return 0;
    }
  }
  EP0_EVENT = 0;
  return 1;
}

static void answer(uint8_t length) {
  if (send_packet(length)) {
    EP0_LEN = 0;
    EP0_CTL = EP0_END;
  }
}

/* At most what the host asked for. */
static void answer_code(code_ptr data, uint8_t length) {
  uint8_t part, i;

  if (!R_LENGTH_HI && R_LENGTH_LO < length) {
    length = R_LENGTH_LO;
  }
  while (length) {
    part = length > 64 ? 64 : length;
    length -= part;
    for (i = 0; i != part; i++) {
      g_ep0[i] = *data++;
    }
    if (!send_packet(part)) {
      return;
    }
  }
  EP0_LEN = 0;
  EP0_CTL = EP0_END;
}

static void answer_byte(uint8_t value) {
  g_ep0[0] = value;
  answer(1);
}

/* ---- what the packets do ---- */

#ifndef CHECK
/* of the first 256 bytes, as in the official bootloader */
static uint16_t app_sum(void) {
  uint16_t sum = 0;
  uint8_t  i = 0;

  do {
    sum += CODE(APP + i);
  } while (++i);
  return sum;
}

/* Record first, sum last: without the sum the firmware doesn't start. */
static void finish(void) {
  uint16_t sum = check(APP, SAVED);

  if ((CODE(RECORD) & CODE(RECORD + 1) & CODE(RECORD_MARK)) == 0xFF) {
    flash_write(RECORD, (uint8_t)sum);
    flash_write(RECORD + 1, sum >> 8);
    flash_write(RECORD_MARK, RECORD_IS_THERE);
  }
  sum = app_sum();
  flash_write(APP_SUM, (uint8_t)sum);
  flash_write(APP_SUM + 1, sum >> 8);
}

static uint8_t may_start(void) {
  uint16_t try;

  if (app_sum() != CODE16(APP_SUM)) {
    return 0;
  }
  if (CODE(RECORD_MARK) == RECORD_IS_THERE && check(APP, SAVED) != CODE16(RECORD)) {
    return 0;
  }
  if (CODE(CONFIRMS) == WILL_CONFIRM && CODE(CONFIRMED) == 0xFF) {
    for (try = TRIES; CODE(try) != 0xFF; try++) {
      if (try == TRIES_END - 1) {
        return 0;
      }
    }
    flash_write(try, 0);
  }
  return 1;
}
#endif

/* Returns whether to accept the packet. */
static uint8_t do_packet(void) {
  uint16_t address = (uint16_t)g_ep0[P_ADDRESS_HI] << 8 | g_ep0[P_ADDRESS_LO];
#ifndef CHECK
  const uint8_t count = g_ep0[P_COUNT];
  uint8_t       i;
#endif

  switch (g_ep0[P_COMMAND]) {
    case DO_READ:
      g_read_at = address;
      return 1;
#ifdef CHECK
    case DO_TEST_BIT: /* can the bootloader's area be written? Only unused bytes in it */
      if (address >= APP || CODE(address) != 0xFF) {
        return 0;
      }
      flash_write(address, 0);
      return 1; /* the host reads what happened */
    case DO_FINISH:
      accept();
      delay(20);
      restart();
      return 1;
#else
    case DO_ERASE:
      address &= 0xFE00;
      if (address < APP || address >= FLASH_END) {
        return 0;
      }
      for (i = count; i && address != FLASH_END; i--) {
        flash_erase(address);
        address += PAGE_SIZE;
      }
      return 1;
    case DO_WRITE:
      if (!count || count > MAX_DATA || address < APP || address > FLASH_END - count) {
        return 0;
      }
      for (i = 0; i != count; i++) {
        if (!flash_write(address + i, g_ep0[P_DATA + i])) {
          return 0;
        }
      }
      return 1;
    case DO_FINISH:
      accept();
      finish();
      restart();
      return 1;
#endif
  }
  return 0;
}

static void set_report(void) {
  uint8_t i, sum;

  if (R_LENGTH_HI || R_LENGTH_LO != PACKET_LEN) {
    refuse();
    return;
  }
  EP0_CTL = EP0_RECEIVE;
  while (!EP0_EVENT) {
    if (USB_CTL & USB_RESET) {
      return;
    }
  }
  EP0_EVENT = 0;
  if (EP0_LEN != PACKET_LEN) { /* a new request instead of the data */
    refuse();
    return;
  }
  sum = g_ep0[0];
  for (i = 1; i != PACKET_LEN; i++) {
    g_ep0[i] = k_high[g_ep0[i] >> 3] << 3 | g_ep0[i] & 7;
    if (i != P_SUM) {
      sum += g_ep0[i];
    }
  }
  if (g_ep0[P_MAGIC_1] == MAGIC_1 && g_ep0[P_MAGIC_2] == MAGIC_2 && g_ep0[P_SUM] == sum && do_packet()) {
    accept();
  } else {
    refuse();
  }
}

/* Report number, address, data. Then the address moves on. */
static void get_report(void) {
  uint8_t i;

  if (R_VALUE_HI != HID_REPORT_FEATURE || R_VALUE_LO != READ_REPORT || R_LENGTH_HI || R_LENGTH_LO != PACKET_LEN) {
    refuse();
    return;
  }
  g_ep0[0] = READ_REPORT;
  g_ep0[1] = g_read_at >> 8;
  g_ep0[2] = (uint8_t)g_read_at;
  for (i = 3; i != PACKET_LEN; i++) {
    g_ep0[i] = CODE(g_read_at++);
  }
  answer(PACKET_LEN);
}

/* ---- requests ---- */

static void get_descriptor(void) {
  switch (R_VALUE_HI) {
    case DESC_DEVICE:
      answer_code((code_ptr)&k_device, sizeof k_device);
      break;
    case DESC_CONFIG:
      answer_code(k_config, sizeof k_config);
      break;
    case DESC_STRING:
      if (R_VALUE_LO == NAME_STRING) {
        answer_code(k_name, sizeof k_name);
      } else {
        answer_code(k_language, sizeof k_language);
      }
      break;
    case DESC_HID:
      answer_code(k_config + HID_DESC_AT, HID_DESC_LEN);
      break;
    case DESC_HID_REPORT:
      answer_code(k_report, sizeof k_report);
      break;
    default:
      refuse();
      break;
  }
}

static void standard_request(void) {
  const uint8_t value = R_VALUE_LO;

  switch (R_REQUEST) {
    case USB_GET_STATUS: /* only "endpoint halted" can be true */
      g_ep0[0] = R_TYPE == (USB_FROM_DEVICE | USB_FOR_ENDPOINT) && R_INDEX_LO == EP2_ADDRESS && EP2_CTL & EP_HALT_IN ? 1 : 0;
      g_ep0[1] = 0;
      answer(2);
      break;
    case USB_CLEAR_FEATURE:
      if (R_TYPE == USB_FOR_ENDPOINT && R_INDEX_LO == EP2_ADDRESS) {
        EP2_CTL &= (uint8_t)~EP_HALT_IN;
      }
      accept();
      break;
    case USB_SET_FEATURE:
      if (R_TYPE == USB_FOR_ENDPOINT && R_INDEX_LO == EP2_ADDRESS) {
        EP2_CTL |= EP_HALT_IN;
      }
      accept();
      break;
    case USB_SET_ADDRESS:
      g_usb_state = value ? USB_HAS_ADDRESS : USB_NEW;
      USB_ADDRESS = value;
      accept();
      break;
    case USB_GET_DESCRIPTOR:
      get_descriptor();
      break;
    case USB_GET_CONFIGURATION:
      answer_byte(g_usb_state == USB_IN_USE);
      break;
    case USB_SET_CONFIGURATION:
      if (value > 1 || g_usb_state == USB_NEW) {
        refuse();
        break;
      }
      g_usb_state = value ? USB_IN_USE : USB_HAS_ADDRESS;
      accept();
      break;
    case USB_GET_INTERFACE:
      answer_byte(0);
      break;
    case USB_SET_INTERFACE:
      accept();
      break;
    default:
      refuse();
      break;
  }
}

static void hid_request(void) {
  switch (R_REQUEST) {
    case HID_GET_REPORT:
      get_report();
      break;
    case HID_GET_IDLE:
      answer_byte(g_idle);
      break;
    case HID_GET_PROTOCOL:
      answer_byte(g_protocol ^ 1);
      break;
    case HID_SET_REPORT:
      set_report();
      break;
    case HID_SET_IDLE:
      g_idle = R_VALUE_HI;
      accept();
      break;
    case HID_SET_PROTOCOL:
      g_protocol = R_VALUE_LO ^ 1;
      accept();
      break;
    default:
      refuse();
      break;
  }
}

static void usb_poll(void) {
  SFR_PAGE = 1;
  if (USB_CTL & USB_RESET) {
    USB_CTL &= (uint8_t)~USB_RESET;
    g_usb_state = USB_NEW;
    USB_ADDRESS = 0;
    EP0_CTL = EP0_RECEIVE;
    EP0_LEN = 0;
    EP1_CTL = 0x0C;
    EP2_CTL = 0x0C;
    EP1_LEN = 0;
    EP2_LEN = 0;
  } else if (USB_CTL & USB_RESUME) {
    USB_CTL &= (uint8_t)~USB_RESUME;
  } else if (USB_CTL & USB_SUSPEND) {
    USB_CTL &= (uint8_t)~USB_SUSPEND;
  } else if (EP0_EVENT) {
    EP0_EVENT = 0;
    switch (R_TYPE & 0x7F) {
      case 0x00:
      case 0x01:
      case 0x02:
        standard_request();
        break;
      case 0x21:
        hid_request();
        break;
      default:
        refuse();
        break;
    }
  }
}

static void main_program(void) {
#ifdef CHECK
  flash_write(APP_SUM, 0); /* the next start is the bootloader's update mode, whatever happens here */
  flash_write(APP_SUM + 1, 0);
#else
  if (may_start()) {
    start_firmware();
  }
#endif
  usb_start();
  for (;;) {
    usb_poll();
  }
}
