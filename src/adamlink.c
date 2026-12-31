/*
 * adamcore - Coleco's ADAMLink modem
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * An Intel 8251 with a 300 baud modem behind it:
 *
 *    $5E  data
 *    $5F  written: after a reset the mode (bits 0-1 the clock's divider: 1, 16
 *         or 64, or 00 for synchronous use, which one or two characters follow;
 *         2-3 the character's length less 5, 4 parity, 6-7 the stop bits), then
 *         commands (bit 0 transmitter on, 1 DTR, 2 receiver on, 3 break, 5 RTS,
 *         6 reset: the mode is next)
 *         read: status. Bit 0 a byte can be written, 1 one can be read, 2 the
 *         transmitter is empty, 7 (data set ready) there is a carrier
 *
 * DTR is the telephone's hook. There is no dialler: programs open and close the
 * line as a rotary telephone does, 60 ms open and 40 ms closed for each pulse,
 * ten for a 0, and some 0.8 s from one digit to the next. So the number is
 * counted here, and the host is told it when no more digits come. A line open
 * for longer has been hung up.
 *
 * No synchronous use, and no errors, as for the serial cards (usart2651.c). What
 * RTS does on the card isn't known (programs turn it off for a moment when they
 * take the line), nor a break, and neither is passed on.
 *
 * How it is known is in PROVENANCE.md.
 */

#include "adamlink.h"

#define TX_ON 0x01
#define DTR   0x02
#define RX_ON 0x04
#define RESET 0x40

/* The line's times, in milliseconds. */
#define PULSE_MIN  20   /* shorter: the chip was set up again */
#define PULSE_MAX  200  /* longer: it has been hung up */
#define DIGIT_GAP  250  /* closed for so long: the digit is complete */
#define NUMBER_GAP 2500 /* and the number */

static uint64_t ms(uint32_t clock, unsigned n)
{
    return (uint64_t)clock * n / 1000;
}

/* The clocks a character takes on the line. */
static uint64_t char_time(const adamlink *u, uint32_t clock)
{
    static const uint8_t stop[4] = { 2, 2, 3, 4 }; /* in halves; 00 isn't valid */
    unsigned half_bits = 2 * (1 + 5 + ((u->mode >> 2) & 3) + ((u->mode >> 4) & 1))
                         + stop[u->mode >> 6];
    unsigned bps = (unsigned)u->bps * ((u->mode & 3) == 2 ? 4 : 1);
    return (uint64_t)clock * half_bits / (2 * bps);
}

static int carrier(const adamlink *u)
{
    return u->in_use && u->dialled && u->ops.carrier(u->ud);
}

static void hang_up(adamlink *u)
{
    int told = u->dialled;
    u->in_use = u->pulses = u->digits = u->dialled = 0;
    u->number[0] = 0;
    if (told)
        u->ops.hang_up(u->ud);
}

/* What has happened by now, the relay not having moved. */
static void pass(adamlink *u, uint64_t now, uint32_t clock)
{
    uint64_t gap = now - u->since;
    if (!u->in_use)
        return;
    if (!u->closed) {
        if (gap > ms(clock, PULSE_MAX))
            hang_up(u);
        return;
    }
    if (u->pulses && gap > ms(clock, DIGIT_GAP)) {
        if (u->pulses <= 10 && u->digits < ADAMCORE_MODEM_DIGITS) {
            u->number[u->digits++] = (char)('0' + u->pulses % 10);
            u->number[u->digits] = 0;
        }
        u->pulses = 0;
    }
    if (u->digits != u->dialled && gap > ms(clock, NUMBER_GAP)) {
        u->dialled = u->digits;
        u->ops.dial(u->ud, u->number);
    }
}

static void relay(adamlink *u, int closed, uint64_t now, uint32_t clock)
{
    pass(u, now, clock);
    if (closed == u->closed)
        return;
    if (closed) {
        if (!u->in_use)
            u->in_use = 1;
        else if (now - u->since >= ms(clock, PULSE_MIN) && u->pulses < 255
                 && !carrier(u))
            u->pulses++;
    }
    u->closed = (uint8_t)closed;
    u->since = now;
}

void adamlink_reset(adamlink *u, uint64_t now)
{
    if (u->ops.send)
        hang_up(u);
    u->expect = ADAMLINK_MODE;
    u->mode = 0x4F; /* until it is set */
    u->command = 0;
    u->rx = -1;
    u->tx_end = u->rx_next = 0;
    u->closed = 0;
    u->since = now;
}

static uint8_t mask(const adamlink *u, uint8_t v)
{
    return v & (uint8_t)(0xFF >> (3 - ((u->mode >> 2) & 3)));
}

static void receive(adamlink *u, uint64_t now, uint32_t clock)
{
    int v;
    if (!(u->command & RX_ON) || u->rx >= 0 || now < u->rx_next || !carrier(u))
        return;
    v = u->ops.receive(u->ud);
    if (v < 0)
        return;
    u->rx = u->rx_last = mask(u, (uint8_t)v);
    u->rx_next = now + char_time(u, clock);
}

uint8_t adamlink_read(adamlink *u, int reg, uint64_t now, uint32_t clock)
{
    uint8_t v = 0;
    pass(u, now, clock);
    receive(u, now, clock);
    if (reg == 0) {
        u->rx = -1;
        return u->rx_last;
    }
    /* It has one byte on the line, and can hold one more. */
    if (u->tx_end <= now + char_time(u, clock)) v |= 0x01;
    if (u->rx >= 0) v |= 0x02;
    if (u->tx_end <= now) v |= 0x04;
    if (carrier(u)) v |= 0x80;
    return v;
}

void adamlink_write(adamlink *u, int reg, uint8_t v, uint64_t now, uint32_t clock)
{
    pass(u, now, clock);
    if (reg == 0) {
        if (!(u->command & TX_ON))
            return;
        u->tx_end = (u->tx_end > now ? u->tx_end : now) + char_time(u, clock);
        if (carrier(u))
            u->ops.send(u->ud, mask(u, v));
        return;
    }
    switch (u->expect) {
    case ADAMLINK_MODE:
        if (v & 3) {
            u->mode = v;
            u->expect = ADAMLINK_COMMAND;
        } else {
            u->expect = v & 0x80 ? ADAMLINK_SYNC1 : ADAMLINK_SYNC2;
        }
        break;
    case ADAMLINK_SYNC2:
    case ADAMLINK_SYNC1:
        u->expect++;
        break;
    default:
        if (v & RESET) {
            u->expect = ADAMLINK_MODE;
            v = 0;
        }
        u->command = v;
        if (!(v & RX_ON))
            u->rx = -1;
        relay(u, (v & DTR) != 0, now, clock);
        break;
    }
}

void adamlink_run(adamlink *u, uint64_t now, uint32_t clock)
{
    if (u->ops.send)
        pass(u, now, clock);
}
