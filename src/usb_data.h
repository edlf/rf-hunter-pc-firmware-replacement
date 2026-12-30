/* SPDX-License-Identifier: GPL-3.0-only */
/* What usb.c answers: USB descriptors, texts and fixed reports, for each mode. IDs, descriptors and reports are
 * those of the official firmware, so that the same drivers work. Different, but not for the Switch: the host is
 * told to ask for reports every 1 ms, so that they wait less, and the texts are our own, with the chip's ID as
 * the serial number. */

#include "usb_descriptors.h"

/* ---- device descriptors ---- */

/* numbers of the texts */
enum {
  USB_STR_LANGUAGE = 0,
  USB_STR_MANUFACTURER = 1,
  USB_STR_PRODUCT = 2,
  USB_STR_SERIAL = 3,
  USB_STR_4 = 4,
  USB_STR_CORRECTION = 5, /* not a text: g_stick_scale, for flash.py */
  USB_STR_VERSION = 6,    /* flash.py recognises the dongle by it */
  USB_STR_UPDATE = 0xFF
};

static const __code struct usb_device_desc k_dev_ps3 = {
    /* DirectInput too */
    .length = sizeof(struct usb_device_desc),
    .type = DESC_DEVICE,
    .usb_version = 0x0110,
    .packet_size = 64,
    .vendor = 0x2563,
    .product = 0x0575,
    .version = 0x0100,
    .product_string = USB_STR_PRODUCT,
    .serial_string = USB_STR_SERIAL,
    .configurations = 1,
};

static const __code struct usb_device_desc k_dev_x360 = {
    .length = sizeof(struct usb_device_desc),
    .type = DESC_DEVICE,
    .usb_version = 0x0110,
    .class = CLASS_VENDOR,
    .subclass = 0xFF,
    .protocol = 0xFF,
    .packet_size = 64,
    .vendor = 0x045E,
    .product = 0x028E,
    .version = 0x0110,
    .product_string = USB_STR_PRODUCT,
    .serial_string = USB_STR_SERIAL,
    .configurations = 1,
};

static const __code struct usb_device_desc k_dev_switch = {
    /* Pro Controller */
    .length = sizeof(struct usb_device_desc),
    .type = DESC_DEVICE,
    .usb_version = 0x0200,
    .packet_size = 64,
    .vendor = 0x057E,
    .product = 0x2009,
    .version = 0x0200,
    .manufacturer_string = USB_STR_MANUFACTURER,
    .product_string = USB_STR_PRODUCT,
    .serial_string = USB_STR_SERIAL,
    .configurations = 1,
};

/* Original Xbox: the IDs of a real Controller S. Everything else named xbox is as in the official Hunter
 * dongle for that console, which has FFFF:FFFF and no serial number here. */
static const __code struct usb_device_desc k_dev_xbox = {
    .length = sizeof(struct usb_device_desc),
    .type = DESC_DEVICE,
    .usb_version = 0x0110,
    .packet_size = 64,
    .vendor = 0x045E,
    .product = 0x0289,
    .version = 0x0100,
    .serial_string = USB_STR_SERIAL,
    .configurations = 1,
};

/* ---- configurations ---- */

enum { REPORT_DESC_PS3 = 137, REPORT_DESC_SWITCH = 203 }; /* lengths of k_rep_... below */

// clang-format off
static const __code uint8_t k_cfg_ps3[] = {
    USB_CONFIG_DESC(41, USB_POWERED, 500),
    USB_INTERFACE_DESC(2, CLASS_HID, 0, 0),
    HID_DESC(REPORT_DESC_PS3),
    USB_INTERRUPT_ENDPOINT_DESC(EP_OUT, 64, 10),
    USB_INTERRUPT_ENDPOINT_DESC(EP_IN, 64, 1),
};
// clang-format on
_Static_assert(sizeof k_cfg_ps3 == 41, "total length");

enum { SUBCLASS_X360 = 0x5D, PROTOCOL_X360_GAMEPAD = 0x01 };
// clang-format off
static const __code uint8_t k_cfg_x360[] = {
    USB_CONFIG_DESC(48, USB_POWERED, 500),
    USB_INTERFACE_DESC(2, CLASS_VENDOR, SUBCLASS_X360, PROTOCOL_X360_GAMEPAD),
    /* Microsoft's own descriptor. It is not documented; only the endpoints and the length of the
     * input report are recognisable. Copied from the official firmware. */
    16, 0x21, 0x10, 0x01, 0x01, 0x24,
        EP_IN, X360_INPUT_LEN, 0x03, 0x00, 0x03, 0x13,
        EP_OUT, 0x00, 0x03, 0x00,
    USB_INTERRUPT_ENDPOINT_DESC(EP_IN, 32, 1),
    USB_INTERRUPT_ENDPOINT_DESC(EP_OUT, 32, 8),
};
// clang-format on
_Static_assert(sizeof k_cfg_x360 == 48, "total length");

