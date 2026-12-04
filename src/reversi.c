/*
 * zimwiki - Reversi (see reversi.h)
 *
 * The board is 64 bytes; the search copies it for each move (cheap at
 * this size, and nothing to undo).  The game keeps every position for
 * Undo.
 */
#include "reversi.h"

#define MAX_GAME   130		/* 60 moves plus passes */
#define MAX_PLY    64
#define WIN        10000

/* inside, the board is 10 x 10 with a border (EDGE) all round, so a
 * walk stops at the edge without tests: square (x, y) is (y+1)*10+x+1 */
#define B100(sq)   ((((sq) >> 3) + 1) * 10 + ((sq) & 7) + 1)
#define B64(i)     ((((i) / 10) - 1) * 8 + ((i) % 10) - 1)
#define EDGE       3
#define BSZ        100
#define PASS100    255	/* a pass, inside (64 is a square here) */

static uint8_t game[MAX_GAME][BSZ + 1];	/* positions: board + side at [BSZ] */
static int8_t played[MAX_GAME];		/* the square played into each, -1 */
static int ngame;			/* the position now is game[ngame] */

static const int8_t off[8] = { 1, 11, 10, 9, -1, -11, -10, -9 };

/* square values (corners good, the squares beside them bad), by 0..63 */
static const int8_t weight64[64] = {
	100, -20, 10,  5,  5, 10, -20, 100,
	-20, -50, -2, -2, -2, -2, -50, -20,
	 10,  -2, -1, -1, -1, -1,  -2,  10,
	  5,  -2, -1, -1, -1, -1,  -2,   5,
	  5,  -2, -1, -1, -1, -1,  -2,   5,
	 10,  -2, -1, -1, -1, -1,  -2,  10,
	-20, -50, -2, -2, -2, -2, -50, -20,
	100, -20, 10,  5,  5, 10, -20, 100,
};
static int8_t weight[BSZ];

/* the 64 squares (as 0..99) in the order to try them: best value first */
static uint8_t order[64];

static void make_order(void)
{
	int i, j;
	if (order[0])
		return;
	for (i = 0; i < 64; ++i) {
		order[i] = (uint8_t)B100(i);
		weight[B100(i)] = weight64[i];
	}
	for (i = 1; i < 64; ++i) {
		j = i;
		while (j > 0 && weight[order[j - 1]] < weight[order[j]]) {
			uint8_t t = order[j];
			order[j] = order[j - 1];
			order[j - 1] = t;
			j--;
		}
	}
}

/* is sq a move for side? */
static int is_move(const uint8_t *b, int sq, int side)
{
	int d, opp = 3 - side;
	for (d = 0; d < 8; ++d) {
		int o = off[d], p = sq + o;
		if (b[p] != opp)
			continue;
		p += o;
		while (b[p] == opp)
			p += o;
		if (b[p] == side)
			return 1;
	}
	return 0;
}

/* side plays at sq on b (a move): flips the discs */
static void play_at(uint8_t *b, int sq, int side)
{
	int d, opp = 3 - side;
	for (d = 0; d < 8; ++d) {
		int o = off[d], p = sq + o;
		if (b[p] != opp)
			continue;
		p += o;
		while (b[p] == opp)
			p += o;
		if (b[p] == side) {
			p -= o;
			while (p != sq) {
				b[p] = (uint8_t)side;
				p -= o;
			}
		}
	}
	b[sq] = (uint8_t)side;
}

/* moves for side, as 0..99 squares */
static int gen(const uint8_t *b, int side, uint8_t *out)
{
	int i, n = 0;
	for (i = 0; i < 64; ++i) {
		int sq = order[i];
		if (!b[sq] && is_move(b, sq, side))
			out[n++] = (uint8_t)sq;
	}
	return n;
}

static int count(const uint8_t *b, int c)
{
	int i, n = 0;
	for (i = 0; i < 64; ++i)
		n += b[order[i]] == c;
	return n;
}

/* ------------------------------------------------------------------ */
/* the game */

