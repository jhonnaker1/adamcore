/*
 * adamcore - new, empty disks, data packs and hard drives (adamcore_blank.h)
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * An empty EOS disk or data pack has
 *
 *   block 0   what the ADAM runs when it starts from it: here a jump to EOS's
 *             entry for SmartWriter
 *   block 1   the directory: entries of 26 bytes, first the volume's, then
 *             BOOT, DIRECTORY and BLOCKS LEFT, the rest 0
 *
 * CP/M needs E5H in its directory, wherever that is, so all of it is E5H but
 * the first block, which is in the tracks CP/M keeps for itself.
 *
 * AJM Software's hard disk system divides and prepares a drive, but its disk only
 * starts it from a drive that has it already. So a new hard drive has a first
 * sector that starts it from the disk; AJM's program then puts its own there.
 * How all this is known is in PROVENANCE.md.
 */

#include "adamcore_blank.h"

#include <stdio.h>
#include <string.h>

#define SECTOR ADAMCORE_BLANK_SECTOR
#define BLOCK  1024
#define ENTRY  26
#define NAME   12

typedef struct {
    uint32_t blocks;    /* a disk's or data pack's, of 1K */
    uint8_t directory;  /* blocks of EOS directory; 0: CP/M's */
    uint8_t disk;       /* interleaved */
    /* A hard drive's: */
    uint16_t cylinders;
    uint8_t heads, sectors;
} kind_info;

static const kind_info kinds[ADAMCORE_BLANK_KINDS] = {
    {160, 1, 1, 0, 0, 0},
    {320, 2, 1, 0, 0, 0},
    {720, 3, 1, 0, 0, 0},
    {256, 1, 0, 0, 0, 0},
    {160, 0, 1, 0, 0, 0},
    {256, 0, 0, 0, 0, 0},
    {0, 0, 0, 615, 4, 17},
    {0, 0, 0, 560, 6, 26},
};

/* A new hard drive's first sector. AJM's disk loads it to $C800 and runs it, when
 * the drive's table, which goes in bytes 3 to 9, says the drive is set up. It
 * finds the program HARDDISK in the disk's directory, loads it to $0100 and starts
 * it. Written for this; $FCF3 is EOS's "read a block" (A the drive, BCDE the
 * block, HL where to), $FCE7 its way to SmartWriter. */
