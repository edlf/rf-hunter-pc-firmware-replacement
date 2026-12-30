/* SPDX-License-Identifier: GPL-3.0-only */
/* 2.4 GHz link to the controller: an LT8900-family radio chip on bit-banged SPI, channel hopping, and three
 * states, one step per round (radio_tick):
 *
 *   search     sends a beacon until a controller answers
 *   confirm    tells the controller it was heard
 *   connected  polls the controller for its buttons and sticks */
#include "hunter106.h"

/* ---- pins and timer ---- */

static __sbit __at(0x80) PIN_MISO;
static __sbit __at(0x81) PIN_MOSI;
static __sbit __at(0x84) PIN_SCK;
static __sbit __at(0x85) PIN_SS;          /* 0 = selected */
static __sbit __at(0x92) PIN_RADIO_RESET; /* 0 = reset */
static __sbit __at(0x96) PIN_PKT;         /* 1 = packet sent or received */

#define NOP() __asm__("nop")

#define TIMER_START(stop, ticks)     \
  do {                               \
    SFR_PAGE = 1;                    \
    TIMER_CTL = (stop);              \
    TIMER_LIMIT_HI = (ticks) >> 8;   \
    TIMER_LIMIT_LO = (ticks) & 0xFF; \
    TIMER_CTL = TIMER_RUN;           \
    TIMER_COUNT_A = 0;               \
    TIMER_COUNT_B = 0;               \
  } while (0)

static void timer_wait(void) {
  while (!(TIMER_CTL & TIMER_DONE));
  SFR_PAGE = 0;
}

/* Time between two steps on the SPI bus. The NOPs here and below keep every step at least as long as in the
 * official firmware, whose timing is known to work (test_radio.py ... timing). */
#define NOP2() \
  NOP();       \
  NOP()
#define NOP4() \
  NOP2();      \
  NOP2()
#define SPI_DELAY()        \
  do {                     \
    uint8_t passes = 0;    \
    do {                   \
      passes++;            \
    } while (passes != 6); \
    NOP4();                \
  } while (0)

/* A short wait. */
static void wait(uint8_t passes) {
  do {
    SFR_PAGE = 1;
    WATCHDOG = 0;
    SFR_PAGE = 0;
    NOP4();
    NOP4();
    NOP4();
    NOP4();
    NOP();
  } while (--passes);
}

/* ---- SPI ----
 * The master changes MOSI while SCK is high, and the chip reads it at the falling edge. */

static void spi_write(uint8_t value) {
  uint8_t i = 8;

  NOP4();
  NOP4();
  NOP4();
  NOP(); /* between bytes */
  do {
    PIN_SCK = 1;
    NOP();
    if (value & 0x80) {
      PIN_MOSI = 1;
    } else {
      PIN_MOSI = 0;
    }
    value <<= 1;
    SPI_DELAY();
    NOP4();
    PIN_SCK = 0;
    SPI_DELAY();
    NOP2();
    NOP();
  } while (--i);
}

static uint8_t spi_read(void) {
  uint8_t i = 8, value = 0;

  NOP4();
  NOP4();
  NOP4();
  NOP();
  do {
    PIN_SCK = 1; /* the chip puts out the next bit here */
    value <<= 1;
    SPI_DELAY();
    NOP4();
    NOP2();
    PIN_SCK = 0;
    SPI_DELAY();
    NOP();
    if (PIN_MISO) {
      value |= 1;
    }
    NOP4();
    NOP();
  } while (--i);
  return value;
}

static void spi_open(void) {
  PIN_SS = 0;
  SPI_DELAY();
}

static void spi_close(void) {
  NOP4();
  NOP4();
  PIN_SS = 1;
  SPI_DELAY();
  NOP4();
  NOP4();
  NOP2();
}

/* ---- radio chip ---- */

