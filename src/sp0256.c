/*
 * adamcore - General Instrument SP0256 speech processor. See sp0256.h.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A sequencer reads its program as a stream of bits and loads the registers of
 * a filter: six second-order sections in a row, fed with a pulse for each pitch
 * period or, at pitch 0, with noise. A number in the stream has its lowest bit
 * first; only a branch's address is the other way round.
 */

#include "sp0256.h"

#include <string.h>

#define ORIGIN 0x1000     /* where the internal ROM is */
#define UNVOICED 64       /* the period of noise and of silence */

/* The filter coefficients' magnitude, of 512: the SP0250 manual's table of its
 * 128 x 9 ROM, which goes up in even steps from each of these on. */
static int magnitude(int n)
{
    if (n == 0) return 0;
    if (n < 38) return 9 + 8 * (n - 1);
    if (n < 70) return 301 + 4 * (n - 38);
    if (n < 98) return 427 + 2 * (n - 70);
    return 482 + (n - 98);
}

/* The registers hold signed numbers, and one above 0 is a coefficient below it
 * (so B, which has no sign in most sections, is always one that damps). The
 * SP0250 has a sign and a magnitude there; that this chip doesn't shows in the
 * AL2 ROM, whose vowels only have a vowel's resonances this way. */
static int coefficient(uint8_t r)
{
    if (r & 0x80)
        return magnitude(r == 0x80 ? 0x7F : 0x100 - r);
    return -magnitude(r);
}

static unsigned bit(sp0256 *s)
{
    uint32_t at = s->pc++, byte = (at >> 3) - ORIGIN;
    if (byte >= SP0256_ROM_SIZE) /* no speech ROM is connected outside */
        return 0;
    return s->rom[byte] >> (7 - (at & 7)) & 1;
}

static unsigned number(sp0256 *s, int n)
{
    unsigned v = 0;
    int i;
    for (i = 0; i < n; i++)
        v |= bit(s) << i;
    return v;
}

static unsigned address(sp0256 *s, int n)
{
    unsigned v = 0;
    while (n--)
        v = v << 1 | bit(s);
    return v;
}

/* The top n bits of a register, the rest 0; or with the lower ones kept. */
static uint8_t top(sp0256 *s, int n)
{
    return (uint8_t)(number(s, n) << (8 - n));
}

static void set_top(sp0256 *s, uint8_t *r, int n)
{
    *r = (uint8_t)((*r & ((1 << (8 - n)) - 1)) | top(s, n));
}

/* Adds an n-bit signed number to the register, at the given bit. */
static void add(sp0256 *s, uint8_t *r, int n, int at)
{
    int v = (int)number(s, n);
    if (v >> (n - 1))
        v -= 1 << n;
    *r = (uint8_t)(*r + v * (1 << at));
}

static void clear(uint8_t *r, int from)
{
    for (; from < 6; from++)
        r[from] = 0;
}

/* The coefficients of an instruction that loads sections first to 4, and 5
 * where the mode has it. Sections 0-3 have no sign for B: it is negative. */
static void load_sections(sp0256 *s, int first, int fine, int sixth)
{
    int i;
    memset(s->b, 0, sizeof s->b);
    memset(s->f, 0, sizeof s->f);
    for (i = first; i < 5; i++) {
        if (i < 3) {
            s->b[i] = (uint8_t)(top(s, fine ? 6 : 3) >> 1);
            s->f[i] = top(s, fine ? 6 : 5);
        } else if (i == 3) {
            s->b[i] = (uint8_t)(top(s, fine ? 6 : 4) >> 1);
            s->f[i] = top(s, fine ? 7 : 6);
        } else {
            s->b[i] = top(s, fine ? 8 : 7);
            s->f[i] = top(s, fine ? 8 : 6);
        }
    }
    if (sixth) {
        s->b[5] = top(s, 8);
        s->f[5] = top(s, 8);
    }
}

static void add_sections(sp0256 *s, int first, int fine, int sixth)
{
    int i;
    for (i = first; i < 5; i++) {
        if (i < 3) {
            add(s, &s->b[i], fine ? 4 : 3, fine ? 1 : 4);
            add(s, &s->f[i], fine ? 4 : 3, fine ? 2 : 3);
        } else if (i == 3) {
            add(s, &s->b[i], fine ? 4 : 3, fine ? 1 : 3);
            add(s, &s->f[i], fine ? 5 : 4, fine ? 1 : 2);
        } else {
            add(s, &s->b[i], fine ? 5 : 4, fine ? 0 : 1);
            add(s, &s->f[i], fine ? 5 : 4, fine ? 0 : 2);
        }
    }
    if (sixth) {
        add(s, &s->b[5], 5, 0);
        add(s, &s->f[5], 5, 0);
    }
}

