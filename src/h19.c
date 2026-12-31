/*
 * adamcore - the terminal in the ADAM's 80-column units, a Heath H19
 * (adamcore_h19.h)
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * It has 24 lines of 80 characters and a 25th that doesn't scroll, controlled
 * with escape sequences. The documents it comes from are in PROVENANCE.md. Where
 * they don't say, or differ:
 *   - a character in column 80 leaves the cursor there, and the next one goes to
 *     the next line (unless ESC w), so a full last line doesn't scroll
 *   - erasing, inserting or deleting on line 25 changes only that line, and from
 *     the others doesn't change it
 *   - the ANSI mode (ESC <), the keypad's modes, hold screen and sending the
 *     screen to the computer aren't here: nothing for the ADAM was found to use
 *     them. Their sequences do nothing.
 */

#include "adamcore_h19.h"

#include <stdlib.h>
#include <string.h>

#include "font_h19.h"

#define COLS ADAMCORE_H19_COLS
#define ROWS ADAMCORE_H19_ROWS
#define LAST (ROWS - 1) /* line 25 */
#define BLINK_FRAMES 16

/* A cell: a character's place in font_h19, and how it is shown. */
#define BLANK     0
#define GRAPHICS  95    /* the first of the graphics characters */
#define REVERSE   0x100
#define UNDERLINE 0x200 /* the cursor, when it is a line: only in drawn[] */

struct adamcore_h19 {
    uint16_t cells[ROWS][COLS];
    uint16_t drawn[ROWS][COLS];
    int is_eve;
    int row, col, saved_row, saved_col;
    int line25, reverse, graphics, insert, wrap, auto_lf, auto_cr;
    int cursor_on, cursor_block, cursor_blinks;
    int past_end; /* the last character went into column 80 */
    int state;    /* in an escape sequence: ESC, or its letter */
    int first;    /* ESC Y's first byte, or -1 */
    int events;
    uint8_t answers[64];
    unsigned answers_in, answers_out;
};

static void erase(adamcore_h19 *t, int r, int from, int to)
{
    for (; from < to; from++)
        t->cells[r][from] = BLANK;
}

static void reset(adamcore_h19 *t)
{
    memset(t->cells, 0, sizeof t->cells);
    t->row = t->col = t->saved_row = t->saved_col = 0;
    t->line25 = t->reverse = t->graphics = t->insert = 0;
    t->auto_lf = t->auto_cr = t->past_end = 0;
    t->wrap = t->cursor_on = t->cursor_blinks = 1;
    t->cursor_block = t->is_eve;
}

adamcore_h19 *adamcore_h19_create(int eve)
{
    adamcore_h19 *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->is_eve = eve;
    reset(t);
    return t;
}

void adamcore_h19_destroy(adamcore_h19 *t)
{
    free(t);
}

void adamcore_h19_power(adamcore_h19 *t)
{
    t->state = t->events = 0;
    t->answers_in = t->answers_out = 0;
    reset(t);
}

/* Moves lines FROM to 24 down one, or up one, over line FROM. */
static void lines_down(adamcore_h19 *t, int from)
{
    memmove(t->cells[from + 1], t->cells[from],
            (size_t)(LAST - 1 - from) * sizeof t->cells[0]);
    erase(t, from, 0, COLS);
}

static void lines_up(adamcore_h19 *t, int from)
{
    memmove(t->cells[from], t->cells[from + 1],
            (size_t)(LAST - 1 - from) * sizeof t->cells[0]);
    erase(t, LAST - 1, 0, COLS);
}

static void move(adamcore_h19 *t, int r, int c)
{
    t->row = r;
    t->col = c;
    t->past_end = 0;
}

static void line_feed(adamcore_h19 *t)
{
    t->past_end = 0;
    if (t->row < LAST - 1)
        t->row++;
    else if (t->row == LAST - 1)
        lines_up(t, 0);
}

static void print(adamcore_h19 *t, uint8_t c)
{
    int glyph = c - 0x20;
    if (t->graphics && c >= 0x5e)
        glyph = GRAPHICS + c - 0x5e;
    if (t->past_end && t->wrap) {
        t->col = 0;
        line_feed(t);
    }
    if (t->insert)
        memmove(&t->cells[t->row][t->col + 1], &t->cells[t->row][t->col],
                (size_t)(COLS - 1 - t->col) * sizeof t->cells[0][0]);
    t->cells[t->row][t->col] = (uint16_t)(glyph | (t->reverse ? REVERSE : 0));
    if (t->col < COLS - 1)
        t->col++;
    else
        t->past_end = 1;
}