static const uint8_t hard_drive_boot[SECTOR] = {
    0xc3, 0xd0, 0xc8,         /* JP start */
    [0x0D0] =
    0x31, 0x58, 0xfe,         /* start: LD SP,$FE58 */
    0x21, 0xe1, 0xc8,         /* LD HL,body - move out of the way of AJM's own loader */
    0x11, 0x00, 0xd0,         /* LD DE,$D000 */
    0x01, 0x8a, 0x00,         /* LD BC,size */
    0xed, 0xb0,               /* LDIR */
    0xc3, 0x00, 0xd0,         /* JP $D000 */
    0x21, 0x7c, 0xd0,         /* LD HL,devices */
    0x7e,                     /* device: LD A,(HL) - the next drive to look at */
    0xb7,                     /* OR A */
    0xca, 0xe7, 0xfc,         /* JP Z,$FCE7 - none has it: SmartWriter */
    0x23,                     /* INC HL */
    0xe5,                     /* PUSH HL */
    0x32, 0x89, 0xd0,         /* LD (drive),A */
    0x01, 0x00, 0x00,         /* LD BC,0 */
    0x11, 0x01, 0x00,         /* LD DE,1 - block 1, the directory */
    0x21, 0x00, 0xd4,         /* LD HL,$D400 */
    0xcd, 0xf3, 0xfc,         /* CALL $FCF3 - EOS: read a block */
    0x21, 0x00, 0xd4,         /* LD HL,$D400 */
    0x0e, 0x27,               /* LD C,39 - names in a block */
    0xe5,                     /* entry: PUSH HL */
    0x11, 0x81, 0xd0,         /* LD DE,name */
    0x06, 0x08,               /* LD B,8 */
    0x1a,                     /* letter: LD A,(DE) */
    0xbe,                     /* CP (HL) */
    0x20, 0x07,               /* JR NZ,other */
    0x23,                     /* INC HL */
    0x13,                     /* INC DE */
    0x10, 0xf8,               /* DJNZ letter */
    0xe1,                     /* POP HL */
    0x18, 0x0b,               /* JR found */
    0xe1,                     /* other: POP HL */
    0x11, 0x1a, 0x00,         /* LD DE,26 */
    0x19,                     /* ADD HL,DE */
    0x0d,                     /* DEC C */
    0x20, 0xe7,               /* JR NZ,entry */
    0xe1,                     /* POP HL */
    0x18, 0xc9,               /* JR device */
    0x11, 0x0d, 0x00,         /* found: LD DE,13 */
    0x19,                     /* ADD HL,DE */
    0x5e,                     /* LD E,(HL) - its first block */
    0x23,                     /* INC HL */
    0x56,                     /* LD D,(HL) */
    0x23,                     /* INC HL */
    0x23,                     /* INC HL */
    0x23,                     /* INC HL */
    0x46,                     /* LD B,(HL) - and how many */
    0x21, 0x00, 0x01,         /* LD HL,$0100 */
    0xc5,                     /* load: PUSH BC */
    0xd5,                     /* PUSH DE */
    0xe5,                     /* PUSH HL */
    0x3a, 0x89, 0xd0,         /* LD A,(drive) */
    0x01, 0x00, 0x00,         /* LD BC,0 */
    0xcd, 0xf3, 0xfc,         /* CALL $FCF3 */
    0xe1,                     /* POP HL */
    0xd1,                     /* POP DE */
    0xc1,                     /* POP BC */
    0x13,                     /* INC DE */
    0x7c,                     /* LD A,H */
    0xc6, 0x04,               /* ADD A,4 */
    0x67,                     /* LD H,A */
    0x10, 0xea,               /* DJNZ load */
    0x2a, 0x16, 0x01,         /* LD HL,($0116) - is it a version for this card? */
    0x11, 0x00, 0xc8,         /* LD DE,$C800 */
    0xb7,                     /* OR A */
    0xed, 0x52,               /* SBC HL,DE */
    0xc2, 0xe7, 0xfc,         /* JP NZ,$FCE7 */
    0x2a, 0x19, 0x01,         /* LD HL,($0119) - where it keeps its own loader, */
    0x01, 0x6f, 0x03,         /* LD BC,$036F - which it takes from $C800 when */
    0xed, 0xb0,               /* LDIR - it installs itself */
    0x3a, 0x89, 0xd0,         /* LD A,(drive) */
    0x01, 0x00, 0x00,         /* LD BC,0 */
    0x50,                     /* LD D,B */
    0xc3, 0x00, 0x01,         /* JP $0100 */
    0x04, 0x05, 0x08, 0x09, 0x00,/* devices: disk drives 1 and 2, data packs 1 and 2 */
    0x48, 0x41, 0x52, 0x44, 0x44, 0x49, 0x53, 0x4b,/* name: "HARDDISK" */
    0x00,                     /* drive: */
};

static void put16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* An entry's name, ended by 3 and filled up with spaces. */
static void entry_name(uint8_t *e, const char *name, size_t len)
{
    if (len > NAME - 1) len = NAME - 1;
    memset(e, ' ', NAME);
    memcpy(e, name, len);
    e[len] = 3;
}

/* A file's: its attributes, first block, blocks, and how much of them is used:
 * blocks, and bytes in the last one. */
static void entry(uint8_t *e, const char *name, unsigned attributes,
                  unsigned start, unsigned blocks, unsigned used, unsigned last)
{
    entry_name(e, name, strlen(name));
    e[12] = (uint8_t)attributes;
    put16(e + 13, start);
    put16(e + 17, blocks);
    put16(e + 19, used);
    put16(e + 21, last);
}

