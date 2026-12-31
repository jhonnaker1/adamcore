/*
 * media_test: disk and data pack drives from image files (adamcore_media.h).
 *
 * Writes every block of a disk and a data pack through what the core was given,
 * reads them back, and looks where they are in the files. Then what isn't as it
 * should be: empty drives, blocks and files that aren't there or are cut short,
 * write protection.
 *
 * Makes its images in the current directory and removes them. Needs no ROMs and
 * never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore_media.h"
#include "machine.h"

#define TAPE2 ADAMCORE_BLOCK_TAPE2

static int failures;
static adamcore *C;
static adamcore_media *M;

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

static int status(int device)
{
    return C->an.blk_ops->status(C->an.blk_ud, device);
}

static int rd(int device, uint32_t block, uint8_t *buf)
{
    return C->an.blk_ops->read(C->an.blk_ud, device, block, buf);
}

static int wr(int device, uint32_t block, const uint8_t *buf)
{
    return C->an.blk_ops->write(C->an.blk_ud, device, block, buf);
}

static void make(const char *path, long size)
{
    FILE *f = fopen(path, "wb");
    while (f && size-- > 0) fputc(0, f);
    if (f) fclose(f);
}

static uint8_t at(int block, int i)
{
    return (uint8_t)(block * 7 + i / 512 * 101 + i);
}

static void image(const char *path, int device, int blocks, int interleaved)
{
    static uint8_t file[720 * 1024 + 1];
    uint8_t buf[1024], back[1024];
    int b, i, ok = 1, same = 1, placed;
    FILE *f;

    printf("%s, %d blocks, device %d\n", path, blocks, device);
    make(path, blocks * 1024L);
    check("  goes in", adamcore_media_insert(M, device, path) &&
          status(device) == ADAMCORE_BLOCK_OK &&
          adamcore_media_blocks(M, device) == (uint32_t)blocks &&
          adamcore_media_writable(M, device));
    /* Backwards, so that no write follows on from the one before. */
    for (b = blocks - 1; b >= 0; b--) {
        for (i = 0; i < 1024; i++) buf[i] = at(b, i);
        ok &= wr(device, (uint32_t)b, buf) == ADAMCORE_BLOCK_OK;
    }
    for (b = 0; b < blocks; b++) {
        ok &= rd(device, (uint32_t)b, back) == ADAMCORE_BLOCK_OK;
        for (i = 0; i < 1024; i++) same &= back[i] == at(b, i);
    }
    check("  every block is written and read", ok && same);
    check("  none past the end",
          rd(device, (uint32_t)blocks, back) == ADAMCORE_BLOCK_NO_BLOCK &&
          wr(device, (uint32_t)blocks, buf) == ADAMCORE_BLOCK_NO_BLOCK &&
          rd(device, 0xFFFFFFFFu, back) == ADAMCORE_BLOCK_NO_BLOCK);
    /* Still in the drive: what was written is in the file at once. */
    f = fopen(path, "rb");
    placed = f && fread(file, 1, sizeof file, f) == (size_t)blocks * 1024;
    if (f) fclose(f);
    for (b = 0; b < blocks; b++)
        for (i = 0; i < 1024; i++) {
            /* The second half: sector 5, 7, 1 or 3 of the track's eight. */
            static const int second[4] = {5, 7, 1, 3};
            long where = b * 1024L + i;
            if (interleaved && i >= 512)
                where = (b / 4 * 8 + second[b % 4]) * 512L + i - 512;
            placed &= file[where] == at(b, i);
        }
    check(interleaved ? "  5:1 interleaved in the file" : "  in order in the file",
          placed);
    adamcore_media_insert(M, device, NULL);
    remove(path);
}

