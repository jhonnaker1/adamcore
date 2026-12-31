/*
 * parallel_test: the parallel printer card, port $40.
 *
 * Prints as the ADAM's programs do, with a small Z80 program that waits for the
 * printer before each byte. Needs no ROMs and never skips.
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
static uint8_t got[256];
static int n_got, calls;

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static void print(void *ud, const uint8_t *data, int n)
{
    int i;
    calls++;
    for (i = 0; i < n && n_got < 256; i++) got[n_got++] = data[i];
    if (ud) ++*(int *)ud;
}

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

/* What the programs do: IN A,(40H) / AND 1 / JR Z,-6, then OUT (40H),A. */
static const uint8_t program[] = {
    0x21, 0x00, 0x90,       /* 8000 LD HL,9000 */
    0x7E,                   /* 8003 LD A,(HL) */
    0xB7,                   /* 8004 OR A */
    0x28, 0xFE,             /* 8005 JR Z,8005: done */
    0xF5,                   /* 8007 PUSH AF */
    0xDB, 0x40,             /* 8008 IN A,(40) */
    0xE6, 0x01,             /* 800A AND 1 */
    0x28, 0xFA,             /* 800C JR Z,8008 */
    0xF1,                   /* 800E POP AF */
    0xD3, 0x40,             /* 800F OUT (40),A */
    0x23,                   /* 8011 INC HL */
    0x18, 0xEF              /* 8012 JR 8003 */
};

static void run(adamcore *c, const char *text)
{
    int i;
    n_got = calls = 0;
    memcpy(c->ram + 0x8000, program, sizeof program);
    strcpy((char *)c->ram + 0x9000, text);
    c->mem_ctrl = 0x01; /* RAM above and below */
    c->cpu.pc = 0x8000;
    c->cpu.sp = 0xA000;
    c->cpu.iff1 = c->cpu.iff2 = 0;
    c->cpu.halted = 0;
    for (i = 0; i < 1000; i++) z80_step(&c->cpu);
}

int main(void)
{
    static const char text[] = "\x1b" "E" "Hello ADAM\r\n\xe1";
    int marks = 0, i, others = 1;
    adamcore *c = create(ADAMCORE_MACHINE_ADAM);

    adamcore_set_parallel_printer(c, print, &marks);
    run(c, text);
    check("a program prints, every byte as it was sent",
          n_got == (int)sizeof text - 1 && !memcmp(got, text, sizeof text - 1));
    check("one byte a call, with the host's pointer", calls == n_got && marks == calls);
    n_got = 0;
    for (i = 0x41; i < 0x60; i++) c->cpu.io_write(c, (uint16_t)i, 0x55);
    others = n_got == 0;
    check("only port $40 is the printer's", others);

    adamcore_set_parallel_printer(c, NULL, NULL);
    run(c, text);
    check("without the card the program goes on, and nothing is printed",
          n_got == 0 && c->cpu.pc == 0x8005);
    adamcore_destroy(c);

    c = create(ADAMCORE_MACHINE_CV);
    adamcore_set_parallel_printer(c, print, NULL);
    c->cpu.io_write(c, 0x40, 'x');
    check("a ColecoVision has no such card", n_got == 0);
    adamcore_destroy(c);
    return failures != 0;
}