/* the registers used here */
enum {
  REG_RF = 7,     /* RF_*, and the channel in bits 6 to 0; 0 = idle */
  REG_SYNC0 = 36, /* sync word, low 16 bits */
  REG_SYNC3 = 39, /* sync word, high 16 bits */
  REG_PKT_CFG = 41,
  REG_STATUS = 48,
  REG_FIFO = 50,
  REG_FIFO_PTR = 52
};
enum { REG_READ = 0x80 }; /* added to the number */
enum { RF_SEND = 0x100, RF_RECEIVE = 0x080 };
#define PKT_CFG 0xB000          /* CRC, scrambling, length byte; these three are too large for an enum in SDCC */
#define PKT_CFG_AUTO_ACK 0xB800 /* and automatic acknowledge */
#define STATUS_ERRORS 0xC000    /* CRC, FEC */

static void reg_write(uint8_t reg, uint16_t value) {
  spi_open();
  spi_write(reg);
  spi_write(value >> 8);
  spi_write(value);
  spi_close();
}

static uint16_t reg_read(uint8_t reg) {
  uint8_t hi, lo;

  spi_open();
  spi_write(reg | REG_READ);
  SPI_DELAY();
  hi = spi_read();
  SPI_DELAY();
  lo = spi_read();
  SPI_DELAY();
  spi_close();
  return (uint16_t)hi << 8 | lo;
}

enum { UNCHECKED = 0x40 }; /* setup_is_good leaves these out */

/* Register setup, in this order. The values are those of the official firmware. "Unknown": open drivers for this
 * chip family have no name for it. */
// clang-format off
static const __code struct { uint8_t reg; uint16_t value; } k_setup[] = {
    { 0 | UNCHECKED,        0x6FE0 },  /* unknown */
    { 1 | UNCHECKED,        0x5681 },  /* unknown */
    { 2,                    0x6617 },  /* unknown */
    { 4,                    0xB1A0 },  /* unknown */
    { 5,                    0xC000 },  /* unknown */
    { REG_RF,               0x0030 },  /* off, channel 48 */
    { 8,                    0x6C90 },  /* unknown */
    { 9,                    0x1840 },  /* transmitter: current 1, gain 0 */
    { 10 | UNCHECKED,       0x7FFD },  /* bit 0: crystal oscillator on */
    { 11,                   0x0008 },  /* bit 8 clear: signal strength (RSSI) on */
    { 12 | UNCHECKED,       0x0000 },  /* unknown */
    { 13,                   0x48BD },  /* unknown */
    { 22,                   0x00FF },  /* unknown */
    { 23 | UNCHECKED,       0x8005 },  /* bit 2: calibrate the oscillator (VCO) before each packet */
    { 24,                   0x0067 },  /* unknown */
    { 25 | UNCHECKED,       0x1659 },  /* unknown */
    { 26,                   0x19E0 },  /* unknown */
    { 27,                   0x1300 },  /* bits 5..0: fine tuning of the crystal, none */
    { 28 | UNCHECKED,       0x1800 },  /* unknown */
    { 32,                   0x0820 },  /* packets: 1 byte preamble, 32-bit sync word, 4-bit trailer, FEC 2/3 */
    { 33,                   0x63C7 },  /* delays for switching the oscillator and transmitter */
    { 34,                   0x2000 },  /* delays before a packet is sent */
    { 35,                   0x0380 },  /* bits 11..8: 3 attempts with automatic acknowledge */
    { REG_SYNC0,            0x4231 },  /* sync word: replaced before the first packet */
    { 37,                   0x8675 },  /* only for a sync word of 48 or 64 bits */
    { 38,                   0x9A0B },  /* the same */
    { REG_SYNC3,            0xDCCF },  /* sync word: replaced before the first packet */
    { 40,                   0x4401 },  /* FIFO counts as empty at 8, full at 16; wrong bits in the sync word: 1 */
    { REG_PKT_CFG,          PKT_CFG },
    { 42,                   0xFDB0 },  /* bits 7..0: how long to wait for an acknowledge */
    { 43,                   0x000F },  /* scan of the signal strength: not used */
    { REG_FIFO | UNCHECKED, 0x0000 },
};
// clang-format on
enum { SETUP_COUNT = sizeof k_setup / sizeof k_setup[0] };

