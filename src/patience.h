/*
 * zimwiki - Patience (Klondike) rules for the Games screen.
 *
 * Cards 0..51: suit * 13 + rank - 1, suits spade, heart, club, diamond
 * (hearts and diamonds red).  Piles: the stock, the waste, four
 * foundations and seven columns.  Every change can be undone.
 */
#ifndef ZW_PATIENCE_H
#define ZW_PATIENCE_H

#include "zw.h"

enum { PT_STOCK = 0, PT_WASTE = 1, PT_FOUND = 2, PT_TAB = 6, PT_PILES = 13 };
#define PT_RANK(c) ((c) % 13 + 1)
#define PT_SUIT(c) ((c) / 13)
#define PT_RED(c)  (PT_SUIT(c) & 1)

void pt_deal(uint32_t seed, int draw3);
void pt_set_draw3(int draw3);
int pt_draw3(void);
int pt_count(int pile);
int pt_card(int pile, int i);		/* 0 = the bottom card */
int pt_down(int pile);			/* face down cards at the bottom */
int pt_moves(void);
int pt_won(void);

/* the stock: turn over one or three, or put the waste back */
int pt_turn(void);			/* 0 done, -1 nothing to do */
/* can the cards from index i of pile from (to its top) go onto to? */
int pt_can(int from, int i, int to);
int pt_move(int from, int i, int to);	/* 0 done, -1 not allowed */
/* the best place for them: a foundation, then a column (-1 none) */
int pt_best(int from, int i);
/* when everything is face up and the stock and waste are empty, the
 * rest goes up by itself: returns how many cards went */
int pt_finish(void);
int pt_undo(void);			/* 0 done, -1 nothing to undo */

/* for the tests: set a pile directly */
void pt_set(int pile, const uint8_t *cards, int n, int down);

#endif
