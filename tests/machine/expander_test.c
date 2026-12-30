/*
 * expander_test: the ADAM's memory expander and its bank port, $42.
 *
 * Through the Z80's own bus handlers: how many banks each size has, what is
 * past the last one, both halves of the memory map, and a reset, which keeps
 * the memory and goes back to bank 0.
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

static int failures;
static uint8_t os7[ADAMCORE_OS7_ROM_SIZE], eos[ADAMCORE_EOS_ROM_SIZE],
    wp[ADAMCORE_WP_ROM_SIZE];

static void check(int size, const char *what, int ok)
{
    char name[80];
    snprintf(name, sizeof name, "%dK: %s", size, what);
    printf("%-60s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static adamcore *create(int size, adamcore_machine machine)
{
    adamcore_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.eos_rom_data = eos;
    cfg.wp_rom_data = wp;
    cfg.start_machine = machine;
    cfg.memory_expander = size;
    return adamcore_create(&cfg);
}

#define OUT(p, v) c->cpu.io_write(c, (p), (uint8_t)(v))
#define RD(a)     c->cpu.mem_read(c, (a))
#define WR(a, v)  c->cpu.mem_write(c, (a), (uint8_t)(v))

int main(void)
{
    static const struct { int size, banks; } sizes[] = {
        { 0, 1 }, { 64, 1 }, { 128, 2 }, { 200, 3 }, { 256, 4 }, { 512, 8 },
        { 1024, 16 }, { 2048, 32 }
    };
    unsigned i;
    adamcore *c;

    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        int size = sizes[i].size, banks = sizes[i].banks, b, n = 0, ok = 1;
        c = create(size, ADAMCORE_MACHINE_ADAM);
        if (!c) {
            check(size, "created", 0);
            continue;
        }
        OUT(0x7F, 0x0A); /* expansion RAM in both halves */
        for (b = 255; b >= 0; b--) {
            OUT(0x42, b);
            WR(0x1234, b);
            WR(0xFEDC, b ^ 0x5A);
        }
        for (b = 0; b < 256; b++) {
            OUT(0x42, b);
            if (RD(0x1234) == b && RD(0xFEDC) == (b ^ 0x5A))
                n++;
            else if (banks > 1 && b >= banks &&
                     (RD(0x1234) != 0xFF || RD(0xFEDC) != 0xFF))
                ok = 0;
        }
        check(size, "the number of banks", n == banks);
        if (banks > 1)
            check(size, "nothing past the last", ok);
        else {
            OUT(0x42, 7);
            check(size, "the port changes nothing", RD(0x1234) == 0);
        }

        /* the ADAM's own memory is no part of it */
        OUT(0x42, 0);
        OUT(0x7F, 0x01);
        WR(0x1234, 0xEE);
        WR(0xFEDC, 0xEE);
        OUT(0x7F, 0x0A);
        check(size, "apart from the ADAM's own 64K",
              RD(0x1234) == 0 && RD(0xFEDC) == 0x5A);

        /* a computer reset, on the last bank */
        OUT(0x42, banks - 1);
        adamcore_request_reset(c, 0);
        machine_apply_pending_reset(c);
        OUT(0x7F, 0x0A);
        ok = RD(0x1234) == 0;
        OUT(0x42, banks - 1);
        check(size, "a reset: bank 0, and all there",
              ok && RD(0x1234) == banks - 1);
        adamcore_destroy(c);
    }

    check(32, "refused", create(32, ADAMCORE_MACHINE_ADAM) == NULL);
    check(4096, "refused", create(4096, ADAMCORE_MACHINE_ADAM) == NULL);
    c = create(256, ADAMCORE_MACHINE_CV);
    check(256, "a ColecoVision has none", c && c->xram_banks == 1);
    if (c) adamcore_destroy(c);
    return failures != 0;
}
