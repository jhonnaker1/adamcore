/*
 * printer_test: the printer (AdamNet node 2) served by the host.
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

#define PCB 0xFEC0

static adamcore *C;
static uint16_t dcb0;
static int failures;
static uint8_t got[256];
static int got_n, calls, too_long;

static void check(const char *name, int ok)
{
    printf("%-56s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static void print(void *ud, const uint8_t *data, int n)
{
    if (ud != &got_n || n < 1 || n > ADAMCORE_PRINTER_MAX) too_long = 1;
    memcpy(got + got_n, data, (size_t)n);
    got_n += n;
    calls++;
}

static uint8_t post(uint8_t cmd, uint16_t buf, uint16_t len)
{
    uint8_t *m = C->ram;
    memset(&m[dcb0], 0, 21);
    m[dcb0 + 1] = (uint8_t)buf;
    m[dcb0 + 2] = (uint8_t)(buf >> 8);
    m[dcb0 + 3] = (uint8_t)len;
    m[dcb0 + 4] = (uint8_t)(len >> 8);
    m[dcb0 + 16] = 2; /* the printer */
    m[dcb0 + 0] = cmd;
    adamcore_run_frame(C);
    return m[dcb0];
}

int main(void)
{
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE];
    adamcore_config cfg;
    uint8_t *m;
    int i;

    memset(&cfg, 0, sizeof cfg);
    cfg.start_machine = ADAMCORE_MACHINE_CV; /* no EOS roll call */
    cfg.os7_rom_data = os7;
    cfg.audio_rate = 44100;
    C = adamcore_create(&cfg);
    if (!C) { fprintf(stderr, "create failed\n"); return 2; }
    m = C->ram;
    m[PCB] = 0;
    m[PCB + 3] = 1;
    dcb0 = PCB + 4;

    check("no printer: a time-out, as any empty address", post(1, 0, 0) == 0x9B);

    adamcore_set_printer(C, print, &got_n);
    check("STATUS completes 0x80", post(1, 0, 0) == 0x80);
    check("  a character device, 16 bytes at most",
          m[dcb0 + 17] == 16 && m[dcb0 + 18] == 0 && m[dcb0 + 19] == 0);
    check("RESET completes 0x80, and prints nothing",
          post(2, 0, 0) == 0x80 && calls == 0);

    m[0x4000] = 'A';
    check("a character", post(3, 0x4000, 1) == 0x80 && got_n == 1 && got[0] == 'A');
    got_n = calls = 0;
    for (i = 0; i < 40; i++) m[(uint16_t)(0xFFF0 + i)] = (uint8_t)(0x20 + i);
    check("40 bytes, across the end of memory",
          post(3, 0xFFF0, 40) == 0x80 && got_n == 40 && calls == 3 && !too_long);
    for (i = 0; i < 40 && got[i] == 0x20 + i; i++) ;
    check("  all there, in order", i == 40);
    got_n = calls = 0;
    check("nothing to print", post(3, 0x4000, 0) == 0x80 && calls == 0);
    check("a READ gets a NAK", post(4, 0x4000, 1) == 0x8C);

    adamcore_set_printer(C, NULL, NULL);
    check("taken away: a time-out again", post(3, 0x4000, 1) == 0x9B && calls == 0);

    adamcore_destroy(C);
    if (failures) {
        fprintf(stderr, "\nprinter_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("\nprinter_test: PASS\n");
    return 0;
}
