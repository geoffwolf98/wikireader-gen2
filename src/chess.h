/*
 * zimwiki - a small chess engine for the Games screen.
 *
 * 0x88 board, legal move generation, alpha-beta search with iterative
 * deepening, quiescence, a transposition table and simple ordering.
 * Integers only, no 64-bit arithmetic, one game at a time (static
 * state).  Written for zimwiki; no code from other engines.
 */
#ifndef ZW_CHESS_H
#define ZW_CHESS_H

#include "zw.h"

/* pieces: colour | type */
enum { CH_EMPTY = 0, CH_P = 1, CH_N, CH_B, CH_R, CH_Q, CH_K };
#define CH_WHITE 0
#define CH_BLACK 8
#define CH_TYPE(p)  ((p) & 7)
#define CH_COLOUR(p) ((p) & 8)

/* squares are 0..63 in the interface: a1 = 0, h1 = 7, a8 = 56 */

/* a move: from, to (0..63), promotion type (CH_N..CH_Q or 0) */
typedef uint32_t ch_move_t;
#define CH_FROM(m)  ((int)((m) & 63))
#define CH_TO(m)    ((int)(((m) >> 6) & 63))
#define CH_PROMO(m) ((int)(((m) >> 12) & 7))
#define CH_MOVE(f, t, pr) ((ch_move_t)((f) | ((t) << 6) | ((pr) << 12)))

#define CH_MAX_MOVES 256

/* game state */
enum { CH_PLAYING, CH_MATE, CH_STALEMATE, CH_DRAW50, CH_DRAWREP, CH_DRAWMAT,
       CH_DRAWLONG };		/* the game reached CH_MAX_PLIES */
#define CH_MAX_PLIES 950	/* half moves in a game (the history's room) */

void ch_init(void);			/* once: hash keys */
void ch_new(void);			/* the starting position */
int ch_set_fen(const char *fen);	/* 0 ok, -1 bad */
int ch_piece(int sq);			/* CH_EMPTY or colour | type */
int ch_side(void);			/* CH_WHITE or CH_BLACK to move */
int ch_in_check(void);
int ch_legal(ch_move_t *out);		/* legal moves, returns the count */
int ch_play(ch_move_t m);		/* make a legal move: 0 ok, -1 not legal */
int ch_undo(void);			/* take back one move: 0 ok, -1 none */
int ch_plies(void);			/* moves made (half moves) */
ch_move_t ch_last(void);		/* the last move made, or 0 */
ch_move_t ch_history(int i);		/* move i of the game (0 = first) */
int ch_status(void);			/* CH_PLAYING or why the game is over */
uint32_t ch_perft(int depth);

/* the game so far in standard notation (SAN: e4, Nbd7, exd6, O-O-O,
 * e8=Q+, Rd8#), one move per entry; returns the count (at most max) */
int ch_san_list(char (*out)[8], int max);

/* search for the side to move.  Stops at max_depth, after max_nodes, or
 * after max_ms by now(); poll() is called every 1024 nodes (the device's
 * watchdog).  Returns the move (0 if none), its score in centipawns for
 * the side to move and the depth reached */
ch_move_t ch_think(int max_depth, uint32_t max_nodes, uint32_t max_ms,
		   uint32_t (*now)(void), void (*poll)(void),
		   int *score, int *depth, uint32_t *nodes);
/* evaluation noise (0 = none) so games differ: a seed per game */
void ch_set_noise(uint32_t seed, int amount);

#endif