// clang-format off
static const __code uint8_t k_cfg_switch[] = {
    USB_CONFIG_DESC(41, USB_POWERED | USB_CAN_WAKE_HOST, 500),
    USB_INTERFACE_DESC(2, CLASS_HID, 0, 0),
    HID_DESC(REPORT_DESC_SWITCH),
    USB_INTERRUPT_ENDPOINT_DESC(EP_IN, 64, 8),
    USB_INTERRUPT_ENDPOINT_DESC(EP_OUT, 64, 8),
};
// clang-format on
_Static_assert(sizeof k_cfg_switch == 41, "total length");

enum { SUBCLASS_XID = 0x42 };
// clang-format off
static const __code uint8_t k_cfg_xbox[] = {
    USB_CONFIG_DESC(32, USB_POWERED, 100),
    USB_INTERFACE_DESC(2, CLASS_XID, SUBCLASS_XID, 0),
    USB_INTERRUPT_ENDPOINT_DESC(EP_IN, 32, 4),
    USB_INTERRUPT_ENDPOINT_DESC(EP_OUT, 32, 4),
};
// clang-format on
_Static_assert(sizeof k_cfg_xbox == 32, "total length");

/* ---- HID report descriptors ---- */

/* The PS3 controller's report, 27 bytes. For DirectInput too. */
// clang-format off
static const __code uint8_t k_rep_ps3[] = {
    HID_USAGE_PAGE(PAGE_DESKTOP),
    HID_USAGE(USAGE_GAMEPAD),
    HID_COLLECTION(HID_APPLICATION),
        /* bytes 0 and 1: 13 buttons, 3 unused bits */
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_PHYSICAL_MIN(0), HID_PHYSICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(13),
        HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(1), HID_USAGE_MAX(13),
        HID_INPUT(HID_VARIABLE),
        HID_REPORT_COUNT(3), HID_INPUT(HID_CONSTANT),

        /* byte 2: the d-pad, 0 to 7 clockwise in steps of 45 degrees; 4 unused bits */
        HID_USAGE_PAGE(PAGE_DESKTOP),
        HID_LOGICAL_MAX(7), HID_PHYSICAL_MAX16(315),
        HID_REPORT_SIZE(4), HID_REPORT_COUNT(1),
        HID_UNIT(HID_UNIT_DEGREES), HID_USAGE(USAGE_HAT_SWITCH),
        HID_INPUT(HID_VARIABLE | HID_NULL_STATE),
        HID_UNIT(HID_UNIT_NONE),
        HID_REPORT_COUNT(1), HID_INPUT(HID_CONSTANT),

        /* bytes 3 to 6: left stick X and Y, right stick X and Y */
        HID_LOGICAL_MAX16(255), HID_PHYSICAL_MAX16(255),
        HID_USAGE(USAGE_X), HID_USAGE(USAGE_Y), HID_USAGE(USAGE_Z), HID_USAGE(USAGE_RZ),
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(4),
        HID_INPUT(HID_VARIABLE),

        /* bytes 7 to 18: how hard 12 buttons are pressed */
        HID_USAGE_PAGE16(PAGE_VENDOR16),
        HID_USAGE(0x20), HID_USAGE(0x21), HID_USAGE(0x22), HID_USAGE(0x23),
        HID_USAGE(0x24), HID_USAGE(0x25), HID_USAGE(0x26), HID_USAGE(0x27),
        HID_USAGE(0x28), HID_USAGE(0x29), HID_USAGE(0x2A), HID_USAGE(0x2B),
        HID_REPORT_COUNT(12), HID_INPUT(HID_VARIABLE),

        /* the other two reports: 8 bytes each */
        HID_USAGE16(0x2621), HID_REPORT_COUNT(8), HID_FEATURE(HID_VARIABLE),
        HID_USAGE16(0x2621), HID_OUTPUT(HID_VARIABLE),

        /* bytes 19 to 26: 4 numbers of 10 bits, the motion sensors of a PS3 controller */
        HID_LOGICAL_MAX16(1023), HID_PHYSICAL_MAX16(1023),
        HID_USAGE(0x2C), HID_USAGE(0x2D), HID_USAGE(0x2E), HID_USAGE(0x2F),
        HID_REPORT_SIZE(16), HID_REPORT_COUNT(4),
        HID_INPUT(HID_VARIABLE),
    HID_END_COLLECTION,
};
// clang-format on
_Static_assert(sizeof k_rep_ps3 == REPORT_DESC_PS3, "REPORT_DESC_PS3");