void rv_new(void)
{
	uint8_t *b = game[0];
	int i;
	make_order();
	memset(b, EDGE, BSZ);
	for (i = 0; i < 64; ++i)
		b[B100(i)] = RV_EMPTY;
	b[B100(27)] = b[B100(36)] = RV_WHITE;	/* d4 e5 as drawn */
	b[B100(28)] = b[B100(35)] = RV_BLACK;	/* e4 d5 */
	b[BSZ] = RV_BLACK;
	ngame = 0;
	played[0] = -1;
}

int rv_at(int sq) { return game[ngame][B100(sq)]; }
int rv_side(void) { return game[ngame][BSZ]; }
int rv_moves(void) { return ngame; }
int rv_last(void) { return ngame ? played[ngame] : -1; }
int rv_count(int c) { return count(game[ngame], c); }

int rv_legal(uint8_t *out)
{
	int n = gen(game[ngame], game[ngame][BSZ], out), i;
	for (i = 0; i < n; ++i)
		out[i] = (uint8_t)B64(out[i]);
	return n;
}

int rv_over(void)
{
	uint8_t m[64], *b = game[ngame];
	return !gen(b, b[BSZ], m) && !gen(b, 3 - b[BSZ], m);
}

int rv_play(int sq)
{
	uint8_t *b = game[ngame], *nb;
	int ok;
	if (ngame >= MAX_GAME - 1)
		return -1;
	if (sq == RV_PASS) {
		uint8_t m[64];
		ok = !gen(b, b[BSZ], m) && !rv_over();
	} else
		ok = sq >= 0 && sq < 64 && !b[B100(sq)] && is_move(b, B100(sq), b[BSZ]);
	if (!ok)
		return -1;
	nb = game[ngame + 1];
	memcpy(nb, b, BSZ + 1);
	if (sq != RV_PASS)
		play_at(nb, B100(sq), b[BSZ]);
	nb[BSZ] = (uint8_t)(3 - b[BSZ]);
	played[++ngame] = (int8_t)sq;
	return 0;
}

int rv_undo(void)
{
	if (!ngame)
		return -1;
	ngame--;
	return 0;
}

static uint32_t perft(const uint8_t *b, int side, int depth, int passed)
{
	uint8_t m[64], nb[BSZ];
	int n, i;
	uint32_t c = 0;
	if (!depth)
		return 1;
	n = gen(b, side, m);
	if (!n) {
		if (passed)
			return 1;	/* the game is over: a leaf */
		return perft(b, 3 - side, depth - 1, 1);
	}
	for (i = 0; i < n; ++i) {
		memcpy(nb, b, BSZ);
		play_at(nb, m[i], side);
		c += perft(nb, 3 - side, depth - 1, 0);
	}
	return c;
}

uint32_t rv_perft(int depth)
{
	return perft(game[ngame], game[ngame][BSZ], depth, 0);
}

/* ------------------------------------------------------------------ */
/* the engine */

static uint32_t nodes, max_nodes, max_ms, t0, noise_seed;
static int noise_amt, stop, can_stop;
static uint32_t (*now_fn)(void);
static void (*poll_fn)(void);

void rv_set_noise(uint32_t seed, int amount)
{
	noise_seed = seed;
	noise_amt = amount;
}

/* for side: square values (the squares beside a taken corner no longer
 * count against), mobility, and the corners */
static int eval(const uint8_t *b, int side)
{
	static const int8_t corner[4] = { 11, 18, 81, 88 };
	static const int8_t near[4][3] = { { 12, 21, 22 }, { 17, 28, 27 }, { 82, 71, 72 }, { 87, 78, 77 } };
	uint8_t m[64];
	int i, s = 0, opp = 3 - side, mob;
	for (i = 0; i < 64; ++i) {
		int q = order[i], c = b[q];
		if (c)
			s += c == side ? weight[q] : -weight[q];
	}
	for (i = 0; i < 4; ++i)
		if (b[(int)corner[i]]) {
			int k;
			for (k = 0; k < 3; ++k) {
				int q = near[i][k];
				if (b[q])
					s -= b[q] == side ? weight[q] : -weight[q];	/* undo the penalty */
			}
		}
	mob = gen(b, side, m) - gen(b, opp, m);
	s += mob * 8;
	if (noise_amt) {
		uint32_t h = noise_seed;
		for (i = 0; i < 64; ++i)
			h = (h ^ b[order[i]]) * 16777619u;
		s += (int)((h >> 20) % (uint32_t)(noise_amt + 1)) - noise_amt / 2;
	}
	return s;
}

