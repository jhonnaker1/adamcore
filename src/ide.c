/*
 * adamcore - the IDE hard drive card, ports $01-$07 and $58-$5B
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Micro Innovations' card puts an IDE drive's registers on the Z80's ports:
 *
 *    $01  error, or features when written    $05  cylinder, high
 *    $02  sector count                       $06  drive and head
 *    $03  sector                             $07  status, or command
 *    $04  cylinder, low                      $5A  device control
 *    $58  data, low byte                     $59  data, high byte
 *
 * The drive's data are 16 bits wide, and the card has a latch for the high
 * half. Reading $58 takes a word from the drive and leaves its high byte at
 * $59; writing $58 gives the drive a word, with the byte $59 got before.
 *
 * The drives are ATA's, as far as programs of the ADAM's time can tell: they
 * are never busy, no interrupt is wired, and commands they don't have are
 * aborted. Two can be on the cable.
 *
 * How it is known is in PROVENANCE.md.
 */

#include "ide.h"

#include <string.h>

/* Status. */
#define DRDY 0x40
#define DSC  0x10
#define DRQ  0x08
#define ERR  0x01
/* Error. */
#define UNC  0x40
#define IDNF 0x10
#define ABRT 0x04
/* Drive and head: the sector is a number and not cylinder, head and sector. */
#define LBA  0x40
/* Device control. */
#define SRST 0x04

static ide_unit *selected(ide *d)
{
    ide_unit *u = &d->unit[(d->head >> 4) & 1];
    return u->ops.read ? u : NULL;
}

/* The sizes AJM Software's hard disk system partitions have the geometry it
 * sets, with the heads it means or, as the drive takes it, one more; others get
 * one any BIOS would have. */
static void geometry(ide_unit *u)
{
    static const struct { uint16_t cyls; uint8_t heads, spt; } known[] = {
        { 615, 4, 17 }, { 560, 6, 26 }, { 1024, 8, 16 },
        { 615, 5, 17 }, { 560, 7, 26 }, { 1024, 9, 16 }
    };
    uint32_t cyls;
    unsigned i;
    for (i = 0; i < sizeof known / sizeof known[0]; i++)
        if (u->sectors == (uint32_t)known[i].cyls * known[i].heads * known[i].spt) {
            u->cyls = known[i].cyls;
            u->heads = known[i].heads;
            u->spt = known[i].spt;
            return;
        }
    u->heads = u->sectors < 1024 * 16 * 17 ? 4 : 16;
    u->spt = u->sectors < 1024 * 16 * 17 ? 17 : 63;
    cyls = u->sectors / (u->heads * u->spt);
    u->cyls = (uint16_t)(cyls > 16383 ? 16383 : cyls);
}

void ide_fit(ide *d, int unit, const adamcore_hard_drive_ops *ops,
             uint32_t sectors, void *ud)
{
    ide_unit *u = &d->unit[unit];
    memset(u, 0, sizeof *u);
    if (ops && ops->read && sectors > 0) {
        u->ops = *ops;
        u->ud = ud;
        u->sectors = sectors;
        geometry(u);
    }
    ide_reset(d);
}

int ide_fitted(const ide *d)
{
    return d->unit[0].ops.read || d->unit[1].ops.read;
}

int ide_port(uint8_t p)
{
    return (p >= 0x01 && p <= 0x07) || (p >= 0x58 && p <= 0x5B);
}

/* What the registers have after a reset, or the drive's own test of itself. */
static void signature(ide *d)
{
    d->error = 1; /* no fault found */
    d->count = d->sector = 1;
    d->cyl_lo = d->cyl_hi = d->head = 0;
    d->status = DRDY | DSC;
    d->left = d->pos = 0;
}

void ide_reset(ide *d)
{
    int i;
    for (i = 0; i < 2; i++) {
        d->unit[i].set_heads = d->unit[i].heads;
        d->unit[i].set_spt = d->unit[i].spt;
    }
    d->control = d->writing = d->in_high = d->out_high = 0;
    signature(d);
}

static void done(ide *d)
{
    d->status = DRDY | DSC;
    d->left = 0;
}