/* The reports of a Switch Pro Controller, 64 bytes each */
#define SWITCH_REPORT(id, usage, kind) HID_REPORT_ID(id), HID_USAGE(usage), HID_REPORT_SIZE(8), HID_REPORT_COUNT(63), kind
// clang-format off
static const __code uint8_t k_rep_switch[] = {
    HID_USAGE_PAGE(PAGE_DESKTOP),
    HID_LOGICAL_MIN(0),
    HID_USAGE(USAGE_JOYSTICK),
    HID_COLLECTION(HID_APPLICATION),
        /* the normal report. What is sent has another layout: see switch_build in report.c */
        HID_REPORT_ID(0x30),
        HID_USAGE_PAGE(PAGE_DESKTOP),

        /* buttons 1 to 14, 2 unused bits */
        HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(1), HID_USAGE_MAX(10),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(10),
        HID_UNIT_EXPONENT(0), HID_UNIT(HID_UNIT_NONE),
        HID_INPUT(HID_VARIABLE),
        HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(11), HID_USAGE_MAX(14),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(4),
        HID_INPUT(HID_VARIABLE),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(2), HID_INPUT(HID_CONSTANT | HID_VARIABLE),

        /* both sticks */
        HID_USAGE32(PAGE_DESKTOP, USAGE_POINTER),
        HID_COLLECTION(HID_PHYSICAL),
            HID_USAGE32(PAGE_DESKTOP, USAGE_X), HID_USAGE32(PAGE_DESKTOP, USAGE_Y),
            HID_USAGE32(PAGE_DESKTOP, USAGE_Z), HID_USAGE32(PAGE_DESKTOP, USAGE_RZ),
            HID_LOGICAL_MIN(0), HID_LOGICAL_MAX32(65535),
            HID_REPORT_SIZE(16), HID_REPORT_COUNT(4),
            HID_INPUT(HID_VARIABLE),
        HID_END_COLLECTION,

        /* the d-pad, 0 to 7 clockwise in steps of 45 degrees */
        HID_USAGE32(PAGE_DESKTOP, USAGE_HAT_SWITCH),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(7),
        HID_PHYSICAL_MIN(0), HID_PHYSICAL_MAX16(315), HID_UNIT(HID_UNIT_DEGREES),
        HID_REPORT_SIZE(4), HID_REPORT_COUNT(1),
        HID_INPUT(HID_VARIABLE),

        /* buttons 15 to 18, 52 unused bytes */
        HID_USAGE_PAGE(PAGE_BUTTON), HID_USAGE_MIN(15), HID_USAGE_MAX(18),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(4),
        HID_INPUT(HID_VARIABLE),
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(52), HID_INPUT(HID_CONSTANT | HID_VARIABLE),

        /* answers to the console, then what it sends */
        HID_USAGE_PAGE16(PAGE_VENDOR16),
        SWITCH_REPORT(0x21, 1, HID_INPUT(HID_CONSTANT | HID_VARIABLE)),
        SWITCH_REPORT(0x81, 2, HID_INPUT(HID_CONSTANT | HID_VARIABLE)),
        SWITCH_REPORT(0x01, 3, HID_OUTPUT(HID_CONSTANT | HID_VARIABLE | HID_VOLATILE)),
        SWITCH_REPORT(0x10, 4, HID_OUTPUT(HID_CONSTANT | HID_VARIABLE | HID_VOLATILE)),
        SWITCH_REPORT(0x80, 5, HID_OUTPUT(HID_CONSTANT | HID_VARIABLE | HID_VOLATILE)),
        SWITCH_REPORT(0x82, 6, HID_OUTPUT(HID_CONSTANT | HID_VARIABLE | HID_VOLATILE)),
    HID_END_COLLECTION,
};
// clang-format on
_Static_assert(sizeof k_rep_switch == REPORT_DESC_SWITCH, "REPORT_DESC_SWITCH");

/* ---- answers to the Xbox 360 vendor requests ----
 * In the ..._caps here and below, a bit is 1 if the report uses it. The layout is that of the report itself. */

/* serial number */
static const __code uint8_t k_x360_id[] = {0x01, 0x02, 0x03, 0x04};

// clang-format off
static const __code uint8_t k_x360_caps[X360_INPUT_LEN] = {
    0x00, X360_INPUT_LEN,                       /* report ID, length */
    0xFF,                                       /* d-pad, Start, Back, sticks pressed */
    0xF7,                                       /* LB, RB, Guide, unused, A, B, X, Y */
    0xFF, 0xFF,                                 /* left and right trigger */
    LE16(0xFFC0), LE16(0xFFC0),                 /* left stick X, Y: the highest 10 bits */
    LE16(0xFFC0), LE16(0xFFC0),                 /* right stick X, Y */
    0, 0, 0, 0, 0, 0,                           /* unused */
};
// clang-format on

