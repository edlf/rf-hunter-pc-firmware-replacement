/* SPDX-License-Identifier: GPL-3.0-only */
/* USB requests (endpoint 0): what the dongle is, in the mode that was chosen. The answers are in usb_data.h.
 * Everything here runs in the USB interrupt.
 *
 * Asking for string 255 starts the update mode: flash.py and the official updater do that. */
#include "hunter106.h"
#include "usb_data.h"
#include "usb_endpoint0.h"

/* The main program can be interrupted anywhere, so no memory may be shared with it. */
#pragma nooverlay

__data uint8_t g_hid_idle;
__data uint8_t g_usb_flags;
enum {
  F_HALT_81 = 0x02, /* endpoints stopped by the host */
  F_HALT_82 = 0x04,
  F_HALT_01 = 0x08,
  F_HALT_02 = 0x10,
  F_BOOT = 0x20, /* HID_SET_PROTOCOL 0 */
  F_WAKEUP = 0x40
};

/* ---- answers ---- */

static void refuse(void) {
  EP0_CTL = EP0_REFUSE;
}

static void accept(void) {
  EP0_LEN = 0;
  EP0_CTL = EP0_ACCEPT;
}

/* the first `length` bytes of g_ep0 */
static void answer(uint8_t length) {
  EP0_LEN = length;
  EP0_CTL = EP0_SEND;
  while (!EP0_EVENT);
  EP0_EVENT = 0;
  EP0_CTL = EP0_END;
}

static void answer_byte(uint8_t value) {
  g_ep0[0] = value;
  answer(1);
}

/* One packet of a longer answer. 0: the host broke off. */
static uint8_t send_packet(uint8_t length) {
  EP0_LEN = length;
  EP0_CTL = EP0_SEND;
  while (!EP0_EVENT) {
    if (EP0_STOP) {
      return 0;
    }
  }
  EP0_EVENT = 0;
  return 1;
}

static void end_answer(void) {
  EP0_LEN = 0;
  EP0_CTL = EP0_END;
}

static void answer_data(code_ptr data, uint8_t length) {
  uint8_t part, i;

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
  end_answer();
}

/* length, or less if the host asked for less */
static uint8_t at_most_asked(uint8_t length) {
  return !R_LENGTH_HI && R_LENGTH_LO < length ? R_LENGTH_LO : length;
}

static void answer_asked(code_ptr data, uint8_t length) {
  answer_data(data, at_most_asked(length));
}

/* The last report. */
static void answer_input(uint8_t length) {
  uint8_t i;

  length = at_most_asked(length); /* before g_ep0 is overwritten: the request is in it */
  for (i = 0; i != length; i++) {
    g_ep0[i] = g_last_report.bytes[i];
  }
  if (length) {
    answer(length);
  } else {
    accept();
  }
}

/* ---- descriptors ---- */

static void get_device(void) {
  switch (g_mode) {
    case MODE_X360:
      answer_asked((code_ptr)&k_dev_x360, sizeof k_dev_x360);
      break;
    case MODE_SWITCH:
      answer_asked((code_ptr)&k_dev_switch, sizeof k_dev_switch);
      break;
    case MODE_XBOX:
      answer_asked((code_ptr)&k_dev_xbox, sizeof k_dev_xbox);
      break;
    default:
      answer_asked((code_ptr)&k_dev_ps3, sizeof k_dev_ps3);
      break;
  }
}

static code_ptr config(void) {
  switch (g_mode) {
    case MODE_X360:
      return k_cfg_x360;
    case MODE_SWITCH:
      return k_cfg_switch;
    case MODE_XBOX:
      return k_cfg_xbox;
    default:
      return k_cfg_ps3;
  }
}

static void get_config_descriptor(void) {
  const code_ptr data = config();

  answer_asked(data, data[2]);
}

#define TEXT_AT(name) ((code_ptr) & name)

/* What is in g_ep0 already. */
static void answer_built(uint8_t length) {
  if (length && !send_packet(length)) {
    return;
  }
  end_answer();
}