static int final(const uint8_t *b, int side)
{
	int d = count(b, side) - count(b, 3 - side);
	return d > 0 ? WIN + d : d < 0 ? -WIN + d : 0;
}

static int search(uint8_t *b, int side, int depth, int alpha, int beta, int passed, int ply, int *best)
{
	uint8_t m[64], nb[BSZ];
	int n, i, bv = -WIN * 2;
	nodes++;
	if (!(nodes & 1023)) {
		if (poll_fn)
			poll_fn();
		if (can_stop && (nodes >= max_nodes || (now_fn && now_fn() - t0 >= max_ms)))
			stop = 1;
	}
	if (stop)
		return 0;
	n = gen(b, side, m);
	if (!n) {
		if (passed)
			return final(b, side);
		if (best)
			*best = PASS100;
		return -search(b, 3 - side, depth, -beta, -alpha, 1, ply + 1, NULL);
	}
	if (depth <= 0 || ply >= MAX_PLY)
		return eval(b, side);
	/* the root's best so far first */
	if (best && *best >= 0 && *best < BSZ)
		for (i = 1; i < n; ++i)
			if (m[i] == *best) {
				m[i] = m[0];
				m[0] = (uint8_t)*best;
				break;
			}
	for (i = 0; i < n; ++i) {
		int v;
		memcpy(nb, b, BSZ);
		play_at(nb, m[i], side);
		v = -search(nb, 3 - side, depth - 1, -beta, -alpha, 0, ply + 1, NULL);
		if (stop)
			return 0;
		if (v > bv) {
			bv = v;
			if (best)
				*best = m[i];
		}
		if (v > alpha)
			alpha = v;
		if (alpha >= beta)
			break;
	}
	return bv;
}

int rv_think(int max_depth, uint32_t mn, uint32_t mms, int exact,
	     uint32_t (*now)(void), void (*poll)(void),
	     int *score, int *depth, uint32_t *nodes_out)
{
	uint8_t m[64], b[BSZ];
	int n, d, best, side = rv_side(), empties, v = 0, got = 0;
	n = gen(game[ngame], side, m);
	if (score) *score = 0;
	if (depth) *depth = 0;
	if (nodes_out) *nodes_out = 0;
	if (!n)
		return RV_PASS;
	best = m[0];
	memcpy(b, game[ngame], BSZ);
	empties = count(b, RV_EMPTY);
	nodes = 0;
	max_nodes = mn;
	max_ms = mms;
	now_fn = now;
	poll_fn = poll;
	t0 = now ? now() : 0;
	stop = 0;
	can_stop = 0;
	/* deeper and deeper; near the end, after a quick look (which always
	 * finishes), straight to the end */
	if (empties <= exact)
		max_depth = empties;
	for (d = 1; d <= max_depth && d <= empties; ++d) {
		if (empties <= exact && got >= 4 && d < empties)
			d = empties;
		int b2 = best, r = search(b, side, d, -WIN * 2, WIN * 2, 0, 0, &b2);
		if (stop)
			break;
		best = b2;
		v = r;
		got = d;
		can_stop = 1;
		if (n == 1 || v > WIN / 2 || v < -WIN / 2)
			break;
		if (nodes >= max_nodes || (now && now() - t0 >= mms / 2))
			break;
	}
	if (score) *score = v;
	if (depth) *depth = got;
	if (nodes_out) *nodes_out = nodes;
	return best == PASS100 ? RV_PASS : B64(best);
}
