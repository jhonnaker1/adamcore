/*
 * spinner_test: the controller ports' spinners.
 *
 * A Z80 program in RAM counts steps in its maskable interrupt the way OS7's
 * UPDATE_SPINNER does: a port's D4 low is its step, D5 low counts down and
 * high up. Each step the host turns has to be counted once, on its own port
 * and the right way, even while the program has interrupts off for a time,
 * and while its main loop reads the ports as well.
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

#define COUNT1 0x7000 /* the counters: signed bytes */
#define COUNT2 0x7001
#define IRQS   0x7002
#define LAST   0x7003 /* the main loop's last read of port $FC */
#define STEP   0x7004 /* the interrupt's last read with a step in it */

static int failures;

static void check(const char *name, int ok)
{
    printf("%-60s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

/* The interrupt, at $0038: a jump to RAM, as OS7's goes to the cartridge. */
static const uint8_t rst38[] = { 0xC3, 0x00, 0x62 };

static const uint8_t handler[] = {      /* $6200 */
    0xF5, 0xE5,                         /* PUSH AF; PUSH HL          */
    0x21, 0x02, 0x70, 0x34,             /* LD HL,IRQS; INC (HL)      */
    0x21, 0x00, 0x70,                   /* LD HL,COUNT1              */
    0xDB, 0xFC, 0xCD, 0x00, 0x63,       /* IN A,($FC); CALL count    */
    0x23, 0xDB, 0xFF, 0xCD, 0x00, 0x63, /* INC HL; IN A,($FF); CALL  */
    0xE1, 0xF1, 0xFB, 0xC9              /* POP HL; POP AF; EI; RET   */
};
static const uint8_t count[] = {        /* $6300 */
    0xCB, 0x67, 0xC0,                   /* BIT 4,A; RET NZ           */
    0x32, 0x04, 0x70,                   /* LD (STEP),A               */
    0xCB, 0x6F, 0x20, 0x02,             /* BIT 5,A; JR NZ,+2         */
    0x35, 0xC9, 0x34, 0xC9              /* DEC (HL); RET; INC (HL); RET */
};
/* $6100. The main loop reads port $FC all the time; with `off`, it keeps
 * interrupts disabled for a while between the short times they are on. */
static const uint8_t main_on[] = {
    0xED, 0x56, 0xFB,                   /* IM 1; EI                  */
    0xDB, 0xFC, 0x32, 0x03, 0x70,       /* IN A,($FC); LD (LAST),A   */
    0x18, 0xF9                          /* JR -7                     */
};
static const uint8_t main_off[] = {
    0xED, 0x56,                         /* IM 1                      */
    0xF3, 0x06, 0x60,                   /* DI; LD B,$60              */
    0xDB, 0xFC, 0x10, 0xFC,             /* IN A,($FC); DJNZ -4       */
    0xFB, 0x00, 0x00, 0x18, 0xF4        /* EI; NOP; NOP; JR -12      */
};
static const uint8_t main_never[] = {
    0xF3, 0xDB, 0xFC, 0x32, 0x03, 0x70, 0x18, 0xF9
};

static adamcore *start(const uint8_t *prog, size_t n)
{
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE];
    adamcore_config cfg;
    adamcore *c;

    memset(&cfg, 0, sizeof cfg);
    memcpy(&os7[0x38], rst38, sizeof rst38);
    cfg.start_machine = ADAMCORE_MACHINE_CV;
    cfg.os7_rom_data = os7;
    cfg.sgm = 1;
    cfg.audio_rate = 44100;
    c = adamcore_create(&cfg);
    if (!c) return NULL;
    c->sgm_ram_en = 1; /* room for the program */
    memcpy(&c->ram[0x6100], prog, n);
    memcpy(&c->ram[0x6200], handler, sizeof handler);
    memcpy(&c->ram[0x6300], count, sizeof count);
    c->cpu.pc = 0x6100;
    c->cpu.sp = 0x7F00;
    adamcore_run_frame(c);
    return c;
}

static void frames(adamcore *c, int n)
{
    while (n-- > 0) adamcore_run_frame(c);
}

static int counted(const adamcore *c, int one, int two)
{
    int a = (int8_t)c->ram[COUNT1], b = (int8_t)c->ram[COUNT2];
    if (a != one || b != two)
        printf("    counted %d and %d, not %d and %d\n", a, b, one, two);
    return a == one && b == two;
}

int main(void)
{
    static const struct { const uint8_t *p; size_t n; const char *what; }
    progs[2] = {
        { main_on, sizeof main_on, "interrupts on" },
        { main_off, sizeof main_off, "interrupts off most of the time" }
    };
    adamcore *c;
    int i, k;

    for (i = 0; i < 2; i++) {
        printf("%s\n", progs[i].what);
        c = start(progs[i].p, progs[i].n);
        if (!c) { fprintf(stderr, "create failed\n"); return 2; }

        frames(c, 5);
        check("  no turn, no interrupt", counted(c, 0, 0) && c->ram[IRQS] == 0);
        check("  D4 and D5 read 1", i == 1 || (c->ram[LAST] & 0x30) == 0x30);
        check("  the port reads $7F at rest", i == 1 || c->ram[LAST] == 0x7F);
        adamcore_set_joystick(c, 0, 0xBFFF);
        frames(c, 2);
        check("  and $3F with the left button", i == 1 || c->ram[LAST] == 0x3F);
        adamcore_set_joystick(c, 0, 0xFFFF);

        adamcore_turn_spinner(c, 0, 1);
        frames(c, 3);
        check("  one step up on port 1", counted(c, 1, 0));
        check("  D7 is high in it", (c->ram[STEP] & 0xB0) == 0xA0);
        adamcore_turn_spinner(c, 0, -3);
        frames(c, 3);
        check("  three down", counted(c, -2, 0));
        adamcore_turn_spinner(c, 1, 5);
        frames(c, 3);
        check("  five up on port 2", counted(c, -2, 5));

        for (k = 0; k < 10; k++) {
            adamcore_turn_spinner(c, 0, 4);
            adamcore_turn_spinner(c, 1, -7);
            frames(c, 1);
        }
        frames(c, 3);
        check("  both at once, ten frames running", counted(c, 38, -65));

        adamcore_turn_spinner(c, 0, 1000);
        frames(c, 5);
        check("  a fast turn stops at ADAMCORE_SPINNER_MAX",
              counted(c, 38 + ADAMCORE_SPINNER_MAX, -65));
        adamcore_turn_spinner(c, 2, 1);
        adamcore_turn_spinner(c, -1, 1);
        frames(c, 3);
        check("  no other ports", counted(c, 38 + ADAMCORE_SPINNER_MAX, -65));
        adamcore_destroy(c);
    }

    printf("interrupts never on\n");
    c = start(main_never, sizeof main_never);
    if (!c) { fprintf(stderr, "create failed\n"); return 2; }
    adamcore_turn_spinner(c, 0, 3);
    frames(c, 10);
    check("  nothing counted, and the port is back to 1s",
          c->ram[IRQS] == 0 && (c->ram[LAST] & 0x30) == 0x30 &&
          !c->cpu.irq_line);
    adamcore_turn_spinner(c, 0, 1);
    frames(c, 2);
    adamcore_request_reset(c, 1);
    adamcore_run_frame(c);
    check("  a reset ends a step", !c->spin[0].low && !c->cpu.irq_line);
    adamcore_destroy(c);

    if (failures) {
        fprintf(stderr, "\nspinner_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("\nspinner_test: PASS\n");
    return 0;
}
