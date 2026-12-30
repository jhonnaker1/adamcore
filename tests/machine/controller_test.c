/*
 * controller_test: what a program reads from the hand controllers.
 *
 * A Z80 program in RAM reads both ports with each strobe. Every key of the
 * keypad, the stick, the two buttons and a Super Action Controller's other two
 * have to give the port's byte, on their own port only.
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

static int failures;

static const uint8_t prog[] = {         /* $6100 */
    0xF3,                               /* DI                        */
    0xD3, 0xC0,                         /* OUT ($C0),A: the stick    */
    0xDB, 0xFC, 0x32, 0x00, 0x62,       /* IN A,($FC); LD ($6200),A  */
    0xDB, 0xFF, 0x32, 0x02, 0x62,       /* IN A,($FF); LD ($6202),A  */
    0xD3, 0x80,                         /* OUT ($80),A: the keypad   */
    0xDB, 0xFC, 0x32, 0x01, 0x62,       /* IN A,($FC); LD ($6201),A  */
    0xDB, 0xFF, 0x32, 0x03, 0x62,       /* IN A,($FF); LD ($6203),A  */
    0x18, 0xE6                          /* JR to the first OUT       */
};

static const struct {
    const char *what;
    uint16_t state;
    uint8_t stick, keypad;
} cases[] = {
    { "nothing", 0x7F7F, 0x7F, 0x7F },
    { "up", 0x7E7F, 0x7E, 0x7F },
    { "right", 0x7D7F, 0x7D, 0x7F },
    { "down", 0x7B7F, 0x7B, 0x7F },
    { "left", 0x777F, 0x77, 0x7F },
    { "left button", 0x3F7F, 0x3F, 0x7F },
    { "right button", 0x7F3F, 0x7F, 0x3F },
    { "0", 0x7F70, 0x7F, 0x7A },
    { "1", 0x7F71, 0x7F, 0x7D },
    { "2", 0x7F72, 0x7F, 0x77 },
    { "3", 0x7F73, 0x7F, 0x7C },
    { "4", 0x7F74, 0x7F, 0x72 },
    { "5", 0x7F75, 0x7F, 0x73 },
    { "6", 0x7F76, 0x7F, 0x7E },
    { "7", 0x7F77, 0x7F, 0x75 },
    { "8", 0x7F78, 0x7F, 0x71 },
    { "9", 0x7F79, 0x7F, 0x7B },
    { "*", 0x7F7A, 0x7F, 0x79 },
    { "#", 0x7F7B, 0x7F, 0x76 },
    { "third button", 0x7F7C, 0x7F, 0x74 },
    { "fourth button", 0x7F7D, 0x7F, 0x78 },
    { "third and fourth", 0x7F7E, 0x7F, 0x70 },
    { "left button and third", 0x3F7C, 0x3F, 0x74 },
    { "right button and fourth", 0x7F3D, 0x7F, 0x38 },
    { "up and fourth", 0x7E7D, 0x7E, 0x78 }
};

int main(void)
{
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE];
    adamcore_config cfg;
    adamcore *c;
    unsigned i;
    int port;

    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.start_machine = ADAMCORE_MACHINE_CV;
    c = adamcore_create(&cfg);
    if (!c) return 1;
    memcpy(&c->ram[0x6100], prog, sizeof prog);
    c->cpu.pc = 0x6100;

    for (port = 0; port < 2; port++) {
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            const uint8_t *r = &c->ram[0x6200];
            char name[64];
            int ok;
            adamcore_set_joystick(c, port, cases[i].state);
            adamcore_run_frame(c);
            ok = r[port * 2] == cases[i].stick &&
                 r[port * 2 + 1] == cases[i].keypad &&
                 r[2 - port * 2] == 0x7F && r[3 - port * 2] == 0x7F;
            snprintf(name, sizeof name, "port %d: %s", port + 1, cases[i].what);
            printf("%-60s %s\n", name, ok ? "ok" : "FAIL");
            if (!ok) failures++;
        }
        adamcore_set_joystick(c, port, 0x7F7F);
    }
    adamcore_destroy(c);
    return failures != 0;
}
