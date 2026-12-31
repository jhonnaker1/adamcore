/*
 * adamcore - General Instrument SP0256 speech processor
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The speech half of Eve Electronics' SS-CC card, and all of the ADAM Speech
 * Synthesizer, with the AL2 ROM: 59 sounds of English and five pauses. Chip
 * model only: machine.c runs it and psg.c mixes it. How it is known is in
 * PROVENANCE.md.
 */

#ifndef ADAMCORE_SP0256_H
#define ADAMCORE_SP0256_H

#include <stdint.h>

#define SP0256_ROM_SIZE 2048
#define SP0256_PEAK 4095
#define SP0256_RATE 10000 /* samples a second: 3.12 MHz / 312 */

typedef struct {
    uint8_t rom[SP0256_ROM_SIZE]; /* first bit of the stream in bit 7 */
    int fitted;

    /* the sequencer */
    uint32_t pc;    /* in bits */
    uint32_t stack; /* in bits; 0 is empty */
    uint8_t page, mode, prefix;
    uint8_t halted;
    int command;    /* the address waiting to be spoken, or -1 */

    /* the filter's registers */
    uint8_t amp, pitch, amp_step, pitch_step;
    uint8_t b[6], f[6];
    int repeat;     /* periods still to play, this one included */

    /* the filter */
    int left;       /* samples left of this period */
    int start;      /* this sample is the period's first */
    uint32_t noise;
    int32_t z1[6], z2[6];
} sp0256;

/* Takes the chip's ROM, in either order of the bits in a byte; both are
 * around. 0 if it is not one, and the chip is then not fitted. */
int sp0256_set_rom(sp0256 *s, const uint8_t *rom, int size);

/* Stops it, and forgets what it was to say. */
void sp0256_reset(sp0256 *s);

/* ALD: speak from this address next. */
void sp0256_load(sp0256 *s, uint8_t address);

/* SBY: it has finished, and nothing waits. */
int sp0256_standby(const sp0256 *s);

/* LRQ: a sound waits, and there is no room for another. */
int sp0256_full(const sp0256 *s);

/* The next sample, within +-SP0256_PEAK. The chip's converter has only 7 bits;
 * which of the filter's it takes isn't documented, so all are here. */
int sp0256_sample(sp0256 *s);

#endif
