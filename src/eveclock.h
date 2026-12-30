/*
 * adamcore - the 8255 and the clock of Eve Electronics' SS-CC card, ports $48-$4B
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ADAMCORE_EVECLOCK_H
#define ADAMCORE_EVECLOCK_H

#include "adamcore.h"
#include "sp0256.h"

#define EVECLOCK_DIGITS 13

typedef struct {
    adamcore_clock_ops ops; /* get == NULL: no card */
    void *ud;
    sp0256 speech;
    uint8_t mode, a, b, c;  /* the 8255: its mode and output latches */
    int h12;                /* the clock counts to 12, not to 24 */
    int wday;               /* the weekday a program counts from, 0 Sunday */
    int wday_digit;         /* the one it is setting, or -1 */
    int setting;            /* digits[] is no date yet: more is to come */
    uint8_t digits[EVECLOCK_DIGITS]; /* held for reading, or being set */
} eveclock;

/* The console's reset, which the 8255 sees; the clock goes on. */
void eveclock_reset(eveclock *k);
uint8_t eveclock_read(eveclock *k, int port); /* port 0-3: $48-$4B */
void eveclock_write(eveclock *k, int port, uint8_t v);

#endif