static void answer(adamcore_h19 *t, uint8_t c)
{
    if (t->answers_in - t->answers_out < sizeof t->answers)
        t->answers[t->answers_in++ % sizeof t->answers] = c;
}

int adamcore_h19_answer(adamcore_h19 *t)
{
    if (t->answers_out == t->answers_in) return -1;
    return t->answers[t->answers_out++ % sizeof t->answers];
}

int adamcore_h19_events(adamcore_h19 *t)
{
    int e = t->events;
    t->events = 0;
    return e;
}

/* ESC x and ESC y: a mode on or off. */
static void mode(adamcore_h19 *t, uint8_t c, int on)
{
    switch (c) {
    case '0': t->cursor_blinks = on; break;    /* Eve's */
    case '1':
        if (on != t->line25)
            erase(t, LAST, 0, COLS);
        t->line25 = on;
        if (!on && t->row == LAST)
            move(t, 0, 0);
        break;
    case '4': t->cursor_block = on; break;
    case '5': t->cursor_on = !on; break;
    case '8': t->auto_lf = on; break;
    case '9': t->auto_cr = on; break;
    default: break;
    }
}

static void escape(adamcore_h19 *t, uint8_t c)
{
    int r;
    t->state = 0;
    switch (c) {
    /* The cursor */
    case 'H': move(t, 0, 0); break;
    case 'A': move(t, t->row > 0 && t->row < LAST ? t->row - 1 : t->row, t->col); break;
    case 'B': move(t, t->row < LAST - 1 ? t->row + 1 : t->row, t->col); break;
    case 'C': move(t, t->row, t->col < COLS - 1 ? t->col + 1 : t->col); break;
    case 'D': move(t, t->row, t->col > 0 ? t->col - 1 : t->col); break;
    case 'I':
        if (t->row == 0)
            lines_down(t, 0);
        move(t, t->row > 0 && t->row < LAST ? t->row - 1 : t->row, t->col);
        break;
    case 'j': t->saved_row = t->row; t->saved_col = t->col; break;
    case 'k':
        move(t, t->saved_row == LAST && !t->line25 ? t->row : t->saved_row,
             t->saved_col);
        break;
    case 'n':
        answer(t, 0x1b);
        answer(t, 'Y');
        answer(t, (uint8_t)(t->row + 0x20));
        answer(t, (uint8_t)(t->col + 0x20));
        break;

    /* Erasing and editing */
    case 'E':
        if (t->row == LAST) {
            erase(t, LAST, 0, COLS);
            move(t, LAST, 0);
            break;
        }
        for (r = 0; r < LAST; r++)
            erase(t, r, 0, COLS);
        move(t, 0, 0);
        break;
    case 'J':
        erase(t, t->row, t->col, COLS);
        for (r = t->row + 1; r < LAST; r++)
            erase(t, r, 0, COLS);
        break;
    case 'b':
        erase(t, t->row, 0, t->col + 1);
        for (r = 0; t->row < LAST && r < t->row; r++)
            erase(t, r, 0, COLS);
        break;
    case 'K': erase(t, t->row, t->col, COLS); break;
    case 'l': erase(t, t->row, 0, COLS); break;
    case 'o': erase(t, t->row, 0, t->col + 1); break;
    case 'L':
    case 'M':
        if (t->row == LAST)
            erase(t, LAST, 0, COLS);
        else if (c == 'L')
            lines_down(t, t->row);
        else
            lines_up(t, t->row);
        move(t, t->row, 0);
        break;
    case 'N':
        memmove(&t->cells[t->row][t->col], &t->cells[t->row][t->col + 1],
                (size_t)(COLS - 1 - t->col) * sizeof t->cells[0][0]);
        t->cells[t->row][COLS - 1] = BLANK;
        break;
    case '@': t->insert = 1; break;
    case 'O': t->insert = 0; break;

    /* Modes */
    case 'p': t->reverse = 1; break;
    case 'q': t->reverse = 0; break;
    case 'F': t->graphics = 1; break;
    case 'G': t->graphics = 0; break;
    case 'v': t->wrap = 1; break;
    case 'w': t->wrap = 0; break;
    case 'z': reset(t); break;
    case 'Z':
        answer(t, 0x1b);
        answer(t, '/');
        answer(t, 'K');
        break;
    case 'f':
    case 'g':
        if (t->is_eve)
            t->events = (t->events &
                         ~(ADAMCORE_H19_SHOW_SELF | ADAMCORE_H19_SHOW_ADAM)) |
                        (c == 'f' ? ADAMCORE_H19_SHOW_SELF
                                  : ADAMCORE_H19_SHOW_ADAM);
        break;

    /* Those with more to come */
    case 'Y':
        t->first = -1;
        t->state = c;
        break;
    case 'x':
    case 'y':
    case 'r':       /* the speed, which the serial port doesn't mind */
        t->state = c;
        break;
    case 0x1b: t->state = c; break;
    default: break;
    }
}