static void setup_write(void) {
  uint8_t i;

  for (i = 0; i != SETUP_COUNT; i++) {
    reg_write(k_setup[i].reg & (uint8_t)~UNCHECKED, k_setup[i].value);
  }
}

static uint8_t setup_is_good(void) {
  uint8_t i, good = 1;

  for (i = 0; i != SETUP_COUNT; i++) {
    if (!(k_setup[i].reg & UNCHECKED) && reg_read(k_setup[i].reg) != k_setup[i].value) {
      good = 0;
    }
  }
  return good;
}

static void radio_idle(void) {
  reg_write(REG_RF, 0);
}

static void fifo_clear(void) {
  reg_write(REG_FIFO_PTR, 0x8080); /* both FIFO pointers: sending and receiving */
}

/* Sync words: a fixed one for pairing, and after that one from the dongle's ID. */
static void set_pairing_syncword(void) {
  reg_write(REG_SYNC0, 0x3398);
  reg_write(REG_SYNC3, 0xBE66);
}

static void set_bound_syncword(void) {
  reg_write(REG_SYNC0, (uint16_t)g_dongle_id[1] << 8 | g_dongle_id[0]);
  reg_write(REG_SYNC3, (uint16_t)g_dongle_id[2] << 8 | 0x66);
}

/* Sends g_packet. */
static void send(uint8_t len, uint16_t pkt_cfg) {
  uint8_t i;

  spi_open();
  spi_write(REG_FIFO);
  spi_write(len);
  for (i = 0; i != len; i++) {
    spi_write(g_packet.bytes[i]);
  }
  SPI_DELAY();
  spi_close();

  reg_write(REG_PKT_CFG, pkt_cfg);
  reg_write(REG_RF, RF_SEND | g_channel);
  wait(5);
  while (!PIN_PKT);
}

/* ---- packets: see radio_packets.h ---- */

enum { PAIRING_CHANNEL = 76 };

static void packet_header(uint8_t type) {
  g_packet.header.dongle_id[0] = g_dongle_id[0];
  g_packet.header.dongle_id[1] = g_dongle_id[1];
  g_packet.header.dongle_id[2] = g_dongle_id[2];
  g_packet.header.mark = PACKET_MARK;
  g_packet.header.type = type;
}

/* The controller's lights show the mode, in the order of the MODE_ numbers; the fifth has two. */
static uint8_t lights(void) {
  switch (g_mode) {
    case MODE_X360:
      return LIGHTS_ON | LIGHT_1;
    case MODE_DINPUT:
      return LIGHTS_ON | LIGHT_2;
    case MODE_SWITCH:
      return LIGHTS_ON | LIGHT_3;
    case MODE_PS3:
      return LIGHTS_ON | LIGHT_4;
    default:
      return LIGHTS_ON | LIGHT_1 | LIGHT_4;
  }
}

/* Sends the packet of the current state and waits for the answer: 1 if one of the right
 * length and type came, for this dongle and without errors. It is then in g_packet. */
static uint8_t exchange(uint8_t len, uint8_t answer_len, uint8_t answer_type) {
  const uint8_t  poll = answer_type == PACKET_POLL;
  uint8_t        i, length;
  const uint16_t pkt_cfg = poll ? PKT_CFG_AUTO_ACK : PKT_CFG;

  send(len, pkt_cfg);
  wait(poll ? 100 : 10);

  radio_idle();
  fifo_clear();
  reg_write(REG_PKT_CFG, pkt_cfg);
  reg_write(REG_RF, RF_RECEIVE | g_channel);
  wait(3);
  if (poll) {
    TIMER_START(0, 0x0464);
  } else {
    TIMER_START(0, 0x039A);
  }
  SFR_PAGE = 0;
  while (!PIN_PKT) {
    SFR_PAGE = 1;
    if (TIMER_CTL & TIMER_DONE) {
      TIMER_CTL = 0;
      SFR_PAGE = 0;
      if (poll) {
        radio_idle();
      }
      return 0;
    }
    SFR_PAGE = 0;
  }

  if (reg_read(REG_STATUS) & STATUS_ERRORS) {
    return 0;
  }
  spi_open();
  spi_write(REG_FIFO | REG_READ);
  length = spi_read();
  for (i = 0; i != answer_len; i++) {
    g_packet.bytes[i] = spi_read();
  }
  SPI_DELAY();
  spi_close();

  if (length != answer_len || g_packet.header.mark != PACKET_MARK || g_packet.header.dongle_id[2] != g_dongle_id[2] ||
      g_packet.header.dongle_id[1] != g_dongle_id[1] || g_packet.header.dongle_id[0] != g_dongle_id[0] || g_packet.header.type != answer_type) {
    return 0;
  }
  return 1;
}

