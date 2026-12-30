/*
 * adamcore - the IDE hard drive card, ports $01-$07 and $58-$5B
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ADAMCORE_IDE_H
#define ADAMCORE_IDE_H

#include "adamcore.h"

typedef struct {
    adamcore_hard_drive_ops ops; /* read == NULL: no drive */
    void *ud;
    uint32_t sectors;
    uint16_t cyls;               /* as the drive itself has it */
    uint8_t heads, spt;
    uint8_t set_heads, set_spt;  /* as the program set it ($91) */
} ide_unit;

typedef struct {
    ide_unit unit[2];
    uint8_t error, count, sector, cyl_lo, cyl_hi, head, status, control;
    uint8_t in_high, out_high;   /* the card's latch: port $59 */
    uint8_t writing;
    uint16_t left;               /* sectors of the command still to do */
    uint16_t pos;                /* in buf */
    uint8_t buf[512];
} ide;

void ide_fit(ide *d, int unit, const adamcore_hard_drive_ops *ops,
             uint32_t sectors, void *ud);
void ide_reset(ide *d);
int ide_fitted(const ide *d);
/* Whether the card decodes port p. */
int ide_port(uint8_t p);
uint8_t ide_read(ide *d, uint8_t p);
void ide_write(ide *d, uint8_t p, uint8_t v);

#endif
