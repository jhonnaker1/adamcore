/*
 * adamcore - Coleco's ADAMLink modem, ports $5E and $5F
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ADAMCORE_ADAMLINK_H
#define ADAMCORE_ADAMLINK_H

#include "adamcore.h"

typedef struct {
    adamcore_modem_ops ops; /* send == NULL: no card */
    void *ud;
    int bps;                /* the speed of a clock divided by 64 */

    /* the 8251 */
    uint8_t expect;         /* what port $5F takes next: ADAMLINK_* */
    uint8_t mode, command;
    int rx;                 /* a byte received and not read, or -1 */
    uint8_t rx_last;        /* what the data port reads without one */
    uint64_t tx_end;        /* when the last byte is out, in clocks */
    uint64_t rx_next;       /* when another can have come in */

    /* the line */
    uint8_t closed;         /* the relay is */
    uint8_t in_use;         /* off the hook, through the pulses of a dialled number */
    uint8_t pulses;         /* of the digit being dialled */
    uint8_t digits, dialled; /* in number, and when the host was told */
    uint64_t since;         /* when the relay last moved */
    char number[ADAMCORE_MODEM_DIGITS + 1];
} adamlink;

enum { ADAMLINK_MODE, ADAMLINK_SYNC2, ADAMLINK_SYNC1, ADAMLINK_COMMAND };

/* Now is the Z80's clock count, at clock Hz; reg 0 is port $5E, 1 port $5F. */
void adamlink_reset(adamlink *u, uint64_t now);
uint8_t adamlink_read(adamlink *u, int reg, uint64_t now, uint32_t clock);
void adamlink_write(adamlink *u, int reg, uint8_t v, uint64_t now, uint32_t clock);
/* Once a frame: time goes by on the line too. */
void adamlink_run(adamlink *u, uint64_t now, uint32_t clock);

#endif