/* The serial number: the chip's ID as 8 hex digits, so different for each dongle. */
static void get_serial(void) {
  const uint8_t length = at_most_asked(SERIAL_LENGTH);
  uint8_t       i, value, at = 2;

  g_ep0[0] = SERIAL_LENGTH;
  g_ep0[1] = DESC_STRING;
  for (i = 0; i != 8; i++) {
    value = g_chip_id[i >> 1];
    g_ep0[at++] = k_hex[i & 1 ? value & 0x0F : value >> 4];
    g_ep0[at++] = 0;
  }
  answer_built(length);
}

/* The correction of the sticks that is in use, as the 8 bytes of a USB string. */
static void get_correction(void) {
  const uint8_t length = at_most_asked(2 + sizeof g_stick_scale);
  uint8_t       i;

  g_ep0[0] = 2 + sizeof g_stick_scale;
  g_ep0[1] = DESC_STRING;
  for (i = 0; i != sizeof g_stick_scale; i++) {
    g_ep0[2 + i] = g_stick_scale[i];
  }
  answer_built(length);
}

static code_ptr product(void) {
  switch (g_mode) {
    case MODE_X360:
      return TEXT_AT(s_product_x360);
    case MODE_DINPUT:
      return TEXT_AT(s_product_dinput);
    case MODE_SWITCH:
      return TEXT_AT(s_product_switch);
    case MODE_XBOX:
      return TEXT_AT(s_product_xbox);
    default:
      return TEXT_AT(s_product_ps3);
  }
}

static void get_string(void) {
  const uint8_t is_switch = g_mode == MODE_SWITCH;
  code_ptr      text;

  switch (R_VALUE_LO) {
    case USB_STR_LANGUAGE:
      text = TEXT_AT(s_language);
      break;
    case USB_STR_MANUFACTURER:
      text = is_switch ? TEXT_AT(s_manufacturer_switch) : TEXT_AT(s_manufacturer);
      break;
    case USB_STR_SERIAL:
      if (!is_switch) {
        get_serial();
        return;
      }
      text = TEXT_AT(s_serial_switch);
      break;
    case USB_STR_4:
      text = TEXT_AT(s_string4);
      break;
    case USB_STR_CORRECTION:
      get_correction();
      return;
    case USB_STR_VERSION:
      answer_data(TEXT_AT(s_version), s_version.length);
      return;
    case USB_STR_UPDATE: /* main_round sees this and restarts for the update */
      answer_data(TEXT_AT(s_update), s_update.length);
      g_update_asked = UPDATE_ASKED;
      return;
    default: /* also for numbers that nothing refers to */
      text = product();
      break;
  }
  answer_asked(text, text[0]);
}

/* Hosts normally get this as part of the configuration. */
static void get_hid(void) {
  if (R_INDEX_LO || g_mode == MODE_XBOX) {
    refuse();
  } else {
    answer_asked(config() + HID_DESC_AT, HID_DESC_LEN);
  }
}

/* Always whole, whatever length was asked for. */
static void get_report_descriptor(void) {
  if (R_INDEX_LO || g_mode == MODE_XBOX) {
    refuse();
  } else if (g_mode == MODE_SWITCH) {
    answer_data(k_rep_switch, sizeof k_rep_switch);
  } else {
    answer_data(k_rep_ps3, sizeof k_rep_ps3);
  }
}

static void get_descriptor(void) {
  switch (R_VALUE_HI) {
    case DESC_DEVICE:
      get_device();
      break;
    case DESC_CONFIG:
      get_config_descriptor();
      break;
    case DESC_STRING:
      get_string();
      break;
    case DESC_HID:
      get_hid();
      break;
    case DESC_HID_REPORT:
      get_report_descriptor();
      break;
    default:
      refuse();
      break;
  }
}

/* ---- standard requests ---- */

