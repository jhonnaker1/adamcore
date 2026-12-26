/*
 * palette_test: adamcore_set_palette changes the colours of a running machine
 * to exactly those it would have had with cfg.palette, and disturbs nothing
 * else.
 *
 * Needs no ROMs.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore.h"
#include "adamcore_debug.h"

#define FB_BYTES (ADAMCORE_FB_WIDTH * ADAMCORE_FB_HEIGHT * sizeof(uint16_t))

/* Backdrop light blue (VDP register 7 = 5), then spin. */
static const uint8_t program[] = {
    0x3E, 0x05, 0xD3, 0xBF, /* LD A,5   ; OUT ($BF),A */
    0x3E, 0x87, 0xD3, 0xBF, /* LD A,$87 ; OUT ($BF),A */
    0x18, 0xFE              /* JR $ */
};

static uint8_t os7[ADAMCORE_OS7_ROM_SIZE];
static int failures;

static void check(const char *what, int palette, int ok)
{
    printf("  %s palette %d: %s\n", ok ? "ok " : "FAIL", palette, what);
    if (!ok) failures++;
}

static adamcore *create(int palette)
{
    adamcore_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.start_machine = ADAMCORE_MACHINE_CV;
    cfg.audio_rate = 44100;
    cfg.palette = palette;
    return adamcore_create(&cfg);
}

int main(void)
{
    static const int order[] = { 1, 2, 3, 0, 3, 7, 3, -1 };
    adamcore *c;
    unsigned i;
    int k;

    memcpy(os7, program, sizeof program);
    c = create(0);
    if (!c) { fprintf(stderr, "create failed\n"); return 1; }
    for (k = 0; k < 3; k++) adamcore_run_frame(c);

    for (i = 0; i < sizeof order / sizeof order[0]; i++) {
        int p = order[i], changed;
        adamcore_z80_regs before, after;
        adamcore *fresh = create(p);
        if (!fresh) { fprintf(stderr, "create failed\n"); return 1; }
        for (k = 0; k < 3; k++) adamcore_run_frame(fresh);

        adamcore_get_regs(c, &before);
        adamcore_set_palette(c, p);
        adamcore_get_regs(c, &after);
        check("the CPU is left alone", p,
              before.pc == after.pc && before.cycles == after.cycles);
        check("the 16 colours are those of cfg.palette", p,
              !memcmp(adamcore_palette565(c), adamcore_palette565(fresh),
                      16 * sizeof(uint16_t)));
        changed = adamcore_run_frame(c);
        check("run_frame reports a changed picture", p, changed == 1);
        check("the whole picture has them, borders too", p,
              !memcmp(adamcore_framebuffer(c, NULL, NULL),
                      adamcore_framebuffer(fresh, NULL, NULL), FB_BYTES));
        check("and then it is still again", p, adamcore_run_frame(c) == 0);
        adamcore_destroy(fresh);
    }
    adamcore_destroy(c);

    if (failures) {
        fprintf(stderr, "\npalette_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("\npalette_test: PASS\n");
    return 0;
}
