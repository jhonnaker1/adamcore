/*
 * blank_test: new, empty disks, data packs and hard drives (adamcore_blank.h):
 * their sizes, what EOS, CP/M and AJM Software's hard disk system need on them,
 * where that is in the image, and that no file is written over.
 *
 * Makes its images in the current directory and removes them. Needs no ROMs and
 * never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adamcore_blank.h"

static int failures;

static void check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) failures++;
}

/* The image of a kind, by way of a file. NULL if that isn't right. */
static uint8_t *image(int kind, const char *path, size_t size)
{
    uint8_t *d = malloc(size + 1);
    FILE *f;
    size_t n = 0;
    remove(path);
    if (!d || !adamcore_blank_create(path, kind)) return NULL;
    f = fopen(path, "rb");
    if (f) {
        n = fread(d, 1, size + 1, f);
        fclose(f);
    }
    remove(path);
    if (n == size && adamcore_blank_sectors(kind) * 512u == size) return d;
    free(d);
    return NULL;
}

static unsigned get16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

static int all(const uint8_t *d, size_t from, size_t to, int v)
{
    while (from < to)
        if (d[from++] != v) return 0;
    return 1;
}

static void eos(int kind, const char *path, const char *name, unsigned blocks,
                unsigned dir, unsigned free_blocks)
{
    static const char *const names[3] = {"BOOT", "DIRECTORY", "BLOCKS LEFT"};
    uint8_t *d = image(kind, path, blocks * 1024), *v, *e;
    char text[80], want[12];
    int i, ok;

    snprintf(text, sizeof text, "%s: %u blocks", path, blocks);
    check(text, d != NULL);
    if (!d) return;
    check("  starts SmartWriter", !memcmp(d, "\xC3\xE7\xFC", 3));
    /* Block 1: a disk's is in sectors 2 and 7. */
    v = d + 1024;
    memset(want, ' ', 12);
    memcpy(want, name, strlen(name));
    want[strlen(name)] = 3;
    check("  the volume's name, size and mark", !memcmp(v, want, 12) &&
          v[12] == (0x80 | dir) && !memcmp(v + 13, "\x55\xAA\x00\xFF", 4) &&
          get16(v + 17) == blocks && get16(v + 19) == 0);
    for (ok = 1, i = 0; i < 3; i++) {
        e = v + 26 * (i + 1);
        ok &= !memcmp(e, names[i], strlen(names[i])) && e[strlen(names[i])] == 3;
    }
    e = v + 52;
    ok &= get16(e + 13) == 1 && get16(e + 17) == dir && get16(e + 19) == dir;
    e = v + 78;
    ok &= get16(e + 13) == 1 + dir && get16(e + 17) == free_blocks;
    check("  its three entries, and the blocks left", ok);
    /* Nothing else, the directory's second half (sector 7 or 3) included. */
    check("  and nothing else", all(d, 3, 1024, 0) && all(v, 104, 512, 0) &&
          all(d, 1536, blocks * 1024, 0));
    free(d);
}

static void cpm(int kind, const char *path, unsigned blocks, int disk)
{
    uint8_t *d = image(kind, path, blocks * 1024);
    /* Block 0's second half: sector 5 of a disk, 1 of a data pack. */
    size_t second = disk ? 5 * 512 : 512;
    check(path, d && !memcmp(d, "\xC3\xE7\xFC", 3) && all(d, 3, 512, 0) &&
          all(d, second, second + 512, 0) && all(d, 512, second, 0xE5) &&
          all(d, second + 512, blocks * 1024, 0xE5));
    free(d);
}

static void hard_drive(int kind, unsigned cylinders, unsigned heads,
                       unsigned sectors, uint32_t size)
{
    uint8_t first[512], other[512];
    uint32_t n;
    int ok = adamcore_blank_sectors(kind) == size;
    /* One head more than AJM's system is told. */
    ok &= size == cylinders * (heads + 1) * sectors;
    adamcore_blank_sector(kind, "", 0, first);
    ok &= first[0] == 0xC3 && get16(first + 1) == 0xC8D0 && first[0xD0] == 0x31;
    ok &= get16(first + 3) == cylinders && first[5] == heads - 1 &&
          first[6] == sectors && first[7] == heads * sectors;
    for (n = 1; n < size; n++) {
        adamcore_blank_sector(kind, "", n, other);
        if (!all(other, 0, 512, 0xE5)) break;
    }
    check(cylinders == 615 ? "a hard drive of 20 MB" : "a hard drive of 40 MB",
          ok && n == size);
}

int main(void)
{
    uint8_t s[512];
    char back[8] = "";
    FILE *f;

    eos(ADAMCORE_BLANK_DISK_160K, "blank_test.dsk", "blank_test", 160, 1, 158);
    eos(ADAMCORE_BLANK_DISK_320K, "./b.dsk", "b", 320, 2, 317);
    eos(ADAMCORE_BLANK_DISK_720K, "blank_test_long_name.dsk", "blank_test_", 720,
        3, 716);
    eos(ADAMCORE_BLANK_PACK_256K, "./blank_t.1.ddp", "blank_t.1", 256, 1, 253);
    cpm(ADAMCORE_BLANK_CPM_DISK_160K, "blank_test_cpm.dsk", 160, 1);
    cpm(ADAMCORE_BLANK_CPM_PACK_256K, "blank_test_cpm.ddp", 256, 0);
    hard_drive(ADAMCORE_BLANK_HARD_DRIVE_20MB, 615, 4, 17, 52275);
    hard_drive(ADAMCORE_BLANK_HARD_DRIVE_40MB, 560, 6, 26, 101920);

    f = fopen("blank_test.dsk", "wb");
    if (f) {
        fputs("keep me", f);
        fclose(f);
    }
    check("a file that is there is left alone",
          !adamcore_blank_create("blank_test.dsk", ADAMCORE_BLANK_DISK_160K));
    f = fopen("blank_test.dsk", "rb");
    check("with what is in it", f && fread(back, 1, 7, f) == 7 && !strcmp(back, "keep me"));
    if (f) fclose(f);
    remove("blank_test.dsk");
    adamcore_blank_sector(ADAMCORE_BLANK_DISK_160K, "x", 320, s);
    check("no such kind, folder or sector",
          !adamcore_blank_sectors(-1) && !adamcore_blank_sectors(ADAMCORE_BLANK_KINDS) &&
          !adamcore_blank_create("blank_test.dsk", ADAMCORE_BLANK_KINDS) &&
          !adamcore_blank_create("no/such/folder/x.dsk", 0) && all(s, 0, 512, 0));
    return failures != 0;
}
