/*
 * adamcore - the terminal in the ADAM's 80-column units, a Heath H19
 *
 * Contributed from BMAdam (https://github.com/jhonnaker1/bmadam).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Optional: the core doesn't use this. Orphanware's 80-column unit and Eve's VD-MB
 * are terminals on a serial port (adamcore_set_serial), with a video output of
 * their own. This is that terminal: it takes what the ADAM sends and draws the
 * picture. A host shows it in a window of its own, or in place of the ADAM's.
 *
 *     adamcore_h19 *t = adamcore_h19_create(0);
 *     adamcore_h19_connect(t, core);
 *     every frame: adamcore_run_frame(core);
 *                  adamcore_h19_draw(t, pixels, ADAMCORE_H19_WIDTH, 0xFFFF, 0,
 *                                    first, frame++);
 *
 * Programs that use one, TDOS for example, are set up for one unit or the other.
 * Everything here is for the emulation thread.
 */

#ifndef ADAMCORE_H19_H
#define ADAMCORE_H19_H

#include "adamcore.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADAMCORE_H19_COLS   80
#define ADAMCORE_H19_ROWS   25                       /* the last is off at first */
#define ADAMCORE_H19_WIDTH  (ADAMCORE_H19_COLS * 8)
#define ADAMCORE_H19_HEIGHT (ADAMCORE_H19_ROWS * 20) /* its lines are doubled */

typedef struct adamcore_h19 adamcore_h19;

/* Orphanware's unit, or Eve's (eve = 1), switched on. Eve's has a blinking block
 * for a cursor, and ESC f and ESC g, which switch its monitor between it and the
 * ADAM. NULL when there is no memory. */
adamcore_h19 *adamcore_h19_create(int eve);
/* Not while a core still has it: destroy that first, or take the unit out with
 * adamcore_set_serial(c, port, NULL, NULL). */
void adamcore_h19_destroy(adamcore_h19 *t);
/* Switches it off and on again. */
void adamcore_h19_power(adamcore_h19 *t);

/* Fits the unit to the core, on its own port: $54, or $4C for Eve's. Returns 0 in
 * a ColecoVision, which has no such card. */
int adamcore_h19_connect(adamcore_h19 *t, adamcore *c);

/* For any other line: a byte for the terminal, and the next byte of its answers
 * (to ESC n and ESC Z), or -1. */
void adamcore_h19_receive(adamcore_h19 *t, uint8_t c);
int  adamcore_h19_answer(adamcore_h19 *t);

/* What happened since the last call: Eve's unit was told to show itself or the
 * ADAM (the last one counts), its bell, or that anything was sent at all, which
 * is a time to show Orphanware's. */
#define ADAMCORE_H19_SHOW_SELF 1
#define ADAMCORE_H19_SHOW_ADAM 2
#define ADAMCORE_H19_BELL      4
#define ADAMCORE_H19_RECEIVED  8
int adamcore_h19_events(adamcore_h19 *t);

/* Draws what has changed since the last call, or everything (all = 1, for the
 * first one or a new buffer), in two colours of the host's. `pitch` is in pixels;
 * `frame` counts frames, for the cursor. Returns 1 if anything was drawn. */
int adamcore_h19_draw(adamcore_h19 *t, uint16_t *pixels, int pitch,
                      uint16_t ink, uint16_t paper, int all, unsigned frame);

/* The screen as text, each row a line without the spaces at its end. Graphics
 * characters are the letters they are sent as. 2026 bytes hold all of it. */
void adamcore_h19_text(const adamcore_h19 *t, char *out, unsigned size);

#ifdef __cplusplus
}
#endif

#endif /* ADAMCORE_H19_H */
