/*
 * serial_test: a serial card's 2651, ports $44, $4C, $54 and $5C.
 *
 * Starts it as TDOS does, sends and receives through the Z80's own bus
 * handlers, and checks how long it is busy.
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
static adamcore *c;
static uint8_t sent[64];
static int n_sent;
static const char *to_adam = "";

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static void send(void *ud, uint8_t v) { (void)ud; if (n_sent < 64) sent[n_sent++] = v; }
static int receive(void *ud) { (void)ud; return *to_adam ? (uint8_t)*to_adam++ : -1; }
static const adamcore_serial_ops ops = { send, receive };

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

static void start(int port, int mode2)
{
    IN(port + 3);
    OUT(port + 3, 0);
    OUT(port + 2, 0x4E);
    OUT(port + 2, mode2);
    OUT(port + 3, 0x27);
    IN(port);
}

/* The clocks from a byte's write until bit is set in the status. */
static unsigned busy(int port, int bit)
{
    unsigned t = 0;
    while (!(IN(port + 1) & bit) && t < 10000000) {
        c->cpu.cycles += 10;
        t += 10;
    }
    return t;
}

static int near(unsigned a, unsigned b) { return a + 20 >= b && a <= b + 20; }

int main(void)
{
    static const int ports[4] = { 0x44, 0x4C, 0x54, 0x5C };
    unsigned t;
    int i, ok;

    c = create(ADAMCORE_MACHINE_ADAM);
    if (!c) return 1;
    for (ok = 1, i = 0; i < 4; i++)
        ok &= IN(ports[i]) == 0xFF && IN(ports[i] + 1) == 0xFF;
    check("no card: the ports read as FF", ok);
    check("no card at other ports", !adamcore_set_serial(c, 0x48, &ops, NULL)
          && !adamcore_set_serial(c, 0x40, &ops, NULL)
          && !adamcore_set_serial(c, 0x64, &ops, NULL)
          && !adamcore_set_serial(c, 0x46, &ops, NULL));

    for (ok = 1, i = 0; i < 4; i++) {
        int j;
        adamcore_set_serial(c, ports[i], &ops, NULL);
        for (j = 0; j < 4; j++)
            ok &= (IN(ports[j] + 1) == 0xFF) == (i != j);
        adamcore_set_serial(c, ports[i], NULL, NULL);
    }
    check("each card is at its own four ports only", ok);

    adamcore_set_serial(c, 0x54, &ops, NULL);
    check("off: nothing can be sent", !(IN(0x55) & 5));
    start(0x54, 0x3F);
    IN(0x57);
    check("the mode registers read back in turn", IN(0x56) == 0x4E && IN(0x56) == 0x3F
          && IN(0x56) == 0x4E);
    check("reading the command starts them again", IN(0x57) == 0x27 && IN(0x56) == 0x4E);
    check("ready to send, nothing received", (IN(0x55) & 7) == 5);

    c->cpu.cycles = 1000000;
    OUT(0x54, 'A');
    check("a byte goes out", n_sent == 1 && sent[0] == 'A');
    check("one more fits behind it", (IN(0x55) & 5) == 1);
    OUT(0x54, 'B');
    check("and then none", (IN(0x55) & 5) == 0 && n_sent == 2 && sent[1] == 'B');
    /* 10 bits at 19200 baud. */
    t = busy(0x54, 1);
    check("room again after a character's time", near(t, ADAM_CPU_CLOCK / 1920));
    t = busy(0x54, 4);
    check("and empty after another", near(t, ADAM_CPU_CLOCK / 1920));
    start(0x54, 0x3A);
    OUT(0x54, 'C');
    check("2400 baud is eight times slower", near(busy(0x54, 4), ADAM_CPU_CLOCK / 240));

    to_adam = "xy";
    check("a byte comes in", (IN(0x55) & 2) && (IN(0x55) & 2) && IN(0x54) == 'x');
    check("the next not before its time", !(IN(0x55) & 2));
    check("but then", near(busy(0x54, 2), ADAM_CPU_CLOCK / 240) && IN(0x54) == 'y');
    c->cpu.cycles += 100000;
    check("and that was all", !(IN(0x55) & 2));

    n_sent = 0;
    OUT(0x57, 0xA7);
    OUT(0x54, 'L');
    check("looped back, a byte comes in and none goes out",
          (IN(0x55) & 2) && IN(0x54) == 'L' && n_sent == 0);
    OUT(0x57, 0);
    OUT(0x54, 'H');
    check("transmitter off: the byte waits", n_sent == 0);
    OUT(0x57, 0x27);
    check("until it is on", n_sent == 1 && sent[0] == 'H');

    adamcore_request_reset(c, 0);
    adamcore_run_frame(c);
    check("a reset turns it off", IN(0x57) == 0 && !(IN(0x55) & 1));
    adamcore_set_serial(c, 0x54, NULL, NULL);
    check("the card taken out", IN(0x55) == 0xFF);
    adamcore_destroy(c);

    c = create(ADAMCORE_MACHINE_CV);
    check("none in a ColecoVision", !adamcore_set_serial(c, 0x54, &ops, NULL)
          && IN(0x55) == 0xFF);
    adamcore_destroy(c);
    return failures != 0;
}
