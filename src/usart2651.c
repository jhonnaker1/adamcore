/*
 * adamcore - a Signetics 2651 on a serial card
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The chip's four registers, as the cards have them on four ports:
 *
 *    0  data
 *    1  read: status. Bit 0 a byte can be written, 1 one can be read, 2 the
 *       transmitter is empty, 6 carrier, 7 data set ready
 *    2  mode register 1, then 2, in turn. 1: bits 2-3 the character's length
 *       less 5, 4 parity, 6-7 the stop bits. 2: bits 0-3 the speed
 *    3  command: bit 0 transmitter on, 2 receiver on, 6-7 01 echo, 10 loop
 *       back. Reading it starts the mode registers at 1 again.
 *
 * Only what asynchronous use needs is here: no synchronous modes (writes to
 * port 1 are their characters), and no errors, as the line has none and the
 * host waits with a byte until the last one is read. A byte goes to the host
 * when it is written, but the chip is busy with it for as long as it takes to
 * send at the speed that is set.
 *
 * How it is known is in PROVENANCE.md.
 */

#include "usart2651.h"

#define TX_ON 0x01
#define RX_ON 0x04

static int looped(const usart2651 *u)
{
    return (u->command >> 6) == 2;
}

/* The clocks a character takes on the line. */
static uint64_t char_time(const usart2651 *u, uint32_t clock)
{
    /* In tenths of a bit a second, for 134.5. */
    static const uint32_t rate[16] = {
        500, 750, 1100, 1345, 1500, 3000, 6000, 12000,
        18000, 20000, 24000, 36000, 48000, 72000, 96000, 192000
    };
    /* Stop bits, in halves: 00 isn't valid, and is taken for one. */
    static const uint8_t stop[4] = { 2, 2, 3, 4 };
    unsigned half_bits = 2 * (1 + 5 + ((u->mode[0] >> 2) & 3) + ((u->mode[0] >> 4) & 1))
                         + stop[u->mode[0] >> 6];
    return (uint64_t)clock * 5 * half_bits / rate[u->mode[1] & 15];
}

void usart2651_reset(usart2651 *u)
{
    u->mode[0] = u->mode[1] = u->command = u->second_mode = 0;
    u->held = u->rx = -1;
    u->tx_end = u->rx_next = 0;
}

static void transmit(usart2651 *u, uint8_t v, uint64_t now, uint32_t clock)
{
    uint64_t length = char_time(u, clock);
    v &= (uint8_t)(0xFF >> (3 - ((u->mode[0] >> 2) & 3)));
    u->tx_end = (u->tx_end > now ? u->tx_end : now) + length;
    if (looped(u))
        u->rx = u->rx_last = v;
    else
        u->ops.send(u->ud, v);
}

/* Whether the transmitter can be given a byte: it has one on the line, and
 * can hold one more. */
static int tx_ready(const usart2651 *u, uint64_t now, uint32_t clock)
{
    return (u->command & TX_ON) && u->held < 0
           && u->tx_end <= now + char_time(u, clock);
}

static void receive(usart2651 *u, uint64_t now, uint32_t clock)
{
    int v;
    if (!(u->command & RX_ON) || looped(u) || u->rx >= 0 || now < u->rx_next
        || !u->ops.receive)
        return;
    v = u->ops.receive(u->ud);
    if (v < 0)
        return;
    u->rx = u->rx_last = (uint8_t)v;
    u->rx_next = now + char_time(u, clock);
}

uint8_t usart2651_read(usart2651 *u, int reg, uint64_t now, uint32_t clock)
{
    uint8_t v;
    if (!u->ops.send)
        return 0xFF;
    receive(u, now, clock);
    switch (reg) {
    case 0:
        u->rx = -1;
        return u->rx_last;
    case 1:
        v = 0xC0; /* the other end is there */
        if (tx_ready(u, now, clock)) v |= 0x01;
        if (u->rx >= 0) v |= 0x02;
        if ((u->command & TX_ON) && u->tx_end <= now) v |= 0x04;
        return v;
    case 2:
        v = u->mode[u->second_mode];
        u->second_mode ^= 1;
        return v;
    default:
        u->second_mode = 0;
        return u->command;
    }
}

void usart2651_write(usart2651 *u, int reg, uint8_t v, uint64_t now, uint32_t clock)
{
    if (!u->ops.send)
        return;
    switch (reg) {
    case 0:
        if (u->command & TX_ON)
            transmit(u, v, now, clock);
        else
            u->held = v;
        break;
    case 1:
        break;
    case 2:
        u->mode[u->second_mode] = v;
        u->second_mode ^= 1;
        break;
    default:
        u->command = v;
        if (!(v & RX_ON))
            u->rx = -1;
        if ((v & TX_ON) && u->held >= 0) {
            transmit(u, (uint8_t)u->held, now, clock);
            u->held = -1;
        }
        break;
    }
}
