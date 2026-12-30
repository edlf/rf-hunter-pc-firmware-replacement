/* SPDX-License-Identifier: GPL-3.0-only */
/* The first code after the bootloader: memory, pins, clocks, the chip's ID, the round timer. Then main_program.
 * Interrupts are off here.
 *
 * Nobody knows what most of these registers do, so they only have their address as a name (see registers.h).
 * The values and their order are those of the official firmware. */
#include "hunter106.h"

#define REG(at) static __sfr __at(0x##at) R##at;
/* an address means another register on page 0 than on page 1 */
// clang-format off
REG(80) REG(84) REG(87) REG(88) REG(8B) REG(8F) REG(90) REG(91) REG(92) REG(93) REG(97) REG(98) REG(A0) REG(A1) REG(A2) REG(A3) REG(A5)
REG(B0) REG(B1) REG(B2) REG(B3) REG(BC) REG(BD) REG(BE) REG(BF) REG(C0) REG(C8) REG(D8)
REG(E1) REG(E2) REG(E3) REG(E4) REG(E5) REG(E8) REG(F1) REG(F2) REG(F3) REG(F4) REG(F5) REG(F8) REG(F9) REG(FA) REG(FB) REG(FC) REG(FD) REG(FE)
    // clang-format on

    /* The variables in external RAM hold rubbish after power-on. (0x8000-0x80FF: USB buffers) */
    static void clear_memory(void) {
  __xdata uint8_t* byte = (__xdata uint8_t*)0x8100;

  do {
    *byte++ = 0;
  } while (byte != (__xdata uint8_t*)0x8800);
}

static void pins_and_clocks(void) {
  SFR_PAGE = 0;
  R80 = 0xFF;
  RE1 = 0x32;
  RE2 = 0x01;
  RE3 = 0x01;
  R90 = 0x7F;
  R91 = 0x84;
  R92 = 0x40;
  R93 = 0x40;
  RA0 = 0xFF;
  RA1 = 0xFF;
  RA2 = 0;
  RA3 = 0;
  RA5 = 0;
  RB0 = 0x0B;
  RB1 = 0xF4;
  RB2 = 0x0B;
  RB3 = 0x08;
  SFR_PAGE = 1;
  RF8 = 0xFF;
  RF9 = 0x3F;
  RFA = 0xC0;
  RFB = 0;
  RFD = 0;
  RFC = 0;
  RFE = 0;
  SFR_PAGE = 0;
  R87 = 0;
  SFR_PAGE = 1;
  R84 = 0;
  RB0 = 0;
  RC0 = 0;
  RC8 = 0;
  RD8 = 0;
  R8F = 0;
  R8B = 0;
  SFR_PAGE = 0;
  R88 = 0;
  R98 = 0;
  RC0 = 0;
  RC8 = 0;
  RE8 = 0;
  RF8 = 0;
  RBC = 0;
  RBD = 0;
  RBE = 0;
  RBF = 0;
}

/* Read through the flash registers. */
void read_chip_id(void) {
  uint8_t i;

  SFR_PAGE = 1;
  for (i = 0; i < 4; i++) {
    FLASH_HI = 0;
    FLASH_LO = 0x50 + i;
    FLASH_CMD = FLASH_READ_1;
    FLASH_CMD = FLASH_READ_2;
    // clang-format off
        __asm
            nop                 ; 15 cycles, as in the official firmware, which
            nop                 ; does not look at the done bit
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
            nop
        __endasm;
    // clang-format on
    g_chip_id[i] = FLASH_DATA;
    FLASH_CMD &= (uint8_t)~FLASH_DONE;
  }
  SFR_PAGE = 0;
}

static void start_2(void) {
  pins_and_clocks();
  clear_memory();
  read_chip_id();

  R84 = 0x03; /* the clock */
  R97 = 0;
  WATCHDOG = 0;

  SFR_PAGE = 1; /* a round every 8 ms (not measured) */
  RE5 = 0x0B;
  RE4 = 0xB6;
  RF5 = 0x06;
  RF4 = 0x96;
  RE1 = 0x71;
  RE2 = 0;
  RE3 = 0;
  RF1 = 0x70;
  RF2 = 0;
  RF3 = 0;
  SFR_PAGE = 0;
  main_program();
}

/* The bootloader jumps to 0x0A00, which jumps here. */
void start(void) __naked {
  // clang-format off
    __asm
        clr     _SFR_PAGE
        mov     r0,#0x7F        ; clear internal RAM
        clr     a
    00001$:
        mov     @r0,a
        djnz    r0,00001$
        mov     sp,#0x9F
        ljmp    _start_2
    __endasm;
  // clang-format on
}
