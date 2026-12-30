/*
 * adamcore - disk and data pack drives from image files
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Optional: the core doesn't use this. It is a ready-made adamcore_block_ops for
 * a host that keeps its disks and data packs in files, and only needs stdio.
 *
 *     adamcore_media *m = adamcore_media_create();
 *     adamcore_media_connect(m, core);
 *     adamcore_media_insert(m, 4, "game.dsk");
 *
 * An image is the medium's 1K blocks. In a data pack's (.ddp) they are in order.
 * In a disk's (.dsk) the sectors of 512 bytes are as they are on the disk, 5:1
 * interleaved, as FujiNet keeps them too. Disks of any size do: 160K, 320K, 720K.
 */

#ifndef ADAMCORE_MEDIA_H
#define ADAMCORE_MEDIA_H

#include "adamcore.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct adamcore_media adamcore_media;

/* Six empty drives. NULL when there is no memory. */
adamcore_media *adamcore_media_create(void);
/* Closes the images. Not while a core still has them: destroy that first, or
 * take them out of it with adamcore_set_block_ops(c, NULL, NULL). */
void adamcore_media_destroy(adamcore_media *m);

/* Gives the core these drives (it calls adamcore_set_block_ops). */
void adamcore_media_connect(adamcore_media *m, adamcore *c);

/* Puts an image in a drive, in place of what is there: `device` is 4-7 (disk
 * drives 1-4), 8 (the data pack drive) or ADAMCORE_BLOCK_TAPE2 (the second one).
 * An image that can't be opened for writing is write-protected. Returns 1, or 0
 * if there is no such drive or the file is no image; the drive then keeps what
 * it had. path = NULL empties it.
 *
 * The file is read in order, whatever the drive, if it is named .ddp or has a
 * data pack's 256K: there are data packs about that are named .dsk.
 *
 * Call it on the emulation thread, between frames. */
int adamcore_media_insert(adamcore_media *m, int device, const char *path);

/* The image's size in blocks of 1K, or 0 for an empty drive. */
uint32_t adamcore_media_blocks(const adamcore_media *m, int device);
/* 1 if there is an image in the drive that can be written. */
int adamcore_media_writable(const adamcore_media *m, int device);

/* An empty drive says that it is empty. With on = 1 it is not there at all, so
 * that a FujiNet on the BoIP link can have its place. */
void adamcore_media_yield_empty(adamcore_media *m, int on);

#ifdef __cplusplus
}
#endif

#endif /* ADAMCORE_MEDIA_H */
