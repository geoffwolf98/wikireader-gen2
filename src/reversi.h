/*
 * zimwiki - Reversi for the Games screen: rules and an engine.
 *
 * Squares 0..63 (a1 = 0 at the top left as drawn, row by row).  Black
 * moves first.  The engine: alpha-beta with iterative deepening, moves
 * ordered by square value, an evaluation of square values, corners and
 * mobility, and play to the end (exact disc count) once few squares are
 * left.  Integers only; one game at a time.  Written for zimwiki.
 */
#ifndef ZW_REVERSI_H
#define ZW_REVERSI_H

#include "zw.h"

enum { RV_EMPTY = 0, RV_BLACK = 1, RV_WHITE = 2 };
#define RV_PASS 64		/* the move when there is none */

void rv_new(void);
int rv_at(int sq);
int rv_side(void);			/* RV_BLACK or RV_WHITE to move */
int rv_legal(uint8_t *out);		/* squares, returns the count (0: pass) */
int rv_play(int sq);			/* a legal square, or RV_PASS when none:
					   0 ok, -1 not legal */
int rv_undo(void);			/* one move back (a pass counts): 0 ok */
int rv_moves(void);			/* moves made, passes included */
int rv_last(void);			/* the last square played, RV_PASS, or -1 */
int rv_over(void);			/* neither side can move */
int rv_count(int colour);
uint32_t rv_perft(int depth);

/* best move for the side to move (RV_PASS if none); limits as for chess.
 * exact: play to the end once this many squares or fewer are empty */
int rv_think(int max_depth, uint32_t max_nodes, uint32_t max_ms, int exact,
	     uint32_t (*now)(void), void (*poll)(void),
	     int *score, int *depth, uint32_t *nodes);
void rv_set_noise(uint32_t seed, int amount);

#endif
