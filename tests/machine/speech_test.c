/*
 * speech_test: the speech chip of the Eve SS-CC card, ports $48-$4B, and of the
 * ADAM Speech Synthesizer, ports $43-$45.
 *
 * The chip's own ROM is copyrighted, so it is given a program written here.
 * Needs no ROMs and never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adamcore.h"
#include "machine.h"

static int failures;
static uint8_t os7[ADAMCORE_OS7_ROM_SIZE], eos[ADAMCORE_EOS_ROM_SIZE],
    wp[ADAMCORE_WP_ROM_SIZE], rom[2048], turned[2048];
static unsigned at; /* in bits */

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

/* Bits as they are read, "0" and "1"; anything else is only for the eye. */
static void bits(const char *s)
{
    for (; *s; s++)
        if (*s == '0' || *s == '1') {
            if (*s == '1')
                rom[at >> 3] |= (uint8_t)(0x80 >> (at & 7));
            at++;
        }
}

/* Sound n starts here, on a byte. */
static void sound(int n)
{
    at = (at + 7) & ~7u;
    rom[2 * n] = (uint8_t)(0x07 | (at >> 3) >> 8 << 4);
    rom[2 * n + 1] = (uint8_t)(at >> 3);
}

static void program(void)
{
    int i;
    at = 0x100 * 8;
    sound(0); /* 10 periods of silence */
    for (i = 1; i < 64; i++) {
        rom[2 * i] = rom[0];
        rom[2 * i + 1] = rom[1];
    }
    bits("0101 1111  0000 0000");
    sound(1); /* amplitude 16 << 5, pitch 100, 4 periods; the end */
    bits("0010 1110  001 101  00100110  0000 0000");
    sound(2); /* noise */
    bits("0010 1110  001 101  00000000  0000 0000");
    sound(3); /* the sixth section, rung by a pulse; in a subroutine */
    bits("0001 1011 1000 0000  1000 1111  0000 0000");
    at = 0x180 * 8;
    bits("0001 1000  1000 0100  001 101 00100110  0000 000000 0000000 000000"
         "  01110110 00001001  0000 0000");
    sound(4); /* pitch 100, then a delta: 10 more, and 4 louder */
    bits("1000 1110  001 101  00100110  1000 1101  1000 01010"
         "  000 0000 0000 0000  0000 0000");
    sound(5); /* pitch 100, up 3 each period */
    bits("1000 1000  1100 0010  001 101 00100110");
    for (i = 0; i < 3; i++) bits("000 00000");
    bits("0000 000000  0000000 000000  00000 11000  0000 0000");
}

static int length(sp0256 *s)
{
    int n = 0;
    while (!sp0256_standby(s) && n < 100000) {
        sp0256_sample(s);
        n++;
    }
    return n;
}

/* The samples from this pulse to the next, and its height. */
static int period(sp0256 *s, int *height)
{
    int n = 0, v;
    do v = sp0256_sample(s); while (v == 0 && ++n < 1000);
    *height = v;
    return n + 1;
}

static void chip(void)
{
    static sp0256 s;
    int i, h, up = 0, down = 0, other = 0, max = 0;
    for (i = 0; i < 2048; i++) {
        int b;
        for (b = 0, turned[i] = 0; b < 8; b++)
            turned[i] |= (uint8_t)((rom[i] >> b & 1) << (7 - b));
    }
    check("neither all 0 nor short is a ROM",
          !sp0256_set_rom(&s, os7, 2048) && !sp0256_set_rom(&s, rom, 1024));
    check("without a ROM it is ready, and silent",
          (sp0256_load(&s, 1), sp0256_standby(&s)) && sp0256_sample(&s) == 0);
    check("a ROM with its bits turned round is the same",
          sp0256_set_rom(&s, turned, 2048) && !memcmp(s.rom, rom, 2048));
    check("ready", sp0256_standby(&s));
    sp0256_load(&s, 0);
    check("not ready once it has something to say", !sp0256_standby(&s));
    check("10 periods of silence are 64 ms", length(&s) == 641);

    sp0256_load(&s, 1);
    while (s.repeat == 0 || !s.pitch) sp0256_sample(&s);
    period(&s, &h);
    check("a pulse of 16 << 5 every 100 samples",
          period(&s, &h) == 100 && h == 16 << 5 && period(&s, &h) == 100);
    length(&s);
    check("goes on after its end", period(&s, &h) <= 100 && h == 16 << 5);
    sp0256_load(&s, 0);
    length(&s);
    check("until a pause", period(&s, &h) > 900);

    sp0256_load(&s, 2);
    while (sp0256_standby(&s) || s.halted) sp0256_sample(&s);
    for (i = 0; i < 200; i++) {
        int v = sp0256_sample(&s);
        if (v == 512) up++; else if (v == -512) down++; else other++;
    }
    check("noise goes both ways", up > 60 && down > 60 && other == 0);

    sp0256_load(&s, 0);
    length(&s);
    sp0256_load(&s, 4);
    period(&s, &h);
    check("a delta: 10 slower, and louder",
          period(&s, &h) == 100 && h == 20 << 5 && period(&s, &h) == 110);
    sp0256_load(&s, 0);
    length(&s);
    sp0256_load(&s, 5);
    period(&s, &h);
    check("interpolation: 3 slower each time",
          period(&s, &h) == 100 && period(&s, &h) == 103 && period(&s, &h) == 106);

    sp0256_load(&s, 0);
    length(&s);
    sp0256_load(&s, 3);
    for (i = 0; i < 400; i++) {
        int v = abs(sp0256_sample(&s));
        if (v > max) max = v;
    }
    check("a subroutine, and a filter that rings", max > 512 && max < 4095);
}

