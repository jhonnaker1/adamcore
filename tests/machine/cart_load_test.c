/*
 * cart_load_test: cfg.cart_path takes an image of up to 32K, and refuses a
 * bigger one, as adamcore_cart_insert does, instead of running its first 32K.
 *
 * Needs no ROMs. Writes cart_load_test.bin in the current directory, and
 * removes it.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore.h"
#include "adamcore_debug.h"

#define IMAGE "cart_load_test.bin"

static uint8_t os7[ADAMCORE_OS7_ROM_SIZE];
static uint8_t image[0x20000];
static int failures;

/* Creates a ColecoVision with the first `size` bytes of image[] as its
 * cartridge file; NULL when adamcore refuses it. */
static adamcore *with_cart(size_t size)
{
    adamcore_config cfg;
    adamcore *c;
    FILE *fp = fopen(IMAGE, "wb");
    if (!fp || fwrite(image, 1, size, fp) != size) {
        fprintf(stderr, "FAIL: can't write %s\n", IMAGE);
        failures++;
        if (fp) fclose(fp);
        return NULL;
    }
    fclose(fp);
    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.cart_path = IMAGE;
    cfg.start_machine = ADAMCORE_MACHINE_CV;
    cfg.audio_rate = 44100;
    c = adamcore_create(&cfg);
    remove(IMAGE);
    return c;
}

static void check(size_t size, int want)
{
    adamcore *c = with_cart(size);
    int ok = (c != NULL) == want;
    if (ok && c)
        ok = adamcore_peek(c, 0x8000) == image[0] &&
             adamcore_peek(c, (uint16_t)(0x8000 + size - 1)) == image[size - 1];
    if (c) adamcore_destroy(c);
    if (!ok) {
        fprintf(stderr, "FAIL: a %lu byte cartridge\n", (unsigned long)size);
        failures++;
    } else {
        printf("  ok  %6lu bytes: %s\n", (unsigned long)size,
               want ? "loaded" : "refused");
    }
}

int main(void)
{
    size_t i;
    for (i = 0; i < sizeof image; i++)
        image[i] = (uint8_t)(i * 7 + (i >> 8) + 1);
    check(0x2000, 1);
    check(0x8000, 1);  /* exactly the window */
    check(0x8001, 0);
    check(0x20000, 0); /* a 128K bank-switched image */
    if (failures) {
        fprintf(stderr, "\ncart_load_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("\ncart_load_test: PASS\n");
    return 0;
}
