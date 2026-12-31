/*
 * modem_test: Coleco's ADAMLink modem, ports $5E and $5F.
 *
 * Starts it, dials and calls as ADAMLink II, MADAM7 and Modem Chess do, through
 * the Z80's own bus handlers.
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
static char number[64];
static int dials, hang_ups, there;
static uint8_t sent[64];
static int n_sent;
static const char *to_adam = "";

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static void dial(void *ud, const char *n) { (void)ud; dials++; strcpy(number, n); }
static void hang_up(void *ud) { (void)ud; hang_ups++; there = 0; }
static int carrier(void *ud) { (void)ud; return there; }
static void send(void *ud, uint8_t v) { (void)ud; if (n_sent < 64) sent[n_sent++] = v; }
static int receive(void *ud) { (void)ud; return *to_adam ? (uint8_t)*to_adam++ : -1; }
static const adamcore_modem_ops ops = { dial, hang_up, carrier, send, receive };

#define COMMAND(v) c->cpu.io_write(c, 0x5F, (uint8_t)(v))
#define SEND(v)    c->cpu.io_write(c, 0x5E, (uint8_t)(v))
#define STATUS()   c->cpu.io_read(c, 0x5F)
#define DATA()     c->cpu.io_read(c, 0x5E)

/* Time goes by; a frame's end comes with it, as in a program's wait. */
static void wait_ms(int n)
{
    while (n > 0) {
        int now = n < 16 ? n : 16;
        c->cpu.cycles += (uint64_t)ADAM_CPU_CLOCK * now / 1000;
        n -= now;
        if (now == 16)
            machine_frame_tail(c);
    }
}

/* As ADAMLink II does it. */
static void dial_digits(const char *digits, int on, int off)
{
    for (; *digits; digits++) {
        int n = *digits == '0' ? 10 : *digits - '0';
        while (n--) {
            COMMAND(off);
            wait_ms(60);
            COMMAND(on);
            wait_ms(40);
        }
        wait_ms(800);
    }
}

/* Clocks from now until the status has bit. */
static long until(int bit)
{
    uint64_t start = c->cpu.cycles;
    while (!(STATUS() & bit) && c->cpu.cycles - start < ADAM_CPU_CLOCK)
        c->cpu.cycles += 20;
    return (long)(c->cpu.cycles - start);
}

static int near(long clocks, double ms)
{
    double want = ADAM_CPU_CLOCK * ms / 1000;
    return clocks > want * 0.98 && clocks < want * 1.02;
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

int main(void)
{
    long n;

    c = create(ADAMCORE_MACHINE_ADAM);
    if (!c) { fprintf(stderr, "create failed\n"); return 2; }
    check("no card: the ports float", STATUS() == 0xFF && DATA() == 0xFF);
    check("a card", adamcore_set_modem(c, &ops, 0, NULL));

    /* ADAMLink II: two that a synchronous start takes, reset, mode, command. */
    COMMAND(0x80); COMMAND(0x80); COMMAND(0x40); COMMAND(0xCF); COMMAND(0x25);
    check("ready to send, no carrier", STATUS() == 0x05);
    wait_ms(1000);
    COMMAND(0x27); COMMAND(0x07); COMMAND(0x27); /* off the hook */
    wait_ms(1500);
    dial_digits("5551", 0x27, 0x25);
    check("nothing is dialled between digits", dials == 0);
    dial_digits("290", 0x27, 0x25);
    wait_ms(2000);
    check("the number, as it was dialled", dials == 1 && !strcmp(number, "5551290"));
    check("still no carrier", !(STATUS() & 0x80));
    there = 1;
    check("the far end answers", (STATUS() & 0x80) != 0);

    /* 8 bits, 2 stop bits at 300 baud. */
    SEND('A');
    check("a byte is sent", n_sent == 1 && sent[0] == 'A');
    check("the transmitter isn't empty, but takes another", (STATUS() & 5) == 1);
    n = until(0x04);
    check("it takes 11 bits at 300 baud", near(n, 11 * 1000.0 / 300));
    to_adam = "hi";
    check("a byte has come", (STATUS() & 2) != 0);
    check("and is read", DATA() == 'h' && !(STATUS() & 2));
    n = until(0x02);
    check("the next one after 11 bits' time", near(n, 11 * 1000.0 / 300) && DATA() == 'i');
    adamcore_set_modem_speed(c, 1200);
    wait_ms(100);
    SEND('B');
    check("four times as fast at 1200", near(until(0x04), 11 * 1000.0 / 1200));
    adamcore_set_modem_speed(c, 300);

    /* The chip set up again during a call, as MADAM7 does. */
    COMMAND(0x40); COMMAND(0x4F); COMMAND(0x37);
    wait_ms(1000);
    check("a new start of the chip keeps the call", hang_ups == 0 && (STATUS() & 0x80));
    COMMAND(0x25);
    wait_ms(100);
    check("a moment off the line isn't the end", hang_ups == 0);
    wait_ms(200);
    check("longer is", hang_ups == 1 && !(STATUS() & 0x80));
    SEND('C');
    check("and nothing goes out any more", n_sent == 2);

    /* Modem Chess: two sync characters, on the hook and off it. */
    adamcore_request_reset(c, 0);
    COMMAND(0x40); COMMAND(0x4F); COMMAND(0x25);
    dials = hang_ups = 0;
    wait_ms(1000);
    COMMAND(0x27);
    wait_ms(600);
    dial_digits("9", 0x27, 0x25);
    wait_ms(3000);
    check("a pause: what there is so far", dials == 1 && !strcmp(number, "9"));
    dial_digits("12", 0x27, 0x25);
    wait_ms(3000);
    check("and then all of it", dials == 2 && !strcmp(number, "912"));
    COMMAND(0x25);
    wait_ms(1000);
    check("hung up once", hang_ups == 1);
    COMMAND(0x27);
    wait_ms(4000);
    COMMAND(0x25);
    wait_ms(1000);
    check("no number: nobody is called", dials == 2 && hang_ups == 1);

    /* Characters of 7 bits. */
    COMMAND(0x40); COMMAND(0x4B); COMMAND(0x27);
    wait_ms(500);
    dial_digits("1", 0x27, 0x25);
    wait_ms(3000);
    there = 1;
    n_sent = 0;
    SEND(0xC1);
    to_adam = "\xE8";
    check("7 bits", sent[0] == 0x41 && (STATUS() & 2) && DATA() == 0x68);
    hang_ups = 0;
    adamcore_set_modem(c, NULL, 0, NULL);
    check("the card is taken out, and the call ends", hang_ups == 1 && STATUS() == 0xFF);
    adamcore_destroy(c);

    c = create(ADAMCORE_MACHINE_CV);
    check("none in a ColecoVision", c && !adamcore_set_modem(c, &ops, 0, NULL));
    adamcore_destroy(c);
    printf("modem_test: %s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