static void fail(ide *d, uint8_t error)
{
    d->error = error;
    d->status = DRDY | DSC | ERR;
    d->left = 0;
}

/* The sector the registers name; 0 if the drive has none such. */
static int address(ide *d, const ide_unit *u, uint32_t *n)
{
    if (d->head & LBA)
        *n = (uint32_t)(d->head & 15) << 24 | (uint32_t)d->cyl_hi << 16
             | (uint32_t)d->cyl_lo << 8 | d->sector;
    else {
        if (d->sector == 0 || d->sector > u->set_spt || (d->head & 15) >= u->set_heads)
            return 0;
        *n = ((uint32_t)(d->cyl_hi << 8 | d->cyl_lo) * u->set_heads + (d->head & 15))
             * u->set_spt + d->sector - 1;
    }
    return *n < u->sectors;
}

/* The registers go on to the next sector. */
static void advance(ide *d, const ide_unit *u)
{
    if (d->head & LBA) {
        if (++d->sector || ++d->cyl_lo || ++d->cyl_hi)
            return;
    } else {
        if (++d->sector <= u->set_spt)
            return;
        d->sector = 1;
        if ((d->head & 15) + 1 < u->set_heads) {
            d->head++;
            return;
        }
        d->head &= 0xF0;
        if (++d->cyl_lo == 0)
            d->cyl_hi++;
        return;
    }
    d->head = (uint8_t)((d->head & 0xF0) | ((d->head + 1) & 15));
}

/* A sector is done with: 1 if there is another. */
static int next(ide *d, const ide_unit *u)
{
    d->count--;
    if (--d->left == 0) {
        done(d);
        return 0;
    }
    advance(d, u);
    return 1;
}

static void load(ide *d, ide_unit *u)
{
    uint32_t n;
    if (!address(d, u, &n))
        fail(d, IDNF);
    else if (!u->ops.read(u->ud, n, d->buf))
        fail(d, UNC);
    else {
        d->pos = 0;
        d->status = DRDY | DSC | DRQ;
    }
}

static void store(ide *d, ide_unit *u)
{
    uint32_t n;
    d->status = DRDY | DSC;
    if (!address(d, u, &n))
        fail(d, IDNF);
    else if (!u->ops.write || !u->ops.write(u->ud, n, d->buf))
        fail(d, ABRT); /* it is write protected, or broken */
    else if (next(d, u)) {
        d->pos = 0;
        d->status = DRDY | DSC | DRQ;
    }
}

static void put_word(uint8_t *buf, int word, unsigned v)
{
    buf[word * 2] = (uint8_t)v;
    buf[word * 2 + 1] = (uint8_t)(v >> 8);
}

/* Text in what a drive says of itself has the first of two letters on top. */
static void put_text(uint8_t *buf, int word, int words, const char *s)
{
    int i;
    for (i = 0; i < words * 2; i++)
        buf[(word * 2 + i) ^ 1] = (uint8_t)(*s ? *s++ : ' ');
}

static void identify(ide *d, const ide_unit *u)
{
    uint32_t now = (uint32_t)u->set_heads * u->set_spt;
    uint32_t cyls = u->sectors / now;
    memset(d->buf, 0, sizeof d->buf);
    put_word(d->buf, 0, 0x0040); /* a fixed drive */
    put_word(d->buf, 1, u->cyls);
    put_word(d->buf, 3, u->heads);
    put_word(d->buf, 6, u->spt);
    put_text(d->buf, 10, 10, u == &d->unit[0] ? "1" : "2");
    put_text(d->buf, 23, 4, "1.0");
    put_text(d->buf, 27, 20, "ADAMCORE HARD DRIVE");
    put_word(d->buf, 49, 0x0200); /* it takes sector numbers */
    put_word(d->buf, 53, 1);      /* the next five are valid */
    if (cyls > 65535) cyls = 65535;
    put_word(d->buf, 54, cyls);
    put_word(d->buf, 55, u->set_heads);
    put_word(d->buf, 56, u->set_spt);
    put_word(d->buf, 57, (cyls * now) & 0xFFFF);
    put_word(d->buf, 58, (cyls * now) >> 16);
    put_word(d->buf, 60, u->sectors & 0xFFFF);
    put_word(d->buf, 61, u->sectors >> 16);
    d->pos = 0;
    d->left = 1;
    d->status = DRDY | DSC | DRQ;
}