/* Runs the program to its next set of parameters, or to its end. */
static void sequence(sp0256 *s)
{
    int budget;
    for (budget = 0; budget < 256; budget++) {
        unsigned first, op;
        uint32_t at;
        int fine, sixth, n, i;

        if (s->halted) {
            if (s->command < 0)
                return;
            s->pc = (uint32_t)(ORIGIN + 2 * s->command) << 3;
            s->command = -1;
            s->halted = 0;
        }
        at = s->pc;
        first = address(s, 4);
        op = address(s, 4);
        fine = s->mode >> 1;
        sixth = s->mode & 1;

        if (op == 0x0) {
            s->pc = at;
            n = (int)number(s, 4);
            s->pc = at + 8;
            if (n)
                s->page = (uint8_t)n;
            else if (s->stack) {
                s->pc = s->stack;
                s->stack = 0;
            } else
                s->halted = 1;
            continue;
        }
        if (op == 0x7 || op == 0xB) {
            uint32_t to = (uint32_t)s->page << 12 | first << 8;
            to |= address(s, 8);
            if (op == 0xB)
                s->stack = (s->pc + 7) & ~7u;
            s->pc = to << 3;
            continue;
        }
        if (op == 0x8) {
            s->prefix = (uint8_t)((first >> 3 & 1) | (first >> 1 & 2));
            s->mode = first & 3;
            continue;
        }

        s->pc = at;
        n = (int)number(s, 4) | s->prefix << 4;
        s->pc = at + 8;
        s->prefix = 0;
        if (n == 0)
            continue;
        s->repeat = n;
        s->amp_step = s->pitch_step = 0;

        switch (op) {
        case 0x1:
            s->amp = top(s, 8);
            s->pitch = top(s, 8);
            for (i = 0; i < 6; i++) {
                s->b[i] = top(s, 8);
                s->f[i] = top(s, 8);
            }
            if (sixth) {
                s->amp_step = top(s, 8);
                s->pitch_step = top(s, 8);
            }
            break;
        case 0x2: case 0x4: case 0xC:
            s->amp = top(s, 6);
            s->pitch = top(s, 8);
            load_sections(s, op == 0x4 ? 3 : 0, fine, sixth);
            break;
        case 0x3: case 0x5: case 0xA:
            s->amp = top(s, 6);
            if (op == 0x5)
                s->pitch = top(s, 8);
            for (i = 0; i < 3; i++)
                set_top(s, &s->f[i], fine ? 6 : 5);
            if (!sixth)
                s->b[5] = s->f[5] = 0;
            break;
        case 0x6:
            s->amp = top(s, 6);
            set_top(s, &s->f[3], fine ? 7 : 6);
            set_top(s, &s->f[4], fine ? 8 : 6);
            if (sixth)
                s->f[5] = top(s, 8);
            else
                s->b[5] = s->f[5] = 0;
            break;
        case 0x9: case 0xD:
            add(s, &s->amp, 4, 2);
            add(s, &s->pitch, 5, 0);
            add_sections(s, op == 0xD ? 3 : 0, fine, sixth);
            break;
        case 0xE:
            s->amp = top(s, 6);
            s->pitch = top(s, 8);
            break;
        default: /* 0xF, a pause */
            s->amp = s->pitch = 0;
            clear(s->b, 0);
            clear(s->f, 0);
        }
        if (op == 0x2 || op == 0x3) {
            s->amp_step = (uint8_t)number(s, 5);
            s->pitch_step = (uint8_t)number(s, 5);
        }
        return;
    }
    s->halted = 1; /* a program that only jumps about */
    s->stack = 0;
}

/* A period is over. After its program's end the chip goes on with the sound it
 * is making: the data sheet has every utterance end in a pause for this. */
static void next_period(sp0256 *s)
{
    if (s->repeat > 0)
        s->repeat--;
    if (s->repeat > 0) {
        s->amp = (uint8_t)(s->amp + s->amp_step);
        s->pitch = (uint8_t)(s->pitch + s->pitch_step);
    } else
        sequence(s);
    s->left = s->pitch ? s->pitch : UNVOICED;
    s->start = 1;
}

int sp0256_sample(sp0256 *s)
{
    int32_t v, a;
    int i;
    if (!s->fitted)
        return 0;
    if (s->left <= 0)
        next_period(s);
    s->left--;

    a = (s->amp & 0x1F) << (s->amp >> 5);
    if (s->pitch)
        v = s->start ? a : 0;
    else {
        /* How the chip makes its noise isn't documented; any will do. */
        s->noise = s->noise >> 1 ^ (s->noise & 1 ? 0x14000u : 0);
        v = s->noise & 1 ? a : -a;
    }
    s->start = 0;

    for (i = 0; i < 6; i++) { /* 1 / (1 - 2F z^-1 - B z^-2) */
        v += (2 * coefficient(s->f[i]) * s->z1[i] +
              coefficient(s->b[i]) * s->z2[i]) / 512;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        s->z2[i] = s->z1[i];
        s->z1[i] = v;
    }
    return v > SP0256_PEAK ? SP0256_PEAK : v < -SP0256_PEAK ? -SP0256_PEAK : (int)v;
}

void sp0256_reset(sp0256 *s)
{
    int fitted = s->fitted;
    memset((char *)s + sizeof s->rom, 0, sizeof *s - sizeof s->rom);
    s->fitted = fitted;
    s->page = 1;
    s->halted = 1;
    s->command = -1;
    s->noise = 1;
}

int sp0256_set_rom(sp0256 *s, const uint8_t *rom, int size)
{
    int i, order;
    s->fitted = 0;
    sp0256_reset(s);
    if (!rom || size != SP0256_ROM_SIZE)
        return 0;
    for (order = 0; order < 2; order++) {
        for (i = 0; i < SP0256_ROM_SIZE; i++) {
            uint8_t v = rom[i];
            if (order) {
                v = (uint8_t)(v >> 4 | v << 4);
                v = (uint8_t)((v >> 2 & 0x33) | (v & 0x33) << 2);
                v = (uint8_t)((v >> 1 & 0x55) | (v & 0x55) << 1);
            }
            s->rom[i] = v;
        }
        /* each of the 64 sounds starts with a jump */
        for (i = 0; i < 64 && (s->rom[2 * i] & 0x0F) == 0x7; i++)
            ;
        if (i == 64)
            return s->fitted = 1;
    }
    return 0;
}

void sp0256_load(sp0256 *s, uint8_t address)
{
    if (s->fitted)
        s->command = address;
}

int sp0256_standby(const sp0256 *s)
{
    return !s->fitted || (s->halted && s->command < 0);
}

int sp0256_full(const sp0256 *s)
{
    return s->fitted && s->command >= 0;
}
