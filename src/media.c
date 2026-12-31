/*
 * adamcore - disk and data pack drives from image files (adamcore_media.h)
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A disk's track has eight sectors of 512 bytes, and its four blocks are in
 * sectors 0 and 5, 2 and 7, 4 and 1, 6 and 3. So a block's first half is where it
 * would be without the interleave, and its second is 2560 bytes after that, or
 * 1536 before it. How it is known is in PROVENANCE.md.
 */

#include "adamcore_media.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DRIVES 6 /* nodes 4-8, and the second data pack drive */
#define HALF   (ADAMCORE_BLOCK_SIZE / 2)
#define PACK   (256L * 1024)

typedef struct {
    FILE *file; /* NULL: empty */
    long size;
    int writable;
    int interleaved;
} drive;

struct adamcore_media {
    drive drives[DRIVES];
    int yield_empty;
};

static int drive_index(int device)
{
    if (device == ADAMCORE_BLOCK_TAPE2) return DRIVES - 1;
    return device >= 4 && device <= 8 ? device - 4 : -1;
}

/* Where a block's halves are in the file. Returns 0 if one is past its end,
 * which an image that stops within a track has. */
static int find_block(const drive *d, uint32_t block, long *lo, long *hi)
{
    *lo = (long)block * ADAMCORE_BLOCK_SIZE;
    if (!d->interleaved)
        *hi = *lo + HALF;
    else
        *hi = block % 4 < 2 ? *lo + 5 * HALF : *lo - 3 * HALF;
    return *hi + HALF <= d->size;
}

static int read_half(FILE *f, long at, uint8_t *buf)
{
    return fseek(f, at, SEEK_SET) == 0 && fread(buf, 1, HALF, f) == HALF;
}

static int write_half(FILE *f, long at, const uint8_t *buf)
{
    return fseek(f, at, SEEK_SET) == 0 && fwrite(buf, 1, HALF, f) == HALF;
}

/* What a drive says before its blocks are looked at. */
static int drive_state(const adamcore_media *m, int device)
{
    int n = drive_index(device);
    if (n < 0) return ADAMCORE_BLOCK_NO_DRIVE;
    if (m->drives[n].file) return ADAMCORE_BLOCK_OK;
    return m->yield_empty ? ADAMCORE_BLOCK_NO_DRIVE : ADAMCORE_BLOCK_NO_MEDIA;
}

static int media_status(void *ud, int device)
{
    return drive_state(ud, device);
}

static int media_read(void *ud, int device, uint32_t block, uint8_t *buf)
{
    adamcore_media *m = ud;
    int state = drive_state(m, device);
    const drive *d;
    long lo, hi;

    if (state != ADAMCORE_BLOCK_OK) return state;
    d = &m->drives[drive_index(device)];
    if (block >= (uint32_t)(d->size / ADAMCORE_BLOCK_SIZE))
        return ADAMCORE_BLOCK_NO_BLOCK;
    if (!find_block(d, block, &lo, &hi) || !read_half(d->file, lo, buf) ||
        !read_half(d->file, hi, buf + HALF))
        return ADAMCORE_BLOCK_BAD_BLOCK;
    return ADAMCORE_BLOCK_OK;
}

static int media_write(void *ud, int device, uint32_t block, const uint8_t *buf)
{
    adamcore_media *m = ud;
    int state = drive_state(m, device);
    const drive *d;
    long lo, hi;

    if (state != ADAMCORE_BLOCK_OK) return state;
    d = &m->drives[drive_index(device)];
    if (block >= (uint32_t)(d->size / ADAMCORE_BLOCK_SIZE))
        return ADAMCORE_BLOCK_NO_BLOCK;
    /* Flushed, so that the guest hears of a full host disk, and what it saved
     * is in the file whatever becomes of the host. */
    if (!d->writable || !find_block(d, block, &lo, &hi) ||
        !write_half(d->file, lo, buf) || !write_half(d->file, hi, buf + HALF) ||
        fflush(d->file) != 0)
        return ADAMCORE_BLOCK_BAD_BLOCK;
    return ADAMCORE_BLOCK_OK;
}

static int is_named_ddp(const char *path)
{
    static const char ext[] = ".ddp";
    size_t len = strlen(path), i;
    if (len < 4) return 0;
    for (i = 0; i < 4; i++) {
        char c = path[len - 4 + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != ext[i]) return 0;
    }
    return 1;
}

adamcore_media *adamcore_media_create(void)
{
    return calloc(1, sizeof(adamcore_media));
}

void adamcore_media_destroy(adamcore_media *m)
{
    int n;
    if (!m) return;
    for (n = 0; n < DRIVES; n++)
        if (m->drives[n].file) fclose(m->drives[n].file);
    free(m);
}

void adamcore_media_connect(adamcore_media *m, adamcore *c)
{
    static const adamcore_block_ops ops = {media_status, media_read,
                                           media_write};
    adamcore_set_block_ops(c, &ops, m);
}

int adamcore_media_insert(adamcore_media *m, int device, const char *path)
{
    int n = drive_index(device);
    drive d = {NULL, 0, 0, 0};

    if (n < 0) return 0;
    if (path) {
        d.file = fopen(path, "r+b");
        d.writable = d.file != NULL;
        if (!d.file) d.file = fopen(path, "rb");
        if (!d.file) return 0;
        if (fseek(d.file, 0, SEEK_END) != 0 ||
            (d.size = ftell(d.file)) < ADAMCORE_BLOCK_SIZE) {
            fclose(d.file);
            return 0;
        }
        d.interleaved = device < 8 && d.size != PACK && !is_named_ddp(path);
    }
    if (m->drives[n].file) fclose(m->drives[n].file);
    m->drives[n] = d;
    return 1;
}

uint32_t adamcore_media_blocks(const adamcore_media *m, int device)
{
    int n = drive_index(device);
    return n < 0 ? 0 : (uint32_t)(m->drives[n].size / ADAMCORE_BLOCK_SIZE);
}

int adamcore_media_writable(const adamcore_media *m, int device)
{
    int n = drive_index(device);
    return n >= 0 && m->drives[n].writable;
}

void adamcore_media_yield_empty(adamcore_media *m, int on)
{
    m->yield_empty = on;
}