/* The flag of a stopped endpoint, 0 if there is no such endpoint. */
static uint8_t halt_flag(uint8_t ep) {
  switch (ep) {
    case 0x81:
      return F_HALT_81;
    case 0x82:
      return F_HALT_82;
    case 0x01:
      return F_HALT_01;
    case 0x02:
      return F_HALT_02;
    default:
      return 0;
  }
}

static void get_status(void) {
  const uint8_t ep = R_INDEX_LO;
  uint8_t       needs = USB_IN_USE, status = 0, flag;

  switch (R_TYPE) {
    case USB_FROM_DEVICE | USB_FOR_DEVICE:
      needs = USB_HAS_ADDRESS;
      if (g_usb_flags & F_WAKEUP) {
        status = 2;
      }
      break;
    case USB_FROM_DEVICE | USB_FOR_INTERFACE: /* always 0 */
      break;
    case USB_FROM_DEVICE | USB_FOR_ENDPOINT:
      if (!ep) { /* endpoint 0 is never stopped */
        needs = USB_HAS_ADDRESS;
        break;
      }
      flag = halt_flag(ep);
      if (!flag) {
        refuse();
        return;
      }
      if (g_usb_flags & flag) {
        status = 1;
      }
      break;
    default:
      refuse();
      return;
  }
  if (g_usb_state < needs) {
    refuse();
    return;
  }
  g_ep0[0] = status;
  g_ep0[1] = 0;
  answer(2);
}

/* a macro, because a function can't be given a register */
#define CHANGE_BITS(where, bits, set) \
  do {                                \
    if (set)                          \
      where |= (bits);                \
    else                              \
      where &= ~(bits);               \
  } while (0)

/* Remote wake-up, or stopping an endpoint. */
static void change_feature(uint8_t set) {
  const uint8_t type = R_TYPE, ep = R_INDEX_LO;
  uint8_t       flag = 0, bit;

  if (g_usb_state == USB_IN_USE && !(R_VALUE_HI | R_LENGTH_LO | R_LENGTH_HI)) {
    if (type == USB_FOR_DEVICE && R_VALUE_LO == USB_REMOTE_WAKEUP) {
      flag = F_WAKEUP;
    } else if (type == USB_FOR_ENDPOINT && R_VALUE_LO == USB_ENDPOINT_HALT) {
      flag = halt_flag(ep);
    }
  }
  if (!flag) {
    refuse();
    return;
  }
  CHANGE_BITS(g_usb_flags, flag, set);
  if (flag != F_WAKEUP) {
    bit = (ep & 0x80) ? EP_HALT_IN : EP_HALT_OUT;
    if ((ep & 0x7F) == 1) {
      CHANGE_BITS(EP1_CTL, bit, set);
    } else {
      CHANGE_BITS(EP2_CTL, bit, set);
    }
  }
  accept();
}

static void set_address(void) {
  const uint8_t address = R_VALUE_LO;

  if ((R_INDEX_LO | R_INDEX_HI | R_LENGTH_LO | R_LENGTH_HI) || g_usb_state == USB_IN_USE) {
    refuse();
    return;
  }
  g_usb_state = address ? USB_HAS_ADDRESS : USB_NEW;
  USB_ADDRESS = address;
  accept();
}

static void get_configuration(void) {
  if (R_LENGTH_LO != 1 || (R_LENGTH_HI | R_INDEX_HI | R_INDEX_LO | R_VALUE_HI | R_VALUE_LO) || !g_usb_state) {
    refuse();
  } else {
    answer_byte(g_usb_state - USB_HAS_ADDRESS);
  }
}

static void set_configuration(void) {
  const uint8_t number = R_VALUE_LO;

  if ((R_LENGTH_HI | R_INDEX_HI | R_VALUE_HI) || !g_usb_state || number > 1) {
    refuse();
    return;
  }
  g_usb_state = USB_HAS_ADDRESS + number;
  accept();
}

static void get_interface(void) {
  if (R_LENGTH_LO != 1 || (R_VALUE_LO | R_VALUE_HI | R_LENGTH_HI) || g_usb_state != USB_IN_USE) {
    refuse();
  } else {
    answer_byte(0);
  }
}

