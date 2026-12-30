/*
 * clock_test: the clock of the Eve SS-CC card, ports $48-$4B.
 *
 * Reads and sets it through the Z80's own bus handlers, with the accesses
 * TDOS makes, against a clock that stands still until it is set.
 *
 * Needs no ROMs and never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "adamcore.h"
#include "machine.h"

static int failures;
static uint8_t os7[ADAMCORE_OS7_ROM_SIZE], eos[ADAMCORE_EOS_ROM_SIZE],
    wp[ADAMCORE_WP_ROM_SIZE];
static int64_t now;
static adamcore *c;

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static int64_t get(void *ud) { (void)ud; return now; }
static void set(void *ud, int64_t t) { (void)ud; now = t; }
static const adamcore_clock_ops ops = { get, set };

#define OUT(p, v) c->cpu.io_write(c, (p), (uint8_t)(v))
#define IN(p)     c->cpu.io_read(c, (p))

static adamcore *create(adamcore_machine machine)
{
    adamcore_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.eos_rom_data = eos;
    cfg.wp_rom_data = wp;
    cfg.start_machine = machine;
    return adamcore_create(&cfg);
}

/* All 13 digits, less the 30H; "?" where the byte is no digit's. */
static const char *digits(void)
{
    static char text[14];
    int i;
    OUT(0x4B, 0x91);
    OUT(0x4A, 0x10);
    for (i = 0; i < 13; i++) {
        uint8_t v;
        OUT(0x4A, 0x30);
        OUT(0x49, i);
        v = (uint8_t)(IN(0x48) - 0x30);
        text[i] = v < 16 ? "0123456789ABCDEF"[v] : '?';
    }
    OUT(0x4A, 0x80);
    text[13] = '\0';
    return text;
}

static void digit(int n, int v)
{
    OUT(0x4A, 0x10);
    OUT(0x49, n);
    OUT(0x48, v);
    OUT(0x4A, 0x50);
    OUT(0x4A, 0x80);
}

/* As TDOS: seconds to years, without the day of the week. */
static void set_clock(int y, int mo, int d, int h, int mi, int s, int flags)
{
    int v[6], i;
    v[0] = s; v[1] = mi; v[2] = h; v[3] = d; v[4] = mo; v[5] = y;
    OUT(0x4B, 0x80);
    for (i = 0; i < 6; i++) {
        int at = i * 2 + (i > 2);
        digit(at, v[i] % 10);
        digit(at + 1, v[i] / 10 | (i == 2 ? flags : 0));
    }
    OUT(0x4B, 0x91);
}

static int is(const char *want)
{
    const char *got = digits();
    if (strcmp(got, want) == 0) return 1;
    printf("  want %s\n  got  %s\n", want, got);
    return 0;
}