static void directory(const kind_info *k, const char *path, uint8_t *block)
{
    const char *name = path, *dot, *p;
    unsigned dir = k->directory, first = 1 + dir;

    for (p = path; *p; p++)
        if (*p == '/' || *p == '\\') name = p + 1;
    dot = strrchr(name, '.');
    entry_name(block, name,
               dot && dot > name ? (size_t)(dot - name) : strlen(name));
    block[12] = (uint8_t)(0x80 | dir);
    memcpy(block + 13, "\x55\xaa\x00\xff", 4);
    put16(block + 17, k->blocks);
    entry(block + ENTRY, "BOOT", 0x88, 0, 1, 1, 3);
    entry(block + 2 * ENTRY, "DIRECTORY", 0xC8, 1, dir, dir, BLOCK);
    /* Coleco's data packs leave their last block out. */
    entry(block + 3 * ENTRY, "BLOCKS LEFT", 0x01, first,
          k->blocks - first - (k->disk ? 0 : 1), 0, 0);
}

/* The first sector of a hard drive: the loader, and the least of a table that
 * AJM's system takes for a drive's. Dividing the drive writes the real one. */
static void hard_drive_start(const kind_info *k, uint8_t *data)
{
    memcpy(data, hard_drive_boot, SECTOR);
    put16(data + 3, k->cylinders);
    data[5] = (uint8_t)(k->heads - 1);
    data[6] = k->sectors;
    data[7] = (uint8_t)(k->heads * k->sectors);
    data[9] = 2;             /* two volumes, of 8 times 256 blocks each */
    data[10] = data[11] = 8;
    data[21] = 8;            /* where the second starts */
}

uint32_t adamcore_blank_sectors(int kind)
{
    const kind_info *k;
    if (kind < 0 || kind >= ADAMCORE_BLANK_KINDS) return 0;
    k = &kinds[kind];
    if (k->blocks) return k->blocks * (BLOCK / SECTOR);
    /* AJM's system gives the drive its number of heads where the last one's
     * belongs, so it needs one more than it uses. */
    return (uint32_t)k->cylinders * (k->heads + 1u) * k->sectors;
}

void adamcore_blank_sector(int kind, const char *path, uint32_t n,
                           uint8_t data[ADAMCORE_BLANK_SECTOR])
{
    /* Which of a track's sectors, counted through its blocks, is the nth in the
     * image of a disk. */
    static const uint8_t order[8] = {0, 5, 2, 7, 4, 1, 6, 3};
    uint8_t block[BLOCK];
    const kind_info *k;

    if (n >= adamcore_blank_sectors(kind)) {
        memset(data, 0, SECTOR);
        return;
    }
    k = &kinds[kind];
    memset(data, k->directory ? 0 : 0xE5, SECTOR);
    if (!k->blocks) {
        if (n == 0) hard_drive_start(k, data);
        return;
    }
    if (n >= 8) return;
    if (k->disk) n = order[n];
    memset(block, 0, sizeof block);
    if (n < 2)
        memcpy(block, "\xC3\xE7\xFC", 3); /* JP $FCE7 */
    else if (n < 4 && k->directory)
        directory(k, path, block);
    else
        return;
    memcpy(data, block + n % 2 * SECTOR, SECTOR);
}

int adamcore_blank_create(const char *path, int kind)
{
    uint32_t sectors = adamcore_blank_sectors(kind), n;
    uint8_t data[SECTOR];
    int ok = 1;
    FILE *f;

    if (!sectors) return 0;
    f = fopen(path, "rb");
    if (f) {
        fclose(f);
        return 0;
    }
    f = fopen(path, "wb");
    if (!f) return 0;
    for (n = 0; ok && n < sectors; n++) {
        adamcore_blank_sector(kind, path, n, data);
        ok = fwrite(data, 1, SECTOR, f) == SECTOR;
    }
    if (fclose(f) != 0) ok = 0;
    if (!ok) remove(path);
    return ok;
}