/* ---- connection ---- */

#define LINK_SET(state) (g_link = (g_link & 0xF0) | (state))
#define LINK_STEP(state) (g_link = (g_link & 0xF8) | (state)) /* LINK_LOST stays as it is */

/* Looks for a controller on a fixed channel. One that already knows this dongle needs no confirmation. */
static void tick_search(void) {
  const uint8_t type = (g_link & LINK_LOST) ? PACKET_BEACON_LOST : PACKET_BEACON;

  set_pairing_syncword();
  g_channel = PAIRING_CHANNEL;
  radio_idle();
  fifo_clear();
  packet_header(type);
  g_packet.beacon.hop_lfsr[0] = g_hop_lfsr[0];
  g_packet.beacon.hop_lfsr[1] = g_hop_lfsr[1];
  g_packet.beacon.hop_lfsr[2] = g_hop_lfsr[2];
  g_packet.beacon.zero = 0;
  if (exchange(sizeof(struct beacon), sizeof(struct beacon_answer), type)) {
    g_controller_id0 = g_packet.beacon_answer.controller_id[0];
    /* the first controller that answers is the only one until the next start */
    if (!(g_controller_id[0] | g_controller_id[1] | g_controller_id[2] | g_controller_id[3])) {
      g_controller_id[0] = g_packet.beacon_answer.controller_id[0];
      g_controller_id[1] = g_packet.beacon_answer.controller_id[1];
      g_controller_id[2] = g_packet.beacon_answer.controller_id[2];
      g_controller_id[3] = g_packet.beacon_answer.controller_id[3];
    }
    if (g_controller_id[0] == g_packet.beacon_answer.controller_id[0] && g_controller_id[1] == g_packet.beacon_answer.controller_id[1] &&
        g_controller_id[2] == g_packet.beacon_answer.controller_id[2] && g_controller_id[3] == g_packet.beacon_answer.controller_id[3]) {
      if (g_packet.beacon_answer.is_new[0] | g_packet.beacon_answer.is_new[1] | g_packet.beacon_answer.is_new[2]) {
        LINK_STEP(LINK_CONFIRM);
      } else {
        LINK_SET(LINK_CONNECTED);
      }
      return;
    }
  }
  input_neutral();
}

/* Both sides confirm, then use the dongle's own sync word. */
static void tick_confirm(void) {
  g_channel = PAIRING_CHANNEL;
  set_pairing_syncword();
  radio_idle();
  fifo_clear();
  packet_header(PACKET_CONFIRM);
  g_packet.confirm.pattern[0] = CONFIRM_PATTERN;
  g_packet.confirm.pattern[1] = CONFIRM_PATTERN;
  g_packet.confirm.pattern[2] = CONFIRM_PATTERN;
  g_packet.confirm.controller_id0 = g_controller_id0;
  g_packet.confirm.hop_lfsr_low = g_hop_lfsr[2];
  if (exchange(sizeof(struct confirm), sizeof(struct confirm_answer), PACKET_CONFIRM_ANSWER) &&
      (g_packet.confirm_answer.pattern[0] | g_packet.confirm_answer.pattern[1] | g_packet.confirm_answer.pattern[2]) == CONFIRM_PATTERN) {
    set_bound_syncword();
    LINK_SET(LINK_CONNECTED);
    g_no_input_yet = 1;
  } else {
    LINK_STEP(LINK_SEARCH);
  }
}