static void control(adamcore_h19 *t, uint8_t c)
{
    switch (c) {
    case 0x07: t->events |= ADAMCORE_H19_BELL; break;
    case 0x08: move(t, t->row, t->col > 0 ? t->col - 1 : t->col); break;
    case 0x09:
        /* Every eight columns, and then each of the last. */
        if (t->col < COLS - 1)
            move(t, t->row, t->col >= 72 ? t->col + 1 : (t->col / 8 + 1) * 8);
        break;
    case 0x0a:
        line_feed(t);
        if (t->auto_cr)
            t->col = 0;
        break;
    case 0x0d:
        move(t, t->row, 0);
        if (t->auto_lf)
            line_feed(t);
        break;
    case 0x1b: t->state = 0x1b; break;
    default: break;
    }
}

void adamcore_h19_receive(adamcore_h19 *t, uint8_t c)
{
    c &= 0x7f;
    t->events |= ADAMCORE_H19_RECEIVED;
    switch (t->state) {
    case 0:
        if (c < 0x20)
            control(t, c);
        else if (c < 0x7f)
            print(t, c);
        break;
    case 0x1b:
        escape(t, c);
        break;
    case 'Y':
        if (t->first < 0) {
            t->first = c;
            break;
        }
        t->state = 0;
        if (t->first >= 0x20 && t->first < 0x20 + LAST + (t->line25 != 0))
            t->row = t->first - 0x20;
        move(t, t->row,
             c >= 0x20 && c < 0x20 + COLS ? c - 0x20 : COLS - 1);
        break;
    default:
        if (t->state != 'r')
            mode(t, c, t->state == 'x');
        t->state = 0;
        break;
    }
}

/* ---- Drawing --------------------------------------------------------------- */

/* A line of a cell's picture: its eight pixels, the leftmost in bit 7. */
static uint8_t cell_line(uint16_t cell, int line)
{
    uint8_t bits = font_h19[cell & 0xff][line];
    if ((cell & UNDERLINE) && line == 9)
        bits = 0xff;
    return cell & REVERSE ? (uint8_t)~bits : bits;
}

int adamcore_h19_draw(adamcore_h19 *t, uint16_t *pixels, int pitch,
                      uint16_t ink, uint16_t paper, int all, unsigned frame)
{
    int r, c, line, x, changed = 0;
    int cursor = t->cursor_on &&
                 (!t->cursor_blinks || (frame / BLINK_FRAMES) % 2 == 0);
    for (r = 0; r < ROWS; r++) {
        for (c = 0; c < COLS; c++) {
            uint16_t cell = t->cells[r][c];
            if (cursor && r == t->row && c == t->col)
                cell ^= t->cursor_block ? REVERSE : UNDERLINE;
            if (!all && cell == t->drawn[r][c])
                continue;
            t->drawn[r][c] = cell;
            changed = 1;
            for (line = 0; line < 10; line++) {
                uint16_t *p = pixels + (r * 20 + line * 2) * pitch + c * 8;
                uint8_t bits = cell_line(cell, line);
                for (x = 0; x < 8; x++)
                    p[x] = p[pitch + x] = bits & (0x80 >> x) ? ink : paper;
            }
        }
    }
    return changed;
}

void adamcore_h19_text(const adamcore_h19 *t, char *out, unsigned size)
{
    unsigned at = 0;
    int r, c;
    if (size == 0)
        return;
    for (r = 0; r < ROWS && at + COLS + 1 < size; r++) {
        for (c = 0; c < COLS; c++) {
            int glyph = t->cells[r][c] & 0xff;
            out[at++] = (char)(glyph < GRAPHICS ? glyph + 0x20
                                                : glyph - GRAPHICS + 0x5e);
        }
        while (at > 0 && out[at - 1] == ' ')
            at--;
        out[at++] = '\n';
    }
    out[at] = '\0';
}

/* ---- On a serial port ------------------------------------------------------- */

static void serial_send(void *ud, uint8_t c)
{
    adamcore_h19_receive(ud, c);
}

static int serial_receive(void *ud)
{
    return adamcore_h19_answer(ud);
}

int adamcore_h19_connect(adamcore_h19 *t, adamcore *c)
{
    static const adamcore_serial_ops ops = {serial_send, serial_receive};
    return adamcore_set_serial(c, t->is_eve ? 0x4C : 0x54, &ops, t);
}
