/*
 * adamcore - new, empty disks, data packs and hard drives
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Optional: the core doesn't use this. It makes image files that the ADAM's own
 * programs, or CP/M, can save to at once, with no formatting. A disk's sectors
 * are 5:1 interleaved in its image (.dsk), as FujiNet keeps them, and a data
 * pack's (.ddp) and a hard drive's are in order.
 */

#ifndef ADAMCORE_BLANK_H
#define ADAMCORE_BLANK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* EOS is the ADAM's own operating system, which SmartWriter and SmartBASIC use.
 * The hard drives are for adamcore_set_hard_drive() and AJM Software's hard disk
 * system, version 5.0 (3.9 only knows the 20 MB one): start the ADAM from its
 * disk, and it goes on to divide and prepare the drive. */
enum {
    ADAMCORE_BLANK_DISK_160K,
    ADAMCORE_BLANK_DISK_320K,
    ADAMCORE_BLANK_DISK_720K,
    ADAMCORE_BLANK_PACK_256K,
    ADAMCORE_BLANK_CPM_DISK_160K,
    ADAMCORE_BLANK_CPM_PACK_256K,
    ADAMCORE_BLANK_HARD_DRIVE_20MB,
    ADAMCORE_BLANK_HARD_DRIVE_40MB,
    ADAMCORE_BLANK_KINDS
};

/* Writes a new image. An EOS disk or data pack is called what the file is,
 * without its folder and extension, up to 11 characters. Returns 1, or 0 if it
 * can't be written, or if there is a file with that name: it is left alone. */
int adamcore_blank_create(const char *path, int kind);

/* The same a sector of 512 bytes at a time, for a host that writes it in some
 * other way or shows how far it is. sectors() is how many there are, 0 for no such
 * kind; sector() fills in the one that goes n * 512 bytes into the image. */
#define ADAMCORE_BLANK_SECTOR 512
uint32_t adamcore_blank_sectors(int kind);
void adamcore_blank_sector(int kind, const char *path, uint32_t n,
                           uint8_t data[ADAMCORE_BLANK_SECTOR]);

#ifdef __cplusplus
}
#endif

#endif /* ADAMCORE_BLANK_H */