/* lost rounds in a row, then search again: 1.6 seconds, or 4 rounds just after the confirmation */
enum { MAX_MISSES = 200, MAX_MISSES_AT_FIRST = 3 };

/* Asks for the controls, on a new channel each time. */
static void tick_connected(void) {
  radio_idle();
  fifo_clear();
  packet_header(PACKET_POLL);
  g_packet.poll.lights = lights();
  g_packet.poll.rumble_big = (g_rumble_big & 0x80) ? 0xFF : g_rumble_big << 1;
  g_packet.poll.rumble_small = g_rumble_small;
  g_packet.poll.controller_id0 = g_controller_id0;
  g_packet.poll.hop_lfsr_low = g_hop_lfsr[2] & 0xFD;
  if (exchange(sizeof(struct poll), sizeof(struct controller_input), PACKET_POLL)) {
    input_unpack();
    g_no_input_yet = 0;
    g_misses = 0;
    LINK_SET(LINK_CONNECTED);
    return;
  }
  if (++g_misses > (g_no_input_yet ? MAX_MISSES_AT_FIRST : MAX_MISSES)) {
    g_misses = 0;
    g_channel = 0;
    LINK_SET(LINK_SEARCH | LINK_LOST);
  }
}

/* Next channel: 3 to 73, from a 24-bit shift register that the controller also has. */
void radio_hop(void) {
  const uint8_t carry = g_hop_lfsr[2] & 1;
  uint8_t       channel;

  if (carry) {
    g_hop_lfsr[0] ^= 0x80;
    g_hop_lfsr[2] ^= 0x05;
  }
  g_hop_lfsr[2] = g_hop_lfsr[2] >> 1 | (uint8_t)(g_hop_lfsr[1] << 7);
  g_hop_lfsr[1] = g_hop_lfsr[1] >> 1 | (uint8_t)(g_hop_lfsr[0] << 7);
  g_hop_lfsr[0] >>= 1;
  if (carry) {
    g_hop_lfsr[0] |= 0x80;
  }

  channel = g_hop_lfsr[2] & 0x7F;
  if (channel >= 74) {
    channel -= 74;
  }
  if (channel < 3) {
    channel += 3;
  }
  g_channel = channel;
}

/* One exchange with the controller, once per round. */
void radio_tick(void) {
  SFR_PAGE = 0;
  if (g_link & LINK_SEARCH) {
    tick_search();
  } else if (g_link & LINK_CONFIRM) {
    tick_confirm();
  } else if (g_link & LINK_CONNECTED) {
    tick_connected();
  } else {
    g_link |= LINK_SEARCH;
  }
}

void radio_init(void) {
  uint8_t tries = 11;

  do {
    SFR_PAGE = 0;
    PIN_RADIO_RESET = 0;
    TIMER_START(TIMER_STOP, 0x0753);
    timer_wait();
    PIN_RADIO_RESET = 1;
    TIMER_START(TIMER_STOP, 0x0EA4);
    timer_wait();
    setup_write();
    TIMER_START(TIMER_STOP, 0x0EA4);
    timer_wait();
    SFR_PAGE = 1;
    TIMER_CTL = TIMER_STOP;
    TIMER_LIMIT_HI = 0x05;
    TIMER_LIMIT_LO = 0xDB;
    SFR_PAGE = 0;
  } while (!setup_is_good() && --tries);

  radio_idle();
  g_link = (g_link & 0xC0) | 0x20 | LINK_LOST | LINK_SEARCH;
  set_pairing_syncword();
  g_misses = 0;
  g_channel = 0;
  g_hop_lfsr[0] = g_dongle_id[0];
  g_hop_lfsr[1] = g_dongle_id[1];
  g_hop_lfsr[2] = g_dongle_id[2];
  fifo_clear();
  radio_idle();
}