#define OUT(p, v) c->cpu.io_write(c, (p), (uint8_t)(v))
#define IN(p)     c->cpu.io_read(c, (p))

static int64_t get(void *ud) { (void)ud; return 0; }

static int loudest(adamcore *c)
{
    static int16_t out[735];
    int f, i, max = 0;
    for (f = 0; f < 20; f++) {
        adamcore_run_frame(c);
        adamcore_render_audio(c, out, 735);
        for (i = 0; i < 735; i++)
            if (abs(out[i]) > max) max = abs(out[i]);
    }
    return max;
}

static void card(void)
{
    static const adamcore_clock_ops ops = { get, NULL };
    adamcore_config cfg;
    adamcore *c;
    int before, n;
    memset(&cfg, 0, sizeof cfg);
    os7[0] = eos[0] = wp[0] = 0x18; /* JR to itself */
    os7[1] = eos[1] = wp[1] = 0xFE;
    cfg.os7_rom_data = os7;
    cfg.eos_rom_data = eos;
    cfg.wp_rom_data = wp;
    c = adamcore_create(&cfg);
    if (!c) {
        check("a machine", 0);
        return;
    }
    check("no speech without the card", !adamcore_set_speech_rom(c, rom, 2048));
    adamcore_set_clock(c, &ops, NULL);
    OUT(0x4B, 0x81);
    check("the card without the ROM is ready", IN(0x4A) & 1);
    check("the card takes the ROM", adamcore_set_speech_rom(c, rom, 2048));
    OUT(0x4B, 0x81); /* as ADAMtalk does */
    check("ready", IN(0x4A) & 1);
    before = loudest(c);
    OUT(0x48, 1);
    OUT(0x49, 0x81);
    OUT(0x49, 0x00);
    check("busy", !(IN(0x4A) & 1));
    n = loudest(c);
    check("ready again, with the sound still on", (IN(0x4A) & 1) && n > before + 500);
    adamcore_set_speech_volume(c, 25);
    loudest(c);
    check("quieter at a quarter of the volume", loudest(c) < n * 2 / 3);
    adamcore_set_speech_volume(c, 0);
    loudest(c);
    check("silent at none", loudest(c) <= before);
    adamcore_set_speech_volume(c, 100);
    loudest(c);
    check("and back", loudest(c) > n * 2 / 3);
    OUT(0x48, 0);
    OUT(0x49, 0x80);
    OUT(0x49, 0x00);
    loudest(c);
    check("silent after a pause", loudest(c) <= before);
    OUT(0x48, 1);
    OUT(0x49, 0x80);
    loudest(c);
    adamcore_request_reset(c, 0);
    loudest(c);
    check("silent after a reset", loudest(c) <= before);
    adamcore_set_clock(c, NULL, NULL);
    check("no card, no ports", IN(0x4A) == 0xFF);
    adamcore_destroy(c);
}

/* The other card, on a machine of its own. */
static void synthesizer(int cv)
{
    static const adamcore_clock_ops ops = { get, NULL };
    adamcore_config cfg;
    adamcore *c;
    int before, n;
    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    if (cv)
        cfg.start_machine = ADAMCORE_MACHINE_CV;
    else {
        cfg.eos_rom_data = eos;
        cfg.wp_rom_data = wp;
    }
    c = adamcore_create(&cfg);
    if (!c) {
        check("a machine", 0);
        return;
    }
    printf("The synthesizer, %s:\n", cv ? "ColecoVision" : "ADAM");
    check("not there, no ports", IN(0x44) == 0xFF);
    check("fitted without a ROM", adamcore_set_synthesizer(c, 1, NULL, 0));
    OUT(0x43, 1);
    check("ready, and nothing on the other lines", IN(0x44) == 0xFE);
    check("no ROM of its is refused, and leaves it ready",
          !adamcore_set_synthesizer(c, 1, os7, 2048) && IN(0x44) == 0xFE);
    check("takes the ROM", adamcore_set_synthesizer(c, 1, rom, 2048));
    before = loudest(c);
    OUT(0x45, 0);
    check("ready", !(IN(0x44) & 1));
    OUT(0x43, 0xC1); /* two bits aren't connected */
    check("full", IN(0x44) & 1);
    n = loudest(c);
    check("ready again, with the sound still on", !(IN(0x44) & 1) && n > before + 500);
    OUT(0x42, 0);
    OUT(0x46, 0);
    check("the ports beside it aren't its", loudest(c) > before + 500);
    adamcore_request_reset(c, 0);
    check("nor is the machine's reset", loudest(c) > before + 500);
    OUT(0x45, 0);
    loudest(c);
    check("its own reset silences it", loudest(c) <= before);
    OUT(0x43, 0);
    while (IN(0x44) & 1) adamcore_run_frame(c);
    OUT(0x43, 0);
    check("speaking, it takes one more", IN(0x44) & 1);
    OUT(0x43, 1);
    loudest(c);
    IN(0x45);
    loudest(c);
    check("a read resets it too", loudest(c) <= before);
    if (!cv) {
        adamcore_set_clock(c, &ops, NULL);
        adamcore_set_speech_rom(c, rom, 2048);
        OUT(0x43, 1);
        loudest(c);
        check("beside the clock card: each its own chip",
              !(IN(0x44) & 1) && c->synth.pitch && !c->clock.speech.pitch);
        adamcore_set_clock(c, NULL, NULL);
        check("which can go", loudest(c) > before + 500);
    }
    adamcore_set_synthesizer(c, 0, NULL, 0);
    loudest(c);
    check("taken out", IN(0x44) == 0xFF && loudest(c) <= before);
    adamcore_destroy(c);
}

int main(void)
{
    program();
    chip();
    card();
    synthesizer(0);
    synthesizer(1);
    printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