int main(void)
{
    int64_t t;
    int bad = 0;

    c = create(ADAMCORE_MACHINE_ADAM);
    if (!c) return 1;
    OUT(0x4B, 0x91);
    check("no card: the ports are empty", IN(0x48) == 0xFF && IN(0x4A) == 0xFF);
    adamcore_set_clock(c, &ops, NULL);

    now = 1798474271; /* Monday 2026-12-28 16:11:11 */
    check("a date and time", is("1111" "6D" "1" "82" "21" "62"));
    now = 951782400;  /* Tuesday 2000-02-29 00:00:00 */
    check("29 February, and the leap year's mark", is("0000" "08" "2" "92" "24" "00"));

    now = 0;
    set_clock(26, 12, 28, 16, 11, 11, 0xC);
    check("setting it", now == 1798474271);
    now = 1769817600; /* 2026-01-31: February comes after 28 */
    set_clock(24, 2, 29, 23, 59, 59, 0xC);
    check("setting it to a date reached through ones there aren't",
          now == 1709251199);
    set_clock(99, 12, 31, 0, 0, 0, 8);
    check("1999", now == 946598400);

    now = 1798474271;
    set_clock(26, 12, 28, 4, 11, 11, 4);
    check("12 hours: 4 PM is 16:00", now == 1798474271);
    check("12 hours: read", is("1111" "44" "1" "82" "21" "62"));
    set_clock(26, 12, 28, 12, 0, 0, 0);
    check("12 AM is midnight", now == 1798416000 && is("0000" "21" "1" "82" "21" "62"));
    set_clock(26, 12, 28, 0, 0, 0, 8);
    check("and back to 24", is("0000" "08" "1" "82" "21" "62"));

    /* Eve's and Orphanware's programs: all 13 digits, in order */
    for (bad = 0; bad < 2; bad++) {
        static const uint8_t v[13] = { 1, 1, 1, 1, 6, 9, 0, 8, 2, 2, 1, 6, 2 };
        int i;
        OUT(0x4B, 0x80);
        for (i = 0; i < 13; i++)
            digit(i, i == 6 && !bad ? 1 : v[i]);
        check(bad ? "a Monday set as 0" : "a Monday set as 1",
              now == 1798474271 &&
                  is(bad ? "1111" "6D" "0" "82" "21" "62"
                         : "1111" "6D" "1" "82" "21" "62"));
        now += 86400 * 6;
        check("Sunday is the one before", is(bad ? "1111" "6D" "6" "30" "10" "72"
                                                 : "1111" "6D" "0" "30" "10" "72"));
    }
    set_clock(26, 12, 28, 0, 0, 0, 8);
    check("setting without a weekday keeps the count", is("0000" "08" "0" "82" "21" "62"));
    adamcore_set_clock(c, &ops, NULL);
    bad = 0;

    t = now;
    OUT(0x4B, 0x80);
    digit(9, 2);
    digit(10, 0);
    digit(8, 3); /* 38 February */
    check("what is no date sets nothing", now > t - 366 * 86400);
    t = now;
    digit(7, 9);
    OUT(0x4B, 0x91);
    check("nor does it later", now == t);

    now = 1798474271;
    OUT(0x4B, 0x91);
    OUT(0x4A, 0x10);
    now += 9;
    OUT(0x4A, 0x30);
    OUT(0x49, 0);
    check("a held clock stands still", IN(0x48) == 0x31);
    OUT(0x4A, 0x80);
    check("and has gone on afterwards", is("0211" "6D" "1" "82" "21" "62"));

    /* the C library's calendar, a prime number of seconds at a time */
    for (now = 315532800; now < 3471292800LL; now += 7654321) {
        time_t u = (time_t)now;
        struct tm *g = gmtime(&u);
        char want[14];
        snprintf(want, sizeof want, "%d%d%d%d%d%X%d%d%d%d%d%d%d",
                 g->tm_sec % 10, g->tm_sec / 10, g->tm_min % 10, g->tm_min / 10,
                 g->tm_hour % 10,
                 (unsigned)(g->tm_hour / 10 + 8 + (g->tm_hour >= 12 ? 4 : 0)),
                 g->tm_wday, g->tm_mday % 10, g->tm_mday / 10,
                 (g->tm_mon + 1) % 10,
                 (g->tm_mon + 1) / 10 + (g->tm_year % 4 ? 0 : 4),
                 g->tm_year % 10, g->tm_year / 10 % 10);
        t = now;
        if (strcmp(digits(), want) != 0)
            bad++;
        now = 1000000000;
        set_clock(g->tm_year % 100, g->tm_mon + 1, g->tm_mday, g->tm_hour,
                  g->tm_min, g->tm_sec, 8);
        if (now != t)
            bad++;
        now = t;
    }
    check("1980 to 2079, as the C library has them", bad == 0);

    OUT(0x4B, 0x81);
    check("the speech chip is ready", IN(0x4A) & 1);
    adamcore_set_clock(c, NULL, NULL);
    check("the card taken out", IN(0x4A) == 0xFF);
    adamcore_destroy(c);

    c = create(ADAMCORE_MACHINE_CV);
    if (!c) return 1;
    adamcore_set_clock(c, &ops, NULL);
    OUT(0x4B, 0x80);
    OUT(0x49, 5);
    check("a ColecoVision has none", IN(0x49) == 0xFF);
    adamcore_destroy(c);

    printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
