/*
 * ide_test: the IDE hard drive card, ports $01-$07 and $58-$5B.
 *
 * Finds, sets up, reads and writes drives through the Z80's own bus handlers,
 * in the order AJM Software's hard disk system does.
 *
 * Needs no ROMs and never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore.h"
#include "machine.h"

#define SECTORS 41820 /* 615 cylinders, 4 heads, 17 sectors */

static int failures;
static uint8_t os7[ADAMCORE_OS7_ROM_SIZE], eos[ADAMCORE_EOS_ROM_SIZE],
    wp[ADAMCORE_WP_ROM_SIZE];
static adamcore *c;
static uint8_t disk[2][SECTORS][512];
static int broken; /* reads fail */

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static int rd(void *ud, uint32_t n, uint8_t *buf)
{
    if (n >= SECTORS || broken) return 0;
    memcpy(buf, ((uint8_t (*)[512])ud)[n], 512);
    return 1;
}
static int wr(void *ud, uint32_t n, const uint8_t *buf)
{
    if (n >= SECTORS) return 0;
    memcpy(((uint8_t (*)[512])ud)[n], buf, 512);
    return 1;
}
static const adamcore_hard_drive_ops ops = { rd, wr }, read_only = { rd, NULL };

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

static int found(void)
{
    OUT(4, 0x55);
    OUT(3, 0xAA);
    return IN(4) == 0x55 && IN(3) == 0xAA;
}

static void chs(int unit, int cyl, int head, int sector, int count)
{
    OUT(3, sector);
    OUT(4, cyl);
    OUT(5, cyl >> 8);
    OUT(2, count);
    OUT(6, 0xA0 | unit << 4 | head);
}

static void lba(uint32_t n, int count)
{
    OUT(3, n);
    OUT(4, n >> 8);
    OUT(5, n >> 16);
    OUT(2, count);
    OUT(6, 0xE0 | n >> 24);
}

static void get(uint8_t *buf)
{
    int i;
    for (i = 0; i < 512; i += 2) {
        buf[i] = IN(0x58);
        buf[i + 1] = IN(0x59);
    }
}
static void put(const uint8_t *buf)
{
    int i;
    for (i = 0; i < 512; i += 2) {
        OUT(0x59, buf[i + 1]);
        OUT(0x58, buf[i]);
    }
}

/* AJM's wait: ready and the heads there, not busy. */
static int ready(void) { return ((IN(7) ^ 0x50) & 0xD2) == 0; }