static void set_interface(void) {
  if ((R_LENGTH_LO | R_LENGTH_HI | R_VALUE_LO | R_VALUE_HI | R_INDEX_HI) || g_usb_state != USB_IN_USE) {
    refuse();
  } else {
    accept();
  }
}

static void standard_request(void) {
  switch (R_REQUEST) {
    case USB_GET_STATUS:
      get_status();
      break;
    case USB_CLEAR_FEATURE:
      change_feature(0);
      break;
    case USB_SET_FEATURE:
      change_feature(1);
      break;
    case USB_SET_ADDRESS:
      set_address();
      break;
    case USB_GET_DESCRIPTOR:
      get_descriptor();
      break;
    case USB_GET_CONFIGURATION:
      get_configuration();
      break;
    case USB_SET_CONFIGURATION:
      set_configuration();
      break;
    case USB_GET_INTERFACE:
      get_interface();
      break;
    case USB_SET_INTERFACE:
      set_interface();
      break;
    default:
      refuse();
      break;
  }
}

/* ---- HID requests ---- */

/* The input, not in Xbox 360 and Switch mode, and the feature report that a PlayStation 3 asks for. */
static void get_report(void) {
  const uint8_t report_type = R_VALUE_HI;

  if (R_TYPE == (USB_FROM_DEVICE | USB_TYPE_CLASS | USB_FOR_INTERFACE)) {
    if (report_type == HID_REPORT_INPUT && (g_mode == MODE_DINPUT || g_mode == MODE_PS3)) {
      if (b_last_report) {
        answer_input(PS3_INPUT_LEN);
      } else {
        answer_asked(k_ps3_input, sizeof k_ps3_input);
      }
      return;
    }
    if (report_type == HID_REPORT_INPUT && g_mode == MODE_XBOX) {
      if (b_last_report) {
        answer_input(XBOX_INPUT_LEN);
      } else {
        answer_asked(k_xbox_input, sizeof k_xbox_input);
      }
      return;
    }
    if (report_type == HID_REPORT_FEATURE && g_mode != MODE_XBOX && !R_VALUE_LO) {
      answer_data(k_feature_ps3, sizeof k_feature_ps3);
      return;
    }
  }
  refuse();
}

#define EP0_RUMBLE ((const volatile __idata struct xbox_rumble*)g_ep0)

static void hid_request(void) {
  switch (R_REQUEST) {
    case HID_GET_REPORT:
      get_report();
      break;
    case HID_GET_IDLE:
      answer_byte(g_hid_idle);
      break;
    case HID_GET_PROTOCOL:
      if (R_LENGTH_LO != 1) {
        refuse();
      } else {
        answer_byte((g_usb_flags & F_BOOT) ? 0 : 1);
      }
      break;
    case HID_SET_REPORT: /* used only for the original Xbox */
      EP0_CTL = EP0_RECEIVE;
      while (!EP0_EVENT);
      EP0_EVENT = 0;
      /* Rumble, as in host_poll. No function for both: this one runs in the interrupt. */
      if (g_mode == MODE_XBOX && EP0_RUMBLE->id == 0 && EP0_RUMBLE->length == XBOX_RUMBLE_LEN) {
        g_rumble_big = EP0_RUMBLE->big;
        g_rumble_small = SMALL_MOTOR_ON(EP0_RUMBLE->small);
      }
      accept();
      break;
    case HID_SET_IDLE:
      g_hid_idle = R_VALUE_HI;
      accept();
      break;
    case HID_SET_PROTOCOL:
      if (R_VALUE_LO) {
        g_usb_flags &= (uint8_t)~F_BOOT;
      } else {
        g_usb_flags |= F_BOOT;
      }
      accept();
      break;
    default:
      refuse();
      break;
  }
}

/* ---- Xbox vendor requests ---- */

enum { XBOX_CAPS_INPUT = 1, XBOX_CAPS_RUMBLE = 2 };
enum { X360_CAPS_RUMBLE = 0, X360_CAPS_INPUT = 1 };
enum { X360_GET_ID = 0x01, X360_GET_MSOS = 0x90 };