/* Microsoft descriptor "compatible ID": Windows loads its Xbox 360 driver */
// clang-format off
static const __code uint8_t k_x360_msos[] = {
    LE16(40), LE16(0),                          /* length, 32 bits */
    LE16(0x0100),                               /* version 1.00 */
    LE16(0x0004),                               /* kind: compatible ID */
    1,                                          /* number of entries */
    0, 0, 0, 0, 0, 0, 0,
    0, 1,                                       /* for interface 0 */
    'X', 'U', 'S', 'B', '1', '0', 0, 0,         /* compatible ID */
    0, 0, 0, 0, 0, 0, 0, 0,                     /* a second one: none */
    0, 0, 0, 0, 0, 0,
};
// clang-format on
_Static_assert(sizeof k_x360_msos == 40, "length");

// clang-format off
static const __code uint8_t k_x360_rumble_caps[X360_RUMBLE_LEN] = {
    0x00, X360_RUMBLE_LEN,                      /* report ID, length */
    0x00,
    0xFF, 0xFF,                                 /* big and small motor */
    0x00, 0x00, 0x00,
};
// clang-format on

/* ---- answers to the original Xbox's vendor requests ---- */

enum { XID_GAMEPAD = 1, XID_CONTROLLER_S = 2 }; /* type and subtype */
// clang-format off
static const __code uint8_t k_xbox_id[] = {
    16, DESC_XID,
    LE16(0x0100),                               /* version 1.00 */
    XID_GAMEPAD, XID_CONTROLLER_S,
    XBOX_INPUT_LEN, XBOX_RUMBLE_LEN,
    LE16(0xFFFF), LE16(0xFFFF), LE16(0xFFFF), LE16(0xFFFF),     /* other product IDs: none */
};
// clang-format on

// clang-format off
static const __code uint8_t k_xbox_caps[XBOX_INPUT_LEN] = {
    0x00, XBOX_INPUT_LEN,                       /* report ID, length */
    0xFF, 0x00,                                 /* d-pad, Start, Back, sticks pressed; unused */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,         /* pressure of A, B, X, Y, Black, White */
    0xFF, 0xFF,                                 /* left and right trigger */
    LE16(0xFFFF), LE16(0xFFFF),                 /* left stick X, Y */
    LE16(0xFFFF), LE16(0xFFFF),                 /* right stick X, Y */
};
// clang-format on
// clang-format off
static const __code uint8_t k_xbox_rumble_caps[XBOX_RUMBLE_LEN] = {
    0x00, XBOX_RUMBLE_LEN,                      /* report ID, length */
    LE16(0xFFFF), LE16(0xFFFF),                 /* the two rumble motors */
};
// clang-format on

/* ---- answers to GET_REPORT ---- */

/* original Xbox, input, before the first real report: nothing pressed */
// clang-format off
static const __code uint8_t k_xbox_input[XBOX_INPUT_LEN] = {
    0x00, XBOX_INPUT_LEN,                       /* report ID, length */
};
// clang-format on

/* feature: asked for by a PlayStation 3 */
static const __code uint8_t k_feature_ps3[] = {0x21, 0x26, 0x02, 0x0F, 0x00, 0x00, 0x00, 0x00};

/* PS3 and DirectInput, input, before the first real report: nothing pressed */
static const __code uint8_t k_ps3_input[PS3_INPUT_LEN] = {
    0x00, 0x00,             /* buttons */
    0x88,                   /* d-pad */
    0x80, 0x80, 0x80, 0x80, /* sticks in the middle */
};

/* ---- texts ---- */

/* Texts: length in bytes, type, then two bytes per character. The compiler adds a zero character,
 * which is not sent. Its size is that of the two bytes in front, so sizeof(chars) is the right length. */
#define TEXT(name, chars)             \
  static const __code struct {        \
    uint8_t  length, type;            \
    uint16_t text[sizeof(chars) / 2]; \
  } name = {sizeof(chars), DESC_STRING, chars}

/* US English */
static const __code uint8_t s_language[] = {4, DESC_STRING, LE16(0x0409)};

TEXT(s_version, u"BM985ET51V112");
TEXT(s_manufacturer, u"Hunter PC open firmware");
TEXT(s_manufacturer_switch, u"Nintendo Co., Ltd.");
TEXT(s_product_x360, u"Hunter PC dongle (360 mode)");
TEXT(s_product_dinput, u"Hunter PC dongle (DirectInput mode)");
TEXT(s_product_ps3, u"Hunter PC dongle (PS3 mode)");
TEXT(s_product_xbox, u"Hunter PC dongle (Xbox mode)");
TEXT(s_product_switch, u"Pro Controller");
TEXT(s_string4, u"ShanWan    ");
/* The Switch gets the official fixed one; for the other modes see get_serial. */
TEXT(s_serial_switch, u"000000000001");
enum { SERIAL_LENGTH = 18 }; /* 8 characters */
static const __code char k_hex[] = "0123456789ABCDEF";
TEXT(s_update, u"SHAN UPDATA2");
