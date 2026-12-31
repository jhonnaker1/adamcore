/*
 * video_test: a video chip of the host's in the TMS9928A's place
 * (adamcore_set_video_ops).
 *
 * The ROM is a program written here. Needs no ROMs and never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore.h"
#include "adamcore_debug.h"
#include "machine.h"

static int failures;

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

/* A chip that interrupts as line INT_LINE begins, until its status is read. */
#define INT_LINE 200

static struct {
    uint8_t data, control, active;
    int writes, reads, resets, lines, order_ok, next;
} chip;

static uint8_t chip_read(void *ud, int port)
{
    (void)ud;
    chip.reads++;
    if (!port) return 0x5A;
    chip.active = 0;
    return 0x9F;
}

static void chip_write(void *ud, int port, uint8_t v)
{
    (void)ud;
    chip.writes++;
    if (port) chip.control = v;
    else chip.data = v;
}

static void chip_line(void *ud, int line)
{
    (void)ud;
    if (line != chip.next) chip.order_ok = 0;
    chip.next = (line + 1) % ADAM_FRAME_LINES;
    chip.lines++;
    if (line == INT_LINE) chip.active = 1;
}

static int chip_interrupt(void *ud)
{
    (void)ud;
    return chip.active;
}

static void chip_reset(void *ud)
{
    (void)ud;
    chip.resets++;
    chip.active = 0;
}

static const adamcore_video_ops ops = {
    chip_read, chip_write, chip_line, chip_interrupt, chip_reset
};

/* Writes 12H and 34H to the chip, keeps what it reads at 7000H, turns the
 * TMS9928A's own interrupt on (which mustn't come), and waits. The NMI reads the
 * status, keeps it at 7001H and counts at 7002H. */
static const uint8_t start[] = {
    0x31, 0xFF, 0x73,             /* LD SP,73FFH */
    0xAF, 0x32, 0x02, 0x70,       /* count = 0 */
    0x3E, 0x34, 0xD3, 0xBF,       /* control */
    0x3E, 0x12, 0xD3, 0xBE,       /* data */
    0xDB, 0xBE, 0x32, 0x00, 0x70, /* 7000H = data */
    0x18, 0xFE                    /* JR $ */
};
static const uint8_t nmi[] = {
    0xF5, 0xDB, 0xBF, 0x32, 0x01, 0x70, /* PUSH AF; 7001H = status */
    0x3A, 0x02, 0x70, 0x3C, 0x32, 0x02, 0x70, /* count + 1 */
    0xF1, 0xED, 0x45                    /* POP AF; RETN */
};

int main(void)
{
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE];
    adamcore_config cfg;
    adamcore *c;
    int i, w, h, changed;
    unsigned long before;

    memcpy(os7, start, sizeof start);
    memcpy(os7 + 0x66, nmi, sizeof nmi);
    memset(&cfg, 0, sizeof cfg);
    cfg.start_machine = ADAMCORE_MACHINE_CV;
    cfg.os7_rom_data = os7;
    c = adamcore_create(&cfg);
    if (!c) return 1;

    chip.order_ok = 1;
    adamcore_set_video_ops(c, &ops, NULL);
    check("installing it resets it", chip.resets == 1);
    changed = 0;
    for (i = 0; i < 5; i++) changed |= adamcore_run_frame(c);
    check("the data port's write and read reach it",
          chip.data == 0x12 && adamcore_peek(c, 0x7000) == 0x5A);
    check("the control port's write and read too",
          chip.control == 0x34 && adamcore_peek(c, 0x7001) == 0x9F);
    check("nothing else does", chip.writes == 2 && chip.reads == 6);
    check("each line once, in order, all 262",
          chip.order_ok && chip.lines == 5 * ADAM_FRAME_LINES);
    check("an NMI a frame, at its line", adamcore_peek(c, 0x7002) == 5);
    check("adamcore draws no picture", !changed && adamcore_framebuffer(c, &w, &h) != NULL);

    before = chip.lines;
    for (i = 0; i < 3; i++)
        while (adamcore_debug_run(c, 1, 0, &changed) != ADAMCORE_RUN_FRAME_DONE)
            ;
    check("the same, stepped by the debugger",
          chip.order_ok && chip.lines - before == 3 * ADAM_FRAME_LINES &&
              adamcore_peek(c, 0x7002) == 8);

    adamcore_request_reset(c, 1);
    adamcore_run_frame(c);
    check("the machine's reset reaches it", chip.resets == 2);

    /* Taken out: the TMS9928A again, whose interrupt is off. */
    adamcore_set_video_ops(c, NULL, NULL);
    adamcore_request_reset(c, 1);
    before = chip.lines;
    changed = 0;
    for (i = 0; i < 3; i++) changed |= adamcore_run_frame(c);
    check("taken out, it is left alone", chip.lines == (int)before && chip.resets == 2);
    check("and there are no NMIs from it", adamcore_peek(c, 0x7002) == 0);

    adamcore_destroy(c);
    printf("%s\n", failures ? "FAILED" : "all ok");
    return failures != 0;
}