static void command(ide *d, uint8_t v)
{
    ide_unit *u = selected(d);
    uint32_t n;

    if (v == 0x90) { /* both drives test themselves, whichever is selected */
        signature(d);
        return;
    }
    if (!u)
        return;
    d->error = 0;
    done(d);
    d->writing = 0;
    if ((v & 0xF0) == 0x10) { /* recalibrate: back to cylinder 0 */
        d->cyl_lo = d->cyl_hi = 0;
        return;
    }
    if ((v & 0xF0) == 0x70) { /* seek */
        if (d->head & LBA) {
            if (!address(d, u, &n)) fail(d, IDNF);
        } else if ((uint32_t)(d->cyl_hi << 8 | d->cyl_lo) * u->set_heads * u->set_spt
                   >= u->sectors)
            fail(d, IDNF);
        return;
    }
    switch (v) {
    case 0x20: case 0x21: /* read */
        d->left = d->count ? d->count : 256;
        load(d, u);
        break;
    case 0x30: case 0x31: /* write */
        d->left = d->count ? d->count : 256;
        if (!address(d, u, &n)) {
            fail(d, IDNF);
            break;
        }
        d->writing = 1;
        d->pos = 0;
        d->status = DRDY | DSC | DRQ;
        break;
    case 0x40: case 0x41: /* verify */
        d->left = d->count ? d->count : 256;
        do {
            load(d, u);
        } while (!(d->status & ERR) && next(d, u));
        break;
    case 0x91: /* the geometry to go by */
        if (d->count == 0) {
            fail(d, ABRT);
            break;
        }
        u->set_spt = d->count;
        u->set_heads = (uint8_t)((d->head & 15) + 1);
        break;
    case 0xEC:
        identify(d, u);
        break;
    case 0x94: case 0x95: case 0x96: case 0x97: /* the motor's, and flush */
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE7: case 0xEF:
        break;
    default:
        fail(d, ABRT);
        break;
    }
}

uint8_t ide_read(ide *d, uint8_t p)
{
    ide_unit *u = selected(d);
    uint8_t v;

    switch (p) {
    case 0x01: return d->error;
    case 0x02: return d->count;
    case 0x03: return d->sector;
    case 0x04: return d->cyl_lo;
    case 0x05: return d->cyl_hi;
    case 0x06: return (uint8_t)(d->head | 0xA0);
    case 0x07:
    case 0x5A:
        if (d->control & SRST)
            return 0x80; /* busy with its reset */
        return u ? d->status : 0;
    case 0x58:
        if (!u || !(d->status & DRQ) || d->writing)
            return 0xFF;
        v = d->buf[d->pos];
        d->in_high = d->buf[d->pos + 1];
        d->pos += 2;
        if (d->pos == sizeof d->buf && next(d, u))
            load(d, u);
        return v;
    case 0x59: return d->in_high;
    default: return 0xFF;
    }
}

void ide_write(ide *d, uint8_t p, uint8_t v)
{
    ide_unit *u = selected(d);

    switch (p) {
    case 0x02: d->count = v; break;
    case 0x03: d->sector = v; break;
    case 0x04: d->cyl_lo = v; break;
    case 0x05: d->cyl_hi = v; break;
    case 0x06: d->head = v; break;
    case 0x07:
        if (!(d->control & SRST))
            command(d, v);
        break;
    case 0x58:
        if (!u || !(d->status & DRQ) || !d->writing)
            break;
        d->buf[d->pos] = v;
        d->buf[d->pos + 1] = d->out_high;
        d->pos += 2;
        if (d->pos == sizeof d->buf)
            store(d, u);
        break;
    case 0x59: d->out_high = v; break;
    case 0x5A:
        if (v & SRST)
            ide_reset(d);
        d->control = v;
        break;
    default: break; /* $01: the features, which there are none of */
    }
}