static void drives(void)
{
    uint8_t one[1024], two[1024], back[1024];
    memset(one, 1, sizeof one);
    memset(two, 2, sizeof two);
    make("media_test1.ddp", 256 * 1024L);
    make("media_test2.ddp", 256 * 1024L);
    check("an empty drive says so", status(4) == ADAMCORE_BLOCK_NO_MEDIA &&
          status(TAPE2) == ADAMCORE_BLOCK_NO_MEDIA &&
          rd(7, 0, back) == ADAMCORE_BLOCK_NO_MEDIA &&
          wr(8, 0, one) == ADAMCORE_BLOCK_NO_MEDIA &&
          adamcore_media_blocks(M, 4) == 0 && !adamcore_media_writable(M, 4));
    check("no other devices", status(3) == ADAMCORE_BLOCK_NO_DRIVE &&
          status(9) == ADAMCORE_BLOCK_NO_DRIVE &&
          rd(2, 0, back) == ADAMCORE_BLOCK_NO_DRIVE &&
          !adamcore_media_insert(M, 3, "media_test1.ddp") &&
          adamcore_media_blocks(M, 9) == 0 && !adamcore_media_writable(M, 9));
    adamcore_media_insert(M, 8, "media_test1.ddp");
    adamcore_media_insert(M, TAPE2, "media_test2.ddp");
    wr(8, 5, one);
    wr(TAPE2, 5, two);
    check("the two data pack drives are apart",
          rd(8, 5, back) == ADAMCORE_BLOCK_OK && !memcmp(back, one, 1024) &&
          rd(TAPE2, 5, back) == ADAMCORE_BLOCK_OK && !memcmp(back, two, 1024));
    adamcore_media_yield_empty(M, 1);
    check("an empty one can be left to a FujiNet",
          status(4) == ADAMCORE_BLOCK_NO_DRIVE && status(8) == ADAMCORE_BLOCK_OK);
    adamcore_media_yield_empty(M, 0);

    check("a file that isn't there leaves the drive as it was",
          !adamcore_media_insert(M, 8, "media_test_none.ddp") &&
          rd(8, 5, back) == ADAMCORE_BLOCK_OK && !memcmp(back, one, 1024));
    make("media_test3.dsk", 1023);
    check("and so does one of less than a block",
          !adamcore_media_insert(M, 8, "media_test3.dsk") &&
          adamcore_media_blocks(M, 8) == 256);
    remove("media_test3.dsk");

    /* Two blocks: the first's second half, sector 5, is past its end. */
    make("media_test4.dsk", 2048);
    adamcore_media_insert(M, 4, "media_test4.dsk");
    check("a disk cut short is a bad block, and doesn't grow",
          rd(4, 0, back) == ADAMCORE_BLOCK_BAD_BLOCK &&
          wr(4, 0, one) == ADAMCORE_BLOCK_BAD_BLOCK &&
          adamcore_media_insert(M, 4, "media_test4.dsk") &&
          adamcore_media_blocks(M, 4) == 2);
    adamcore_media_insert(M, 4, NULL);
    remove("media_test4.dsk");
}

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
static void write_protected(void)
{
    uint8_t buf[1024] = {1}, back[1024];
    if (geteuid() == 0) return; /* who can write it anyway */
    make("media_test5.dsk", 160 * 1024L);
    chmod("media_test5.dsk", 0444);
    check("a file that can't be written is write-protected",
          adamcore_media_insert(M, 5, "media_test5.dsk") &&
          !adamcore_media_writable(M, 5) &&
          wr(5, 3, buf) == ADAMCORE_BLOCK_BAD_BLOCK &&
          rd(5, 3, back) == ADAMCORE_BLOCK_OK && back[0] == 0);
    adamcore_media_insert(M, 5, NULL);
    remove("media_test5.dsk");
}
#endif

int main(void)
{
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE], eos[ADAMCORE_EOS_ROM_SIZE],
        wp[ADAMCORE_WP_ROM_SIZE];
    adamcore_config cfg;

    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.eos_rom_data = eos;
    cfg.wp_rom_data = wp;
    cfg.start_machine = ADAMCORE_MACHINE_ADAM;
    C = adamcore_create(&cfg);
    M = adamcore_media_create();
    if (!C || !M) return 1;
    adamcore_media_connect(M, C);

    image("media_test.dsk", 4, 160, 1);
    image("media_test.dsk", 7, 720, 1);
    image("media_test.ddp", 8, 256, 0);
    image("media_test.ddp", TAPE2, 256, 0);
    /* Data packs in a disk drive, by name and by size. */
    image("media_test.DDP", 5, 128, 0);
    image("media_test.dsk", 5, 256, 0);
    drives();
#ifndef _WIN32
    write_protected();
#endif

    adamcore_destroy(C);
    adamcore_media_destroy(M);
    remove("media_test1.ddp");
    remove("media_test2.ddp");
    return failures != 0;
}
