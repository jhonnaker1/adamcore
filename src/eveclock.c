/*
 * adamcore - the 8255 and the clock of Eve Electronics' SS-CC card, ports $48-$4B
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The card is an 8255 (the four ports) in front of a clock that is read and set
 * a decimal digit at a time, and of a speech chip (sp0256.h). A program puts a
 * sound's number on port A and takes bit 7 of port B up to say it, when bit 0 of
 * port C, the chip's SBY, says that the last one is over. Port C's
 * high half is the clock's control: bit 7 off, bit 4 hold, bit 5 read, bit 6
 * write. Port B is the digit's address and port A its value:
 *
 *    0, 1  seconds, units and tens     7, 8  day
 *    2, 3  minutes                     9, 10 month; bit 2 of the tens: leap year
 *    4, 5  hours; bits 2 and 3 of      11, 12 year
 *          the tens: PM, 24 hours
 *    6     day of the week: 0 is Sunday for Eve's programs, Monday for
 *          Orphanware's. The clock only counts on from what it was set to.
 *
 * How it is known is in PROVENANCE.md.
 */

#include "eveclock.h"

#include <string.h>

#define C_WRITE 0x40
#define C_READ  0x20
#define C_HOLD  0x10
#define C_OFF   0x80

#define DAY 86400

/* Days from 1970-01-01, and back; proleptic Gregorian. */
static int64_t days_from_date(int y, int m, int d)
{
    int64_t era;
    int yoe, doy;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (int)(y - era * 400);
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void date_from_days(int64_t z, int *y, int *m, int *d)
{
    int64_t era;
    int doe, yoe, doy, mp;
    z += 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (int)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

static void put2(uint8_t *digits, int v)
{
    digits[0] = (uint8_t)(v % 10);
    digits[1] = (uint8_t)(v / 10);
}

static int weekday(int64_t days) /* 0 Sunday; 1970-01-01 was a Thursday */
{
    return (int)(((days + 4) % 7 + 7) % 7);
}

/* The time now, as digits. */
static void take(eveclock *k)
{
    int64_t t = k->ops.get(k->ud), days = t / DAY;
    int s = (int)(t % DAY), y, m, d, h;
    if (s < 0) {
        s += DAY;
        days--;
    }
    date_from_days(days, &y, &m, &d);
    h = s / 3600;
    put2(k->digits, s % 60);
    put2(k->digits + 2, s / 60 % 60);
    put2(k->digits + 4, k->h12 ? (h + 11) % 12 + 1 : h);
    k->digits[5] |= (uint8_t)((h >= 12 ? 4 : 0) | (k->h12 ? 0 : 8));
    k->digits[6] = (uint8_t)((weekday(days) + k->wday) % 7);
    put2(k->digits + 7, d);
    put2(k->digits + 9, m);
    if (y % 4 == 0)
        k->digits[10] |= 4;
    put2(k->digits + 11, (y % 100 + 100) % 100);
}

/* Sets the clock to the digits; 0 if they are no date and time. */
static int put(eveclock *k)
{
    static const uint8_t length[] = { 31, 29, 31, 30, 31, 30,
                                      31, 31, 30, 31, 30, 31 };
    const uint8_t *g = k->digits;
    int s = g[0] + 10 * (g[1] & 7), mi = g[2] + 10 * (g[3] & 7);
    int h = g[4] + 10 * (g[5] & 3), d = g[7] + 10 * (g[8] & 3);
    int m = g[9] + 10 * (g[10] & 3), y = g[11] + 10 * g[12], i;
    int64_t days;
    for (i = 0; i < EVECLOCK_DIGITS; i += i == 4 ? 3 : 2) /* the units */
        if (g[i] > 9)
            return 0;
    if (s > 59 || mi > 59 || m < 1 || m > 12 || d < 1 || y > 99)
        return 0;
    y += y < 80 ? 2000 : 1900;
    if (d > length[m - 1] || (m == 2 && d == 29 && y % 4 != 0))
        return 0;
    if (k->h12) {
        if (h < 1 || h > 12)
            return 0;
        h = h % 12 + (g[5] & 4 ? 12 : 0);
    } else if (h > 23)
        return 0;
    days = days_from_date(y, m, d);
    /* A program sets the weekday before the date it goes with. */
    if (k->wday_digit >= 0)
        k->wday = (k->wday_digit - weekday(days) + 7) % 7;
    if (k->ops.set)
        k->ops.set(k->ud, days * DAY + h * 3600 + mi * 60 + s);
    return 1;
}

/* A program sets one digit after another, so on the way there can be a date
 * there isn't (31 February, before the month is changed too): the digits are
 * kept until they make one. */
static void set_digit(eveclock *k, int n, uint8_t v)
{
    if (n >= EVECLOCK_DIGITS)
        return;
    if (!k->setting)
        take(k);
    if (n == 5)
        k->h12 = !(v & 8);
    k->digits[n] = (uint8_t)(v & 0x0F);
    if (n == 6)
        k->wday_digit = (v & 0x0F) < 7 ? v & 0x0F : -1;
    k->setting = !put(k);
}

static void control(eveclock *k, uint8_t v)
{
    uint8_t was = k->c;
    k->c = v;
    if (k->mode & 0x08 || v & C_OFF) /* port C's high half is not an output */
        return;
    if (v & C_HOLD && (was & C_OFF || !(was & C_HOLD)) && !k->setting)
        take(k);
    if (v & C_WRITE && (was & C_OFF || !(was & C_WRITE)) && !(k->mode & 0x10))
        set_digit(k, k->b & 0x0F, k->a);
}

void eveclock_reset(eveclock *k)
{
    k->mode = 0x9B; /* an 8255 starts with every port an input */
    k->a = k->b = k->c = 0;
    k->setting = 0;
    k->wday_digit = -1;
}

uint8_t eveclock_read(eveclock *k, int port)
{
    int n = k->b & 0x0F;
    if (!k->ops.get)
        return 0xFF;
    switch (port) {
    case 0:
        if (!(k->mode & 0x10))
            return k->a;
        if (k->c & C_OFF || !(k->c & C_READ) || n >= EVECLOCK_DIGITS)
            return 0x3F;
        if (!(k->c & C_HOLD) && !k->setting)
            take(k);
        /* The clock has four data lines. The other four read as 3, a digit in
         * ASCII: a TDOS program takes 30H off and uses the rest as it is. */
        return (uint8_t)(0x30 | k->digits[n]);
    case 1: return k->mode & 0x02 ? 0xFF : k->b;
    /* Port C's low half is the speech chip's; without its ROM it is ready. */
    case 2:
        return (uint8_t)((k->mode & 0x08 ? 0xF0 : k->c & 0xF0) |
                         (k->mode & 0x01 ? 0x0E | sp0256_standby(&k->speech)
                                         : k->c & 0x0F));
    default: return 0xFF;
    }
}

void eveclock_write(eveclock *k, int port, uint8_t v)
{
    if (!k->ops.get)
        return;
    switch (port) {
    case 0: k->a = v; break;
    case 1:
        if (v & ~k->b & 0x80 && !(k->mode & 0x02))
            sp0256_load(&k->speech, k->a);
        k->b = v;
        break;
    case 2: control(k, v); break;
    default:
        if (v & 0x80) { /* the mode, which clears the outputs */
            eveclock_reset(k);
            k->mode = v;
        } else {        /* one bit of port C */
            uint8_t bit = (uint8_t)(1 << (v >> 1 & 7));
            control(k, (uint8_t)(v & 1 ? k->c | bit : k->c & ~bit));
        }
    }
}
