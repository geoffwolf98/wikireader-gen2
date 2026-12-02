/*
 * zimwiki - games: Untangle and Net, after Simon Tatham's Portable
 * Puzzle Collection (written afresh for the 240 x 208 1-bit touch
 * screen; no code from the collection), and Chess (engine in chess.c).
 *
 * Opened from the Games button on the search screen.  The app passes
 * touches, buttons and time in, and draws through games_draw.
 */
#ifndef ZW_GAMES_H
#define ZW_GAMES_H

#include "zw.h"

/* results: bit flags */
#define GAMES_REDRAW 1		/* the screen changed */
#define GAMES_LEAVE  2		/* back to the search screen */

/* touch phases (the app's PE_TOUCH_* map onto these) */
enum { GT_DOWN, GT_MOVE, GT_UP };

/* open on the game picker (or the game left open) */
void games_open(uint32_t seed);
void games_draw(uint8_t *fb);
int games_touch(int phase, int x, int y, uint32_t ms);
/* a short press: code is BTN_SEARCH, BTN_HISTORY or BTN_RANDOM */
int games_button(int code);
/* time based work (long press); returns GAMES_REDRAW when needed */
int games_tick(uint32_t ms);
/* 1 while games_tick must keep being called (a finger is down) */
int games_awake(void);
/* one line for the tests */
void games_describe(char *out, int cap);

#endif