int main(void)
{
    static uint8_t buf[512], was[1024];
    int i, ok;
    uint32_t n;

    for (n = 0; n < SECTORS; n++)
        for (i = 0; i < 512; i++) {
            disk[0][n][i] = (uint8_t)(n * 7 + (n >> 8) + i * 3 + (i >> 8));
            disk[1][n][i] = (uint8_t)~disk[0][n][i];
        }

    c = create(ADAMCORE_MACHINE_ADAM);
    if (!c) return 1;
    check("no card: nothing is found", !found() && IN(7) == 0xFF && IN(0x5A) == 0xFF);
    check("no third drive, and none without sectors",
          !adamcore_set_hard_drive(c, 2, &ops, SECTORS, disk[0])
          && !adamcore_set_hard_drive(c, 0, &ops, 0, disk[0]));
    check("a drive", adamcore_set_hard_drive(c, 0, &ops, SECTORS, disk[0]) && found());

    OUT(0x5A, 4);
    ok = IN(7) & 0x80;
    OUT(0x5A, 0);
    check("its reset", ok && ready());
    OUT(0x5A, 2);
    OUT(7, 0x10);
    check("recalibrate", ready() && !(IN(7) & 1));
    chs(0, 615, 3, 17, 17);
    OUT(7, 0x91);
    check("set the geometry", ready() && !(IN(7) & 1));

    chs(0, 615, 4, 1, 17);
    OUT(7, 0x91);
    chs(0, 1, 0, 1, 1);
    OUT(7, 0x20);
    get(buf);
    check("the head given is the last one's number",
          !memcmp(buf, disk[0][5 * 17], 512));
    chs(0, 615, 3, 1, 17);
    OUT(7, 0x91);

    chs(0, 0, 0, 1, 2);
    OUT(7, 0x20);
    ok = ready() && (IN(7) & 8);
    get(buf);
    ok &= !memcmp(buf, disk[0][0], 512) && (IN(7) & 8);
    get(buf);
    check("read two sectors", ok && !memcmp(buf, disk[0][1], 512) && !(IN(7) & 8));
    chs(0, 2, 3, 17, 2);
    OUT(7, 0x20);
    n = (2 * 4 + 3) * 17 + 16;
    get(buf);
    ok = !memcmp(buf, disk[0][n], 512);
    get(buf);
    check("read on into the next cylinder", ok && !memcmp(buf, disk[0][n + 1], 512)
          && IN(4) == 3 && IN(3) == 1 && (IN(6) & 15) == 0);
    chs(0, 614, 3, 17, 1);
    OUT(7, 0x20);
    get(buf);
    check("the last sector", !memcmp(buf, disk[0][SECTORS - 1], 512));

    memcpy(was, disk[0][n], 1024);
    for (i = 0; i < 512; i++) buf[i] = (uint8_t)(i ^ (i >> 8) ^ 0x5A);
    chs(0, 2, 3, 17, 2);
    OUT(7, 0x30);
    ok = ready() && (IN(7) & 8);
    put(buf);
    ok &= (IN(7) & 8) != 0;
    put(was);
    check("write two sectors", ok && !(IN(7) & 9) && !memcmp(disk[0][n], buf, 512)
          && !memcmp(disk[0][n + 1], was, 512));
    memcpy(disk[0][n], was, 1024);

    lba(n, 1);
    OUT(7, 0x20);
    get(buf);
    check("read by the sector's number", !memcmp(buf, disk[0][n], 512));
    lba(0xFF, 0);
    OUT(7, 0x20);
    for (ok = 1, i = 0; i < 256; i++) {
        ok &= (IN(7) & 9) == 8;
        get(buf);
        ok &= !memcmp(buf, disk[0][0xFF + i], 512);
    }
    check("a count of 0 is 256", ok && !(IN(7) & 8));

    chs(0, 0, 0, 1, 1);
    OUT(7, 0xEC);
    get(buf);
    check("it says what it is", buf[2] == (615 & 255) && buf[3] == 615 >> 8 && buf[6] == 4
          && buf[12] == 17 && (buf[120] | buf[121] << 8) == SECTORS && buf[54] == 'D'
          && buf[55] == 'A');

    chs(0, 0, 0, 18, 1);
    OUT(7, 0x20);
    ok = (IN(7) & 9) == 1 && IN(1) == 0x10;
    chs(0, 615, 0, 1, 1);
    OUT(7, 0x30);
    check("no such sector", ok && (IN(7) & 9) == 1 && IN(1) == 0x10);
    chs(0, 0, 0, 1, 1);
    OUT(7, 0xC4);
    check("no such command", (IN(7) & 9) == 1 && IN(1) == 4);
    broken = 1;
    OUT(7, 0x20);
    broken = 0;
    check("a sector that can't be read", (IN(7) & 9) == 1 && IN(1) == 0x40);
    chs(0, 0, 0, 1, 3);
    OUT(7, 0x40);
    check("verify", ready() && !(IN(7) & 9));

    chs(1, 0, 0, 1, 1);
    check("no second drive", IN(7) == 0);
    adamcore_set_hard_drive(c, 1, &ops, SECTORS, disk[1]);
    chs(1, 0, 1, 1, 1);
    OUT(7, 0x20);
    get(buf);
    ok = !memcmp(buf, disk[1][17], 512);
    chs(0, 0, 1, 1, 1);
    OUT(7, 0x20);
    get(buf);
    check("a second drive", ok && !memcmp(buf, disk[0][17], 512));

    adamcore_set_hard_drive(c, 0, &read_only, SECTORS, disk[0]);
    chs(0, 0, 0, 1, 1);
    OUT(7, 0x30);
    memset(buf, 0, sizeof buf);
    put(buf);
    check("a drive that can't be written", (IN(7) & 9) == 1 && disk[0][0][1] == 3);

    adamcore_set_hard_drive(c, 0, NULL, 0, NULL);
    adamcore_set_hard_drive(c, 1, NULL, 0, NULL);
    check("taken away again", !found());
    adamcore_destroy(c);

    c = create(ADAMCORE_MACHINE_CV);
    if (!c) return 1;
    check("a ColecoVision has none",
          !adamcore_set_hard_drive(c, 0, &ops, SECTORS, disk[0]) && !found());
    adamcore_destroy(c);

    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures != 0;
}
