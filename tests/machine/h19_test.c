/*
 * h19_test: the 80-column units' terminal (adamcore_h19.h): what the ADAM sends
 * it, and the screen and answers that come of it.
 *
 * Needs no ROMs and never skips.
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "adamcore_h19.h"
#include "machine.h"

#define W ADAMCORE_H19_WIDTH
#define ANSWER() adamcore_h19_answer(T)

static int failed_tests;
static adamcore_h19 *T;

static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    failed_tests += !ok;
}

/* A new terminal. */
static void unit(int eve)
{
    adamcore_h19_destroy(T);
    T = adamcore_h19_create(eve);
}

static int events(void)
{
    return adamcore_h19_events(T) & ~ADAMCORE_H19_RECEIVED;
}

static void bytes(const char *s, int n)
{
    while (n-- > 0)
        adamcore_h19_receive(T, (uint8_t)*s++);
}
#define SEND(s) bytes(s, (int)sizeof(s) - 1)

/* Switched on, with a letter in the first column of lines 1 to 24 (A to X). */
static void letters(void)
{
    int r;
    unit(0);
    for (r = 0; r < 24; r++) {
        char s[4] = {0x1b, 'Y', (char)(0x20 + r), ' '};
        bytes(s, 4);
        adamcore_h19_receive(T, (uint8_t)('A' + r));
    }
}

/* The first column, lines 1 to 25. */
static int first_column(const char *want)
{
    static char text[4000];
    char *p = text;
    int r;
    adamcore_h19_text(T, text, sizeof text);
    for (r = 0; r < 25; r++) {
        char c = *p == '\n' ? ' ' : *p;
        if (c != want[r])
            return 0;
        p = strchr(p, '\n') + 1;
    }
    return 1;
}

/* Whether line R (0 to 24) has this text, without the spaces at its end. */
static int line_is(int r, const char *want)
{
    static char text[4000];
    char *p = text;
    adamcore_h19_text(T, text, sizeof text);
    while (r-- > 0)
        p = strchr(p, '\n') + 1;
    *strchr(p, '\n') = '\0';
    return strcmp(p, want) == 0;
}

/* Where the cursor is, as ESC n answers. */
static int cursor_is(int r, int c)
{
    SEND("\033n");
    return ANSWER() == 0x1b && ANSWER() == 'Y' && ANSWER() == r + 0x20
           && ANSWER() == c + 0x20 && ANSWER() == -1;
}

/* The cursor has a line and column there are, as ESC n answers. An escape
 * sequence that is under way is ended first. */
static int on_screen(void)
{
    int r, c;
    while (ANSWER() >= 0) {}
    SEND("  \033n");
    while ((r = ANSWER()) >= 0 && r != 0x1b) {}
    if (ANSWER() != 'Y') return 0;
    r = ANSWER() - 0x20;
    c = ANSWER() - 0x20;
    return r >= 0 && r < ADAMCORE_H19_ROWS && c >= 0 && c < ADAMCORE_H19_COLS;
}

/* The unit on its 2651, set up and used by a program as TDOS does. */
static void on_port(int eve, int port)
{
    static uint8_t os7[ADAMCORE_OS7_ROM_SIZE], eos[ADAMCORE_EOS_ROM_SIZE],
        wp[ADAMCORE_WP_ROM_SIZE];
    static const uint8_t setup[4] = {0x4E, 0x3F, 0x27, 0};
    const char *s = "Hi\033Z";
    adamcore_config cfg;
    adamcore *c;
    int ok, i;

    memset(&cfg, 0, sizeof cfg);
    cfg.os7_rom_data = os7;
    cfg.eos_rom_data = eos;
    cfg.wp_rom_data = wp;
    cfg.start_machine = ADAMCORE_MACHINE_ADAM;
    c = adamcore_create(&cfg);
    unit(eve);
    ok = adamcore_h19_connect(T, c);
    for (i = 0; i < 3; i++)
        c->cpu.io_write(c, (uint16_t)(port + (i < 2 ? 2 : 3)), setup[i]);
    for (; *s; s++) {
        c->cpu.io_write(c, (uint16_t)port, (uint8_t)*s);
        c->cpu.cycles += 100000;
    }
    ok &= line_is(0, "Hi");
    for (i = 0; i < 3; i++) {
        ok &= (c->cpu.io_read(c, (uint16_t)(port + 1)) & 2) != 0
              && c->cpu.io_read(c, (uint16_t)port) == "\033/K"[i];
        c->cpu.cycles += 100000;
    }
    check(ok, eve ? "Eve's is at $4C" : "Orphanware's is at $54, both ways");
    adamcore_destroy(c);

    cfg.start_machine = ADAMCORE_MACHINE_CV;
    c = adamcore_create(&cfg);
    check(!adamcore_h19_connect(T, c), "and in no ColecoVision");
    adamcore_destroy(c);
}

