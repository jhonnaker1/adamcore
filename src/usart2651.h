/*
 * adamcore - a Signetics 2651 on a serial card, ports $44, $4C, $54 or $5C and up
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ADAMCORE_USART2651_H
#define ADAMCORE_USART2651_H

#include "adamcore.h"

typedef struct {
    adamcore_serial_ops ops; /* send == NULL: no card */
    void *ud;
    uint8_t mode[2], command;
    uint8_t second_mode;  /* the next mode access is to mode[1] */
    int held;             /* a byte waiting for the transmitter, or -1 */
    int rx;               /* a byte received and not read, or -1 */
    uint8_t rx_last;      /* what the data port reads without one */
    uint64_t tx_end;      /* when the last byte is out on the line, in clocks */
    uint64_t rx_next;     /* when another can have come in */
} usart2651;

/* Now is the Z80's clock count, at clock Hz; reg 0-3 the port's low two bits. */
void usart2651_reset(usart2651 *u);
uint8_t usart2651_read(usart2651 *u, int reg, uint64_t now, uint32_t clock);
void usart2651_write(usart2651 *u, int reg, uint8_t v, uint64_t now, uint32_t clock);

#endif