static void xbox_request(void) {
  if (R_TYPE != (USB_FROM_DEVICE | USB_TYPE_VENDOR | USB_FOR_INTERFACE)) {
    refuse();
    return;
  }
  switch (R_VALUE_HI) {
    case XBOX_CAPS_INPUT:
      answer_asked(k_xbox_caps, sizeof k_xbox_caps);
      break;
    case XBOX_CAPS_RUMBLE:
      answer_asked(k_xbox_rumble_caps, sizeof k_xbox_rumble_caps);
      break;
    case DESC_XID:
      answer_asked(k_xbox_id, sizeof k_xbox_id);
      break;
    default:
      refuse();
      break;
  }
}

static void vendor_request(void) {
  const uint8_t type = R_TYPE;

  if (g_mode == MODE_XBOX) {
    xbox_request();
  } else if (g_mode != MODE_X360) {
    refuse();
  } else if (type == (USB_FROM_DEVICE | USB_TYPE_VENDOR | USB_FOR_INTERFACE)) {
    if (R_VALUE_HI == X360_CAPS_RUMBLE) {
      answer_data(k_x360_rumble_caps, sizeof k_x360_rumble_caps);
    } else if (R_VALUE_HI == X360_CAPS_INPUT) {
      answer_data(k_x360_caps, sizeof k_x360_caps);
    } else {
      refuse();
    }
  } else if (type == (USB_FROM_DEVICE | USB_TYPE_VENDOR | USB_FOR_DEVICE)) {
    if (R_REQUEST == X360_GET_ID) {
      answer_data(k_x360_id, sizeof k_x360_id);
    } else if (R_REQUEST == X360_GET_MSOS) {
      answer_asked(k_x360_msos, sizeof k_x360_msos);
    } else {
      refuse();
    }
  } else {
    refuse();
  }
}

/* ---- interrupt ---- */

static void usb_event(void) {
  const uint8_t event = USB_CTL;
  uint8_t       type;

  if (event & USB_RESET) {
    USB_CTL &= (uint8_t)~USB_RESET;
    g_usb_state = USB_NEW;
    g_usb_flags = 0;
    USB_ADDRESS = 0;
    EP0_CTL = EP0_RECEIVE;
    EP0_LEN = 0;
    EP1_CTL = 0x0C;
    EP2_CTL = 0x0A;
    EP1_LEN = 0;
    EP2_LEN = 0;
    g_x360_hello = 0;
    b_sw_hello_sent = 0; /* only used in Switch mode */
  } else if (event & USB_SUSPEND) {
    USB_CTL &= (uint8_t)~USB_SUSPEND;
  } else if (event & USB_RESUME) {
    USB_CTL &= (uint8_t)~USB_RESUME;
  } else if (EP0_EVENT) {
    EP0_EVENT = 0;
    type = R_TYPE & (uint8_t)~USB_FROM_DEVICE;
    if (!(type & USB_TYPE_MASK)) {
      standard_request();
    } else if (type == (USB_TYPE_CLASS | USB_FOR_INTERFACE)) {
      hid_request();
    } else {
      vendor_request();
    }
  }
}

/* Not left to the compiler: that would also save and restore byte 20h, which holds flags. */
void usb_interrupt(void) __naked {
  // clang-format off
    __asm
        push    acc
        push    b
        push    dph
        push    dpl
        push    psw
        mov     psw,#0x02               ; register bank 0, register page 1
        push    0x00
        push    0x01
        push    0x02
        push    0x03
        push    0x04
        push    0x05
        push    0x06
        push    0x07
        lcall   _usb_event
        pop     0x07
        pop     0x06
        pop     0x05
        pop     0x04
        pop     0x03
        pop     0x02
        pop     0x01
        pop     0x00
        pop     psw                     ; the old page, too
        pop     dpl
        pop     dph
        pop     b
        pop     acc
        reti
    __endasm;
  // clang-format on
}
