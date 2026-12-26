/*
 * m1_wait_test: z80.m1_wait adds one wait to every M1 cycle and to nothing
 * else, a bare Z80 (m1_wait = 0) is unchanged, and the machine sets it.
 *
 * An instruction has one M1 cycle for its opcode and one for each prefix;
 * DD CB d op and FD CB d op have two, since d and op are plain reads. An
 * interrupt acknowledge is one, and so is each NOP a halted CPU runs.
 *
 * Needs no ROMs.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore.h"
#include "machine.h"

static uint8_t mem[0x10000];
static int failures, checked;

static uint8_t rd(void *ud, uint16_t a) { (void)ud; return mem[a]; }
static void wr(void *ud, uint16_t a, uint8_t v) { (void)ud; (void)a; (void)v; }
static uint8_t in(void *ud, uint16_t p) { (void)ud; (void)p; return 0xFF; }

enum { RUN, NMI, IRQ, HALTED };

/* T-states of one z80_step over the instruction in op[]. */
static int step(const uint8_t op[4], int wait, int what)
{
    z80 z;
    int t;
    memset(&z, 0, sizeof z);
    z.mem_read = rd;
    z.mem_write = wr;
    z.io_read = in;
    z.io_write = wr;
    z80_reset(&z);
    z.m1_wait = (uint8_t)wait;
    z.pc = 0x1000;
    z.sp = 0x8000;
    memcpy(mem + 0x1000, op, 4);
    if (what == NMI) z80_nmi(&z);
    if (what == IRQ) { z.irq_line = 1; z.iff1 = 1; z.im = 1; }
    if (what == HALTED) z.halted = 1;
    z.cycles = 0;
    t = z80_step(&z);
    if (z.cycles != (uint64_t)t) {
        fprintf(stderr, "FAIL: %02X %02X: returned %d, counted %lu\n",
                op[0], op[1], t, (unsigned long)z.cycles);
        failures++;
    }
    return t;
}

static void expect(int m1, int what, int a, int b, int c, int d)
{
    uint8_t op[4];
    int without, with;
    op[0] = (uint8_t)a; op[1] = (uint8_t)b;
    op[2] = (uint8_t)c; op[3] = (uint8_t)d;
    without = step(op, 0, what);
    with = step(op, 1, what);
    checked++;
    if (with - without != m1) {
        fprintf(stderr, "FAIL: %02X %02X %02X %02X (case %d): %d -> %d, want +%d\n",
                a, b, c, d, what, without, with, m1);
        failures++;
    }
}

static void check(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok " : "FAIL", what);
    if (!ok) failures++;
}

int main(void)
{
    static const uint8_t nop[4];
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE]; /* all NOPs */
    adamcore_config cfg;
    adamcore *c;
    int i;

    for (i = 0; i < 256; i++) {
        if (i != 0xCB && i != 0xDD && i != 0xED && i != 0xFD) {
            expect(1, RUN, i, 1, 2, 0);
            expect(2, RUN, 0xDD, i, 1, 2);
            expect(2, RUN, 0xFD, i, 1, 2);
        }
        expect(2, RUN, 0xCB, i, 0, 0);
        expect(2, RUN, 0xED, i, 1, 2);
        expect(2, RUN, 0xDD, 0xCB, 1, i);
        expect(2, RUN, 0xFD, 0xCB, 1, i);
    }
    expect(1, NMI, 0, 0, 0, 0);
    expect(1, IRQ, 0, 0, 0, 0);
    expect(1, HALTED, 0, 0, 0, 0);
    printf("  %d instructions and cases checked\n", checked);

    check("a bare Z80's NOP is 4 T-states", step(nop, 0, RUN) == 4);
    check("with the wait it is 5", step(nop, 1, RUN) == 5);

    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.start_machine = ADAMCORE_MACHINE_CV;
    cfg.audio_rate = 44100;
    c = adamcore_create(&cfg);
    if (!c) { fprintf(stderr, "create failed\n"); return 1; }
    check("the machine sets it", z80_step(&c->cpu) == 5);
    adamcore_request_reset(c, 1);
    adamcore_run_frame(c);
    check("and a reset keeps it", c->cpu.m1_wait == 1);
    adamcore_destroy(c);

    if (failures) {
        fprintf(stderr, "\nm1_wait_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("\nm1_wait_test: PASS\n");
    return 0;
}