int main(void)
{
    static uint16_t pixels[ADAMCORE_H19_WIDTH * ADAMCORE_H19_HEIGHT];
    int i, x, y, ok;

    unit(0);
    SEND("Hello\r\nADAM\b\bX");
    check(line_is(0, "Hello") && line_is(1, "ADXM") && cursor_is(1, 3), "text, CR, LF, backspace");
    SEND("\rA\tB\tC");
    check(line_is(1, "ADXM    B       C") && cursor_is(1, 17), "tabs, every eight columns");
    SEND("\033Y m\t\t\tT");
    check(cursor_is(0, 79), "and each of the last eight");
    unit(0);
    adamcore_h19_receive(T, 'A' | 0x80);
    adamcore_h19_receive(T, 0x7f);
    adamcore_h19_receive(T, 0);
    check(line_is(0, "A"), "seven bits, and nothing for DEL and NUL");

    letters();
    check(first_column("ABCDEFGHIJKLMNOPQRSTUVWX "), "ESC Y");
    SEND("\033Y7 \n");
    check(first_column("BCDEFGHIJKLMNOPQRSTUVWX  ") && cursor_is(23, 0), "a line feed on line 24 scrolls");
    letters();
    SEND("\033H\033I");
    check(first_column(" ABCDEFGHIJKLMNOPQRSTUVW ") && cursor_is(0, 0), "ESC I on line 1 scrolls back");
    letters();
    SEND("\033Y\"%\033L");
    check(first_column("AB CDEFGHIJKLMNOPQRSTUVW ") && cursor_is(2, 0), "ESC L puts a line in");
    letters();
    SEND("\033Y\"%\033M");
    check(first_column("ABDEFGHIJKLMNOPQRSTUVWX  ") && cursor_is(2, 0), "ESC M takes one out");
    letters();
    SEND("\033Y\"%\033J");
    check(first_column("ABC                      ") && cursor_is(2, 5), "ESC J erases to the end");
    letters();
    SEND("\033Y\"%\033b");
    check(first_column("   DEFGHIJKLMNOPQRSTUVWX ") && cursor_is(2, 5), "ESC b erases from the start");

    letters();
    SEND("\033Y8 no\033x1\033Y8 yes\033j\033H");
    check(line_is(24, "yes"), "line 25, once ESC x 1 has it on");
    SEND("\033Y7 \n\n\033E");
    check(first_column("                        y"), "it neither scrolls nor goes with ESC E");
    SEND("\033k\n\033A\033B\033I");
    check(cursor_is(24, 3), "nothing but ESC Y and ESC H leaves it");
    SEND("\033y1");
    check(line_is(24, "") && cursor_is(0, 0), "ESC y 1 turns it off");

    unit(0);
    SEND("abcdef\033Y \"\033NX\033@12\033O3");
    check(line_is(0, "abX123f") || line_is(0, "abX123ef"), "ESC N, ESC @ and ESC O");
    SEND("\033Y \"\033o");
    check(line_is(0, "   123f") || line_is(0, "   123ef"), "ESC o");
    SEND("\033K\033Y !z\033l");
    check(line_is(0, ""), "ESC K and ESC l");
    SEND("\033Y(\177ok");
    check(line_is(8, "                                                                               o")
          && line_is(9, "k"), "a column too far is the last; then the next line");
    SEND("\033Y`!x");
    check(line_is(9, "kx"), "a line that isn't there changes only the column");
    unit(0);
    for (i = 0; i < 80; i++)
        adamcore_h19_receive(T, '=');
    check(cursor_is(0, 79), "a full line leaves the cursor on it");
    SEND("\r\n");
    check(cursor_is(1, 0), "so CR LF doesn't skip one");
    SEND("\033w\033Y noxyz");
    check(cursor_is(0, 79) && line_is(1, ""), "ESC w: no next line");
    unit(0);
    SEND("\033A\033D\033Y7o\033B\033C");
    check(cursor_is(23, 79), "the cursor stays on the screen");
    SEND("\033H\033x9\n\033x8\r");
    check(cursor_is(2, 0), "ESC x 8 and ESC x 9");

    SEND("\033Z");
    check(ANSWER() == 0x1b && ANSWER() == '/' && ANSWER() == 'K'
          && ANSWER() == -1, "ESC Z says it is an H19 (VT52)");
    unit(0);
    SEND("\033rA\033t\033[\033<ok");
    check(line_is(0, "ok"), "ESC r and those it doesn't have show nothing");

    unit(0);
    SEND("\033f\033g");
    check(events() == 0, "ESC f and ESC g are Eve's");
    unit(1);
    SEND("\007\033f");
    check(events() == (ADAMCORE_H19_BELL | ADAMCORE_H19_SHOW_SELF) && events() == 0, "the bell, and ESC f");
    SEND("\033g");
    check(events() == ADAMCORE_H19_SHOW_ADAM, "ESC g");

    /* The picture: a T, in reverse, and then the line's graphics. */
    unit(0);
    SEND("\033x5T\033pT\033q\033Fa");
    adamcore_h19_draw(T, pixels, W, 1, 0, 1, 0);
    for (ok = 1, y = 0; y < 20; y++)
        for (x = 0; x < 8; x++)
            ok &= pixels[y * W + x] != pixels[y * W + 8 + x]
                  && pixels[y * W + x] == pixels[(y ^ 1) * W + x];
    check(ok, "ESC p shows characters in reverse");
    for (ok = 1, x = 16; x < 24; x++)
        ok &= pixels[8 * W + x] == 1 && pixels[2 * W + x] == 0;
    check(ok, "ESC F: a line for an a");
    check(!adamcore_h19_draw(T, pixels, W, 1, 0, 0, 16), "nothing to draw when nothing changed");
    SEND("\033y5");
    check(adamcore_h19_draw(T, pixels, W, 1, 0, 0, 0) && pixels[18 * W + 24] == 1
          && adamcore_h19_draw(T, pixels, W, 1, 0, 0, 16) && pixels[18 * W + 24] == 0,
          "the cursor, blinking");

    /* Anything at all: the sanitizers watch. */
    {
        unsigned seed = 1;
        unit(1);
        for (i = 0; i < 3000000; i++) {
            seed = seed * 1103515245 + 12345;
            adamcore_h19_receive(T, (uint8_t)((seed >> 16) % 4 == 0 ? 0x1b : seed >> 18));
            if (i % 101 == 0 && !on_screen()) break;
            if (i % 5000 == 0)
                adamcore_h19_draw(T, pixels, W, 1, 0, 0, (unsigned) i);
            ANSWER();
        }
        check(i == 3000000, "three million random bytes keep the cursor on the screen");
    }
    unit(0);
    {
        adamcore_h19 *two = adamcore_h19_create(0);
        adamcore_h19_receive(two, 'Z');
        check(line_is(0, "") && adamcore_h19_events(T) == 0
              && adamcore_h19_events(two) == ADAMCORE_H19_RECEIVED,
              "two terminals are apart");
        adamcore_h19_destroy(two);
    }
    SEND("abc\033n\033");
    adamcore_h19_power(T);
    SEND("d");
    check(line_is(0, "d") && ANSWER() == -1, "switched off and on, it is empty");
    on_port(0, 0x54);
    on_port(1, 0x4C);
    adamcore_h19_destroy(T);
    return failed_tests != 0;
}
