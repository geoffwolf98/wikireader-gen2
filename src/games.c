/*
 * zimwiki - games: Untangle and Net (see games.h)
 *
 * Untangle: a planar graph drawn with its points shuffled round a
 * circle.  Drag the points until no two lines cross.
 *
 * Net: a tree of pipes on a grid, every tile turned at random.  Tap a
 * tile to turn it clockwise, hold it to lock it.  Solved when every
 * tile is joined to the source in the middle with no loose ends.
 *
 * Chess: you (White) against the engine in chess.c, three levels.  Tap
 * a piece then a square (or drag it).  The game is kept in CHESS.DAT so
 * it survives power off.
 *
 * Integers only (the WikiReader has no FPU), no printf on the device.
 */
#include <stdio.h>
#include "games.h"
#include "gfx.h"
#include "font.h"
#include "plat.h"
#include "blockdev.h"
#include "chess.h"
#include "chess_pieces.h"
#include "reversi.h"
#include "patience.h"

#define GBAR      18		/* top bar */
#define HOLD_MS   500		/* Net: held this long locks a tile */
#define GRAB_R    18		/* Untangle: a touch this close takes a point */

#define UT_MAX    20		/* points */
#define UE_MAX    64		/* lines */
#define NET_MAX   9		/* grid side */

enum { GM_MENU, GM_UNTANGLE, GM_NET, GM_CHESS, GM_REVERSI, GM_PATIENCE };

static const int ut_sizes[3] = { 6, 10, 15 };
static const int net_sizes[3] = { 5, 7, 9 };
static const char *const chess_levels[3] = { "Easy", "Medium", "Hard" };

/* Net directions: bit 0 right, 1 up, 2 left, 3 down */
static const int ndx[4] = { 1, 0, -1, 0 };
static const int ndy[4] = { 0, -1, 0, 1 };

static struct games {
	int mode;		/* GM_ */
	int game;		/* the game last played (GM_UNTANGLE / GM_NET) */
	int level[6];		/* chosen size per game (by GM_), 0-2 */
	int playing;		/* a puzzle is set up and not yet left */
	int won, moves;
	uint32_t rng;

	/* touch */
	int down, moved, held, pressed;	/* pressed: menu button or bar area, -1 none */
	int tx0, ty0;
	uint32_t down_ms;

	/* Untangle */
	int n, ne, drag, gx, gy, cross;
	int16_t vx[UT_MAX], vy[UT_MAX];
	int16_t sx[UT_MAX], sy[UT_MAX];	/* a solution (where they were made) */
	uint8_t ea[UE_MAX], eb[UE_MAX];

	/* Net */
	int w, h, cs, ox, oy, live, cell;
	uint8_t tile[NET_MAX * NET_MAX];
	uint8_t sol[NET_MAX * NET_MAX];	/* the tiles as made */
	uint8_t lock[NET_MAX * NET_MAX];
	uint8_t lit[NET_MAX * NET_MAX];

	/* Chess */
	int ch_ready;		/* a game is set up (new or loaded) */
	int ch_loaded;		/* CHESS.DAT looked at */
	int ch_file;		/* CHESS.DAT is on the card: saving may write it */
	int ch_sel, ch_sel_new;	/* the selected square (0-63) or -1 */
	int ch_down_sq;
	int ch_think;		/* 1 drawn "thinking" next, 2 think now */
	int ch_status;
	int ch_new_armed;	/* New tapped once in a game: tap again */
	int ch_human;		/* CH_WHITE, or CH_BLACK after Swap */
	ch_move_t ch_hint;	/* the suggested move shown, or 0 */
	int ch_hinting;		/* the thinking under way is for a hint */
	int ch_hints;		/* hints asked for this game */
	int ch_list, ch_list_top, ch_list_top0;	/* the move list */
	int ch_promo, ch_pf, ch_pt;	/* choosing a promotion: from, to */

	/* Reversi (not kept over power off) */
	int rv_ready;		/* a game is set up */
	int rv_think;		/* 1 drawn "thinking" next, 2 think now */
	int rv_note;		/* 1 "You pass", 2 "I pass" (until your next move) */
	int rv_nleg;
	uint8_t rv_leg[64];

	/* Patience (not kept over power off) */
	int pt_ready;
	int pt_sel, pt_sel_i;	/* the selected pile and card, pt_sel -1 none */
	int pt_armed;		/* RANDOM pressed once during a game */
	uint32_t pt_t0, pt_tend;	/* when dealt, when won */
	int ch_score, ch_depth;
	uint32_t ch_nodes, ch_ms;
	ch_move_t ch_moves[CH_MAX_MOVES];
	int ch_nmoves;
} G;

/* ------------------------------------------------------------------ */
/* helpers */

static uint32_t rnd(void)
{
	/* xorshift32 */
	uint32_t x = G.rng ? G.rng : 0x2545f491u;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	G.rng = x;
	return x;
}

static int rnd_n(int n)
{
	return (int)((rnd() >> 8) % (uint32_t)n);
}

/* "123" into out, returns the end */
static char *put_int(char *out, int v)
{
	char t[12];
	int k = 0;
	if (v < 0) {
		*out++ = '-';
		v = -v;
	}
	do {
		t[k++] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	while (k)
		*out++ = t[--k];
	*out = 0;
	return out;
}

static char *put_str(char *out, const char *s)
{
	while (*s)
		*out++ = *s++;
	*out = 0;
	return out;
}

/* ------------------------------------------------------------------ */
/* drawing */

static uint8_t *F;

static void px(int x, int y, int c)
{
	uint8_t m, *d;
	if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H)
		return;
	d = F + y * SCREEN_STRIDE + (x >> 3);
	m = (uint8_t)(0x80 >> (x & 7));
	if (c == BLACK)
		*d |= m;
	else
		*d &= (uint8_t)~m;
}

static void fill(int x, int y, int w, int h, int c)
{
	if (w > 0 && h > 0)
		gfx_fill(F, SCREEN_STRIDE, SCREEN_H, x, y, w, h, c);
}

static void rect(int x, int y, int w, int h)
{
	gfx_rect(F, SCREEN_STRIDE, SCREEN_H, x, y, w, h, BLACK);
}

static void line(int x0, int y0, int x1, int y1, int thick)
{
	int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
	int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	for (;;) {
		px(x0, y0, BLACK);
		if (thick) {
			px(x0 + 1, y0, BLACK);
			px(x0, y0 + 1, BLACK);
			px(x0 + 1, y0 + 1, BLACK);
		}
		if (x0 == x1 && y0 == y1)
			break;
		{
			int e2 = 2 * err;
			if (e2 >= dy) {
				err += dy;
				x0 += sx;
			}
			if (e2 <= dx) {
				err += dx;
				y0 += sy;
			}
		}
	}
}

/* a line r pixels either side of the centre line */
static void fat_line(int x0, int y0, int x1, int y1, int r, int c)
{
	int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
	int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	for (;;) {
		fill(x0 - r, y0 - r, 2 * r + 1, 2 * r + 1, c);
		if (x0 == x1 && y0 == y1)
			break;
		{
			int e2 = 2 * err;
			if (e2 >= dy) {
				err += dy;
				x0 += sx;
			}
			if (e2 <= dx) {
				err += dx;
				y0 += sy;
			}
		}
	}
}

/* a filled disc (c BLACK or WHITE) */
static void disc(int cx, int cy, int r, int c)
{
	int y;
	for (y = -r; y <= r; ++y) {
		int x = 0;
		while ((x + 1) * (x + 1) + y * y <= r * r + r)
			x++;
		fill(cx - x, cy + y, 2 * x + 1, 1, c);
	}
}

static int text(int x, int base, int f, const char *s, int c)
{
	return font_draw(F, SCREEN_STRIDE, SCREEN_H, x, base, f, s, strlen(s), c);
}

static void text_centre(int cx, int base, int f, const char *s, int c)
{
	text(cx - font_width(f, s, strlen(s)) / 2, base, f, s, c);
}

static void text_right(int xr, int base, int f, const char *s, int c)
{
	text(xr - font_width(f, s, strlen(s)), base, f, s, c);
}

/* the top bar: "< Games" or "< Back" on the left, a title in the
 * middle and "New" on the right (in a game) */
#define BAR_LEFT_W  58
#define BAR_RIGHT_X 196
static void bar(const char *left, const char *mid, const char *right)
{
	fill(0, 0, SCREEN_W, GBAR, WHITE);
	gfx_fill(F, SCREEN_STRIDE, SCREEN_H, 0, GBAR - 1, SCREEN_W, 1, BLACK);
	if (G.pressed == 100)
		fill(0, 0, BAR_LEFT_W, GBAR - 1, BLACK);
	if (G.pressed == 101 && right)
		fill(BAR_RIGHT_X, 0, SCREEN_W - BAR_RIGHT_X, GBAR - 1, BLACK);
	{
		/* a small left pointing triangle and the label */
		int i, c = G.pressed == 100 ? WHITE : BLACK;
		for (i = 0; i < 5; ++i)
			fill(4 + i, 9 - i, 1, 2 * i + 1, c);
		text(12, 13, FONT_BOLD, left, c);
	}
	text_centre(126, 13, FONT_BOLD, mid, BLACK);
	if (right)
		text_right(SCREEN_W - 6, 13, FONT_BOLD, right, G.pressed == 101 ? WHITE : BLACK);
}

/* ------------------------------------------------------------------ */
/* Untangle */

#define UT_X0 10
#define UT_X1 (SCREEN_W - 11)
#define UT_Y0 (GBAR + 9)
#define UT_Y1 (SCREEN_H - 10)

static int orient(int ax, int ay, int bx, int by, int cx, int cy)
{
	int32_t v = (int32_t)(bx - ax) * (cy - ay) - (int32_t)(by - ay) * (cx - ax);
	return v > 0 ? 1 : v < 0 ? -1 : 0;
}

/* c on the segment a-b (given they are in line) */
static int on_seg(int ax, int ay, int bx, int by, int cx, int cy)
{
	return cx >= ZW_MIN(ax, bx) && cx <= ZW_MAX(ax, bx) &&
	       cy >= ZW_MIN(ay, by) && cy <= ZW_MAX(ay, by);
}

/* lines a-b and c-d cross (lines sharing a point do not, unless
 * they lie along each other) */
static int seg_cross(const int16_t *x, const int16_t *y, int a, int b, int c, int d)
{
	int o1, o2, o3, o4;
	if (a == c || a == d || b == c || b == d) {
		/* shared point: only overlapping in line counts */
		int s = (a == c || a == d) ? a : b;
		int p = s == a ? b : a, q = (c == s) ? d : c;
		if (orient(x[s], y[s], x[p], y[p], x[q], y[q]) != 0)
			return 0;
		/* in line: they overlap if p and q are on the same side of s */
		return ((x[p] - x[s]) * (x[q] - x[s]) + (y[p] - y[s]) * (y[q] - y[s])) > 0;
	}
	o1 = orient(x[a], y[a], x[b], y[b], x[c], y[c]);
	o2 = orient(x[a], y[a], x[b], y[b], x[d], y[d]);
	o3 = orient(x[c], y[c], x[d], y[d], x[a], y[a]);
	o4 = orient(x[c], y[c], x[d], y[d], x[b], y[b]);
	if (o1 * o2 < 0 && o3 * o4 < 0)
		return 1;
	if (!o1 && on_seg(x[a], y[a], x[b], y[b], x[c], y[c])) return 1;
	if (!o2 && on_seg(x[a], y[a], x[b], y[b], x[d], y[d])) return 1;
	if (!o3 && on_seg(x[c], y[c], x[d], y[d], x[a], y[a])) return 1;
	if (!o4 && on_seg(x[c], y[c], x[d], y[d], x[b], y[b])) return 1;
	return 0;
}

static int ut_count(void)
{
	int i, j, n = 0;
	for (i = 0; i < G.ne; ++i)
		for (j = i + 1; j < G.ne; ++j)
			n += seg_cross(G.vx, G.vy, G.ea[i], G.eb[i], G.ea[j], G.eb[j]);
	return n;
}

/* does edge i cross any other edge? */
static int ut_edge_crossed(int i)
{
	int j;
	for (j = 0; j < G.ne; ++j)
		if (j != i && seg_cross(G.vx, G.vy, G.ea[i], G.eb[i], G.ea[j], G.eb[j]))
			return 1;
	return 0;
}

static void ut_new(void)
{
	int n = ut_sizes[G.level[GM_UNTANGLE]], i, j, k, tries;
	uint8_t deg[UT_MAX];
	struct { int32_t key; uint8_t a, b; } pr[UT_MAX * (UT_MAX - 1) / 2];
	int np = 0;

	G.n = n;
	/* points scattered with some room between them (closer if they
	 * will not fit) */
	for (i = 0; i < n; ++i) {
		int ok = 0;
		for (tries = 0; tries < 400 && !ok; ++tries) {
			int md = tries < 200 ? 34 : tries < 300 ? 24 : 14;
			G.vx[i] = (int16_t)(UT_X0 + 6 + rnd_n(UT_X1 - UT_X0 - 12));
			G.vy[i] = (int16_t)(UT_Y0 + 6 + rnd_n(UT_Y1 - UT_Y0 - 12));
			ok = 1;
			for (j = 0; j < i && ok; ++j) {
				int dx = G.vx[i] - G.vx[j], dy = G.vy[i] - G.vy[j];
				if (dx * dx + dy * dy < md * md)
					ok = 0;
			}
		}
	}
	/* every pair, shortest first (with some shake so it is not a
	 * plain triangulation) */
	for (i = 0; i < n; ++i)
		for (j = i + 1; j < n; ++j) {
			int dx = G.vx[i] - G.vx[j], dy = G.vy[i] - G.vy[j];
			int32_t d = dx * dx + dy * dy;
			pr[np].key = d + (int32_t)rnd_n((int)(d / 2 + 1));
			pr[np].a = (uint8_t)i;
			pr[np].b = (uint8_t)j;
			np++;
		}
	for (i = 1; i < np; ++i) {	/* insertion sort: at most 190 */
		k = i;
		while (k > 0 && pr[k - 1].key > pr[k].key) {
			int32_t t = pr[k].key;
			uint8_t ta = pr[k].a, tb = pr[k].b;
			pr[k].key = pr[k - 1].key; pr[k].a = pr[k - 1].a; pr[k].b = pr[k - 1].b;
			pr[k - 1].key = t; pr[k - 1].a = ta; pr[k - 1].b = tb;
			k--;
		}
	}
	/* add each line that crosses none already there, at most four
	 * lines to a point: a planar graph, so a solution exists */
	memset(deg, 0, sizeof(deg));
	G.ne = 0;
	for (k = 0; k < np && G.ne < UE_MAX; ++k) {
		int a = pr[k].a, b = pr[k].b, bad = 0;
		if (deg[a] >= 4 || deg[b] >= 4)
			continue;
		for (j = 0; j < G.ne && !bad; ++j)
			bad = seg_cross(G.vx, G.vy, a, b, G.ea[j], G.eb[j]);
		/* nor passing over another point */
		for (j = 0; j < n && !bad; ++j)
			if (j != a && j != b &&
			    orient(G.vx[a], G.vy[a], G.vx[b], G.vy[b], G.vx[j], G.vy[j]) == 0 &&
			    on_seg(G.vx[a], G.vy[a], G.vx[b], G.vy[b], G.vx[j], G.vy[j]))
				bad = 1;
		if (bad)
			continue;
		G.ea[G.ne] = (uint8_t)a;
		G.eb[G.ne] = (uint8_t)b;
		G.ne++;
		deg[a]++;
		deg[b]++;
	}
	memcpy(G.sx, G.vx, sizeof(G.sx));
	memcpy(G.sy, G.vy, sizeof(G.sy));
	/* shuffle the points round a circle until some lines cross */
	for (tries = 0; tries < 50; ++tries) {
		uint8_t ord[UT_MAX];
		static const int16_t cs16[16][2] = {	/* cos, sin * 1024 for 0..15/16 turns */
			{1024, 0}, {946, 392}, {724, 724}, {392, 946}, {0, 1024}, {-392, 946},
			{-724, 724}, {-946, 392}, {-1024, 0}, {-946, -392}, {-724, -724},
			{-392, -946}, {0, -1024}, {392, -946}, {724, -724}, {946, -392} };
		int cx = SCREEN_W / 2, cy = (UT_Y0 + UT_Y1) / 2, r = (UT_Y1 - UT_Y0) / 2;
		for (i = 0; i < n; ++i)
			ord[i] = (uint8_t)i;
		for (i = n - 1; i > 0; --i) {
			j = rnd_n(i + 1);
			k = ord[i]; ord[i] = ord[j]; ord[j] = (uint8_t)k;
		}
		for (i = 0; i < n; ++i) {
			/* position i of n round the circle: interpolate the
			 * 16 point table (good enough for spacing) */
			int a = i * 16 * 64 / n, s = a >> 6, f = a & 63;
			int c0 = cs16[s][0], s0 = cs16[s][1];
			int c1 = cs16[(s + 1) & 15][0], s1 = cs16[(s + 1) & 15][1];
			int c = c0 + (c1 - c0) * f / 64, sn = s0 + (s1 - s0) * f / 64;
			G.vx[ord[i]] = (int16_t)(cx + c * r / 1024);
			G.vy[ord[i]] = (int16_t)(cy - sn * r / 1024);
		}
		if (ut_count() > 0)
			break;
	}
	G.cross = ut_count();
	G.drag = -1;
}

static void ut_draw(void)
{
	char t[40], *p;
	int i;
	p = put_str(t, "Crossings ");
	put_int(p, G.cross);
	bar("Games", G.won ? "Solved!" : t, "New");
	for (i = 0; i < G.ne; ++i) {
		int a = G.ea[i], b = G.eb[i];
		line(G.vx[a], G.vy[a], G.vx[b], G.vy[b],
		     G.drag >= 0 && (a == G.drag || b == G.drag));
	}
	for (i = 0; i < G.n; ++i) {
		if (i == G.drag) {
			disc(G.vx[i], G.vy[i], 8, BLACK);
			disc(G.vx[i], G.vy[i], 6, WHITE);
			disc(G.vx[i], G.vy[i], 3, BLACK);
		} else {
			disc(G.vx[i], G.vy[i], 5, WHITE);
			disc(G.vx[i], G.vy[i], 4, BLACK);
		}
	}
	if (G.won) {
		p = put_str(t, "Solved in ");
		p = put_int(p, G.moves);
		put_str(p, G.moves == 1 ? " move" : " moves");
		fill(30, SCREEN_H - 30, SCREEN_W - 60, 24, WHITE);
		rect(30, SCREEN_H - 30, SCREEN_W - 60, 24);
		text_centre(SCREEN_W / 2, SCREEN_H - 13, FONT_BOLD, t, BLACK);
	}
	(void)ut_edge_crossed;
}

static int ut_touch(int phase, int x, int y)
{
	int i;
	if (phase == GT_DOWN) {
		int best = -1, bd = GRAB_R * GRAB_R + 1;
		if (G.won)
			return 0;
		for (i = 0; i < G.n; ++i) {
			int dx = G.vx[i] - x, dy = G.vy[i] - y, d = dx * dx + dy * dy;
			if (d < bd) {
				bd = d;
				best = i;
			}
		}
		G.drag = best;
		if (best >= 0) {
			G.gx = G.vx[best] - x;
			G.gy = G.vy[best] - y;
		}
		return GAMES_REDRAW;
	}
	if (G.drag < 0)
		return 0;
	x += G.gx;
	y += G.gy;
	G.vx[G.drag] = (int16_t)ZW_MAX(UT_X0, ZW_MIN(UT_X1, x));
	G.vy[G.drag] = (int16_t)ZW_MAX(UT_Y0, ZW_MIN(UT_Y1, y));
	G.cross = ut_count();
	if (phase == GT_UP) {
		if (G.moved)
			G.moves++;
		G.drag = -1;
		if (!G.cross)
			G.won = 1;
	}
	return GAMES_REDRAW;
}

/* ------------------------------------------------------------------ */
/* Net */

static int cw(int t)
{
	return ((t >> 1) | (t << 3)) & 15;
}

static int net_bits(int t)
{
	return (t & 1) + ((t >> 1) & 1) + ((t >> 2) & 1) + ((t >> 3) & 1);
}

/* which tiles are joined to the source; 1 if solved */
static int net_light(void)
{
	int q[NET_MAX * NET_MAX], qh = 0, qt = 0, i, loose = 0;
	int s = (G.h / 2) * G.w + G.w / 2;
	memset(G.lit, 0, sizeof(G.lit));
	G.lit[s] = 1;
	q[qt++] = s;
	while (qh < qt) {
		int c = q[qh++], x = c % G.w, y = c / G.w, d;
		for (d = 0; d < 4; ++d) {
			int nx = x + ndx[d], ny = y + ndy[d], nc;
			if (!(G.tile[c] & (1 << d)))
				continue;
			if (nx < 0 || ny < 0 || nx >= G.w || ny >= G.h) {
				loose = 1;
				continue;
			}
			nc = ny * G.w + nx;
			if (!(G.tile[nc] & (1 << ((d + 2) & 3)))) {
				loose = 1;
				continue;
			}
			if (!G.lit[nc]) {
				G.lit[nc] = 1;
				q[qt++] = nc;
			}
		}
	}
	G.live = qt;
	(void)i;
	return !loose && qt == G.w * G.h;
}

static void net_new(void)
{
	int w = net_sizes[G.level[GM_NET]], n = w * w, i, tries;
	struct { uint8_t c, d; } fr[NET_MAX * NET_MAX * 4];
	uint8_t in[NET_MAX * NET_MAX];
	int nf = 0, s;

	G.w = G.h = w;
	G.cs = ZW_MIN((SCREEN_H - GBAR - 1) / w, SCREEN_W / w);
	G.ox = (SCREEN_W - w * G.cs) / 2;
	G.oy = GBAR + 1 + (SCREEN_H - GBAR - 1 - w * G.cs) / 2;
	memset(G.tile, 0, sizeof(G.tile));
	memset(G.lock, 0, sizeof(G.lock));
	memset(in, 0, sizeof(in));
	/* a random spanning tree, grown from the middle */
	s = (w / 2) * w + w / 2;
	in[s] = 1;
	for (i = 0; i < 4; ++i) {
		fr[nf].c = (uint8_t)s;
		fr[nf].d = (uint8_t)i;
		nf++;
	}
	while (nf) {
		int k = rnd_n(nf), c = fr[k].c, d = fr[k].d;
		int x = c % w + ndx[d], y = c / w + ndy[d], nc;
		fr[k] = fr[--nf];
		if (x < 0 || y < 0 || x >= w || y >= w)
			continue;
		nc = y * w + x;
		if (in[nc])
			continue;
		/* no four way joins: a cross can never be turned wrong, so
		 * it is a free tile */
		if (net_bits(G.tile[c]) >= 3)
			continue;
		in[nc] = 1;
		G.tile[c] |= (uint8_t)(1 << d);
		G.tile[nc] |= (uint8_t)(1 << ((d + 2) & 3));
		for (i = 0; i < 4; ++i) {
			fr[nf].c = (uint8_t)nc;
			fr[nf].d = (uint8_t)i;
			nf++;
		}
	}
	/* a tile left out (every neighbour full): join it to any
	 * neighbour in the tree, even if that makes a cross */
	for (i = 0; i < n; ++i)
		if (!in[i]) {
			int d, x = i % w, y = i / w;
			for (d = 0; d < 4; ++d) {
				int nx = x + ndx[d], ny = y + ndy[d];
				if (nx >= 0 && ny >= 0 && nx < w && ny < w && in[ny * w + nx]) {
					G.tile[i] |= (uint8_t)(1 << d);
					G.tile[ny * w + nx] |= (uint8_t)(1 << ((d + 2) & 3));
					in[i] = 1;
					break;
				}
			}
			if (!in[i])
				i = -1;		/* a neighbour joins later: go round again */
		}
	memcpy(G.sol, G.tile, sizeof(G.sol));
	/* turn every tile at random (until it is not already solved) */
	for (tries = 0; tries < 20; ++tries) {
		for (i = 0; i < n; ++i) {
			int r = rnd_n(4);
			while (r--)
				G.tile[i] = (uint8_t)cw(G.tile[i]);
		}
		if (!net_light())
			break;
	}
	net_light();
}

static void net_tile(int i)
{
	int x = G.ox + (i % G.w) * G.cs, y = G.oy + (i / G.w) * G.cs, cs = G.cs;
	int t = G.tile[i], lit = G.lit[i], d;
	int th = cs / 5, cx, cy, c0;
	int src = i == (G.h / 2) * G.w + G.w / 2;
	if (th < 4)
		th = 4;
	if (th & 1)
		th++;
	cx = x + cs / 2;
	cy = y + cs / 2;
	c0 = th / 2;
	/* locked: a light grey (one pixel in four) */
	if (G.lock[i]) {
		int yy, xx;
		for (yy = y + 1; yy < y + cs; yy += 2)
			for (xx = x + 1 + ((yy >> 1) & 1); xx < x + cs; xx += 2)
				px(xx, yy, BLACK);
	}
	/* the pipe: black arms, then hollowed out unless lit */
	for (d = 0; d < 4; ++d) {
		if (!(t & (1 << d)))
			continue;
		if (d == 0) fill(cx - c0, cy - c0, x + cs - (cx - c0), th, BLACK);
		if (d == 2) fill(x, cy - c0, cx + c0 - x, th, BLACK);
		if (d == 1) fill(cx - c0, y, th, cy + c0 - y, BLACK);
		if (d == 3) fill(cx - c0, cy - c0, th, y + cs - (cy - c0), BLACK);
	}
	if (!lit) {
		for (d = 0; d < 4; ++d) {
			if (!(t & (1 << d)))
				continue;
			if (d == 0) fill(cx - c0 + 1, cy - c0 + 1, x + cs - (cx - c0) - 1, th - 2, WHITE);
			if (d == 2) fill(x, cy - c0 + 1, cx + c0 - x - 1, th - 2, WHITE);
			if (d == 1) fill(cx - c0 + 1, y, th - 2, cy + c0 - y - 1, WHITE);
			if (d == 3) fill(cx - c0 + 1, cy - c0 + 1, th - 2, y + cs - (cy - c0) - 1, WHITE);
		}
	}
	/* an end (one arm): a box; the source: a bigger box */
	if (src || net_bits(t) == 1) {
		int b = src ? cs / 2 : cs / 3;
		if (b < th + 4)
			b = th + 4;
		fill(cx - b / 2, cy - b / 2, b, b, BLACK);
		if (src)
			fill(cx - b / 2 + 3, cy - b / 2 + 3, b - 6, b - 6, WHITE),
			fill(cx - b / 2 + 5, cy - b / 2 + 5, b - 10, b - 10, BLACK);
		else if (!lit)
			fill(cx - b / 2 + 1, cy - b / 2 + 1, b - 2, b - 2, WHITE);
	}
}

static void net_draw(void)
{
	char t[40], *p;
	int i, n = G.w * G.h;
	p = put_int(t, G.live);
	*p++ = '/';
	put_int(p, n);
	bar("Games", G.won ? "Solved!" : t, "New");
	/* the grid, dotted */
	for (i = 0; i <= G.w; ++i) {
		int k;
		for (k = 0; k <= G.h * G.cs; k += 2) {
			px(G.ox + i * G.cs, G.oy + k, BLACK);
			px(G.ox + k, G.oy + i * G.cs, BLACK);
		}
	}
	for (i = 0; i < n; ++i)
		net_tile(i);
	if (G.cell >= 0 && G.down && !G.held) {
		int x = G.ox + (G.cell % G.w) * G.cs, y = G.oy + (G.cell / G.w) * G.cs;
		rect(x + 1, y + 1, G.cs - 1, G.cs - 1);
	}
	if (G.won) {
		p = put_str(t, "Solved in ");
		p = put_int(p, G.moves);
		put_str(p, G.moves == 1 ? " move" : " moves");
		fill(30, SCREEN_H / 2 - 12, SCREEN_W - 60, 24, WHITE);
		rect(30, SCREEN_H / 2 - 12, SCREEN_W - 60, 24);
		text_centre(SCREEN_W / 2, SCREEN_H / 2 + 5, FONT_BOLD, t, BLACK);
	}
}

static int net_cell(int x, int y)
{
	if (x < G.ox || y < G.oy || x >= G.ox + G.w * G.cs || y >= G.oy + G.h * G.cs)
		return -1;
	return ((y - G.oy) / G.cs) * G.w + (x - G.ox) / G.cs;
}

static int net_touch(int phase, int x, int y)
{
	int c = net_cell(x, y);
	if (phase == GT_DOWN) {
		G.cell = G.won ? -1 : c;
		return GAMES_REDRAW;
	}
	if (phase == GT_MOVE) {
		if (c != G.cell && G.cell >= 0) {
			G.cell = -1;	/* slid off: nothing happens */
			return GAMES_REDRAW;
		}
		return 0;
	}
	/* up */
	if (G.cell >= 0 && c == G.cell && !G.held && !G.lock[c]) {
		G.tile[c] = (uint8_t)cw(G.tile[c]);
		G.moves++;
		if (net_light())
			G.won = 1;
	}
	G.cell = -1;
	return GAMES_REDRAW;
}


/* ------------------------------------------------------------------ */
/* Chess */

#define SQ        26		/* 8 x 26 = 208: the full screen height */
#define PANEL_X   (8 * SQ)	/* the panel on the right, 32 px */
#define PB_H      26		/* its buttons: Menu, Undo, New, Hint/Swap */
#define CH_FILE   "CHESS.DAT"
#define CH_MAGIC  0x4843575au	/* "ZWCH" */
#define CH_SAVE_MAX 500		/* half moves kept in CHESS.DAT (always 1008
				   bytes written; the blank file is 1024) */
#define MV_Y      192		/* "Mv 12" at the panel's foot: the move list */
#define ML_W      (8 * SQ)	/* the move list, over the board */
#define ML_ROW    13
#define ML_TOP    17		/* its title bar */
#define ML_ROWS   ((SCREEN_H - ML_TOP) / ML_ROW)

/* per level: depth, nodes, time, evaluation noise (so games differ).
 * The WikiReader searches about 5,000 positions a second at most (Hard
 * took 15 s a move with an 80,000 budget in 1.0.65), so the budgets
 * are sized to finish before the time limits: Easy about 1 s, Medium
 * about 3 s, Hard about 10 s.  The move list shows the real times */
static const struct { int depth; uint32_t nodes, ms; int noise; } ch_lv[3] = {
	{ 2, 4000, 2000, 50 },
	{ 64, 15000, 5000, 16 },
	{ 64, 50000, 12000, 6 },
};

/* the move list in SAN, made when it opens */
static char ch_san[CH_MAX_PLIES][8];
static int ch_nsan;

/* how long each of the WikiReader's moves took (by half move; not kept
 * over power off): ms and positions searched */
static uint32_t ch_mms[CH_MAX_PLIES], ch_mnodes[CH_MAX_PLIES];
static uint8_t ch_mknown[CH_MAX_PLIES];

/* the promotion choice, over the middle of the board */
#define PR_W (4 * SQ + 4)
#define PR_X ((8 * SQ - PR_W) / 2)
#define PR_Y (3 * SQ + 6)
#define PR_H (SQ + 20)
static const int pr_types[4] = { CH_Q, CH_R, CH_B, CH_N };

/* the board is turned round when you play Black */
static int flip(void) { return G.ch_human == CH_BLACK; }
static int sq_x(int sq) { return (flip() ? 7 - (sq & 7) : (sq & 7)) * SQ; }
static int sq_y(int sq) { return (flip() ? (sq >> 3) : 7 - (sq >> 3)) * SQ; }

static int sq_at(int x, int y)
{
	int f, r;
	if (x < 0 || y < 0 || x >= 8 * SQ || y >= 8 * SQ)
		return -1;
	f = x / SQ;
	r = 7 - y / SQ;
	return flip() ? (7 - r) * 8 + (7 - f) : r * 8 + f;
}

static int own(int sq)
{
	int p = sq >= 0 ? ch_piece(sq) : 0;
	return p && CH_COLOUR(p) == G.ch_human;
}

static void ch_refresh(void)
{
	G.ch_nmoves = ch_legal(G.ch_moves);
	G.ch_status = ch_status();
}

static void ch_save(void)
{
	uint8_t buf[8 + 2 * CH_SAVE_MAX];
	int n = ch_plies(), i;
	/* the file is never created here: making a file on the card can
	 * take long enough to trip the watchdog (see plat_save).  The
	 * release has a blank CHESS.DAT; without it games are not kept */
	if (!G.ch_file || n > CH_SAVE_MAX)
		return;		/* a very long game: the start stays saved */
	memset(buf, 0, sizeof(buf));
	zw_wr32(buf, CH_MAGIC);
	buf[4] = 1;
	/* the level, and 0x80 when you play Black */
	buf[5] = (uint8_t)(G.level[GM_CHESS] | (G.ch_human == CH_BLACK ? 0x80 : 0));
	zw_wr16(buf + 6, (uint16_t)n);
	for (i = 0; i < n; ++i)
		zw_wr16(buf + 8 + 2 * i, (uint16_t)ch_history(i));
	if (plat_save(CH_FILE, buf, sizeof(buf)) == 0)
		bd_invalidate();
}

static void ch_load(void)
{
	uint8_t *buf = NULL;
	uint32_t len = 0;
	G.ch_loaded = 1;
	G.ch_human = CH_WHITE;
	ch_init();
	if (plat_load_max(CH_FILE, 8 + 2 * CH_SAVE_MAX, &buf, &len) != 0)
		return;
	/* big enough to save into without growing it */
	G.ch_file = len >= 8 + 2 * CH_SAVE_MAX;
	if (len >= 8 && zw_rd32(buf) == CH_MAGIC && buf[4] == 1) {
		int n = zw_rd16(buf + 6), i;
		ch_new();
		if ((buf[5] & 0x7f) < 3)
			G.level[GM_CHESS] = buf[5] & 0x7f;
		G.ch_human = (buf[5] & 0x80) ? CH_BLACK : CH_WHITE;
		for (i = 0; i < n && 8 + 2 * i + 2 <= (int)len; ++i)
			if (ch_play(zw_rd16(buf + 8 + 2 * i)) != 0)
				break;
		G.ch_ready = 1;
		G.ch_sel = -1;
		G.ch_hint = 0;
		ch_refresh();
		/* switched off while the WikiReader was thinking */
		G.ch_think = G.ch_status == CH_PLAYING && ch_side() != G.ch_human;
	}
	zw_free(buf);
}

static void ch_start(void)
{
	ch_init();
	ch_new();
	G.ch_ready = 1;
	G.ch_human = CH_WHITE;
	G.ch_sel = -1;
	G.ch_hint = 0;
	G.ch_hints = 0;
	G.ch_think = 0;
	G.ch_new_armed = 0;
	G.ch_list = 0;
	G.ch_promo = 0;
	G.ch_score = G.ch_depth = 0;
	memset(ch_mknown, 0, sizeof(ch_mknown));
	ch_set_noise(rnd(), ch_lv[G.level[GM_CHESS]].noise);
	ch_refresh();
	ch_save();
}

/* the game is going on and something has been played */
static int ch_in_game(void)
{
	return G.ch_ready && G.ch_status == CH_PLAYING && ch_plies() > 0;
}

/* Swap: before the first move, once: you take Black and the
 * WikiReader opens as White */
static int ch_can_swap(void)
{
	return G.ch_ready && ch_plies() == 0 && G.ch_human == CH_WHITE && !G.ch_think;
}

static void ch_swap(void)
{
	if (!ch_can_swap())
		return;
	G.ch_human = CH_BLACK;
	G.ch_sel = -1;
	G.ch_hint = 0;
	G.ch_think = 1;
	ch_save();
}

static void ch_take_back(void)
{
	if (G.ch_think)
		return;
	if (ch_side() != G.ch_human)
		ch_undo();		/* you had just won (or drawn) */
	else if (ch_plies() >= 2) {
		ch_undo();
		ch_undo();
	}
	G.ch_sel = -1;
	G.ch_hint = 0;
	G.ch_promo = 0;
	ch_refresh();
	ch_save();
}

static void ch_ask_hint(void)
{
	if (G.ch_think || G.ch_status != CH_PLAYING || ch_side() != G.ch_human)
		return;
	G.ch_hint = 0;
	G.ch_sel = -1;
	G.ch_promo = 0;
	G.ch_think = 1;
	G.ch_hinting = 1;
}

static void ch_open_list(void)
{
	ch_nsan = ch_san_list(ch_san, CH_MAX_PLIES);
	G.ch_list = 1;
	/* the last moves showing */
	G.ch_list_top = (ch_nsan + 1) / 2 - ML_ROWS;
	if (G.ch_list_top < 0)
		G.ch_list_top = 0;
}

static void ch_piece_draw(int x, int y, int p)
{
	int t = CH_TYPE(p);
	gfx_blit(F, SCREEN_STRIDE, SCREEN_H, x, y, piece_bits[t][2], 24, 24, WHITE);
	gfx_blit(F, SCREEN_STRIDE, SCREEN_H, x, y, piece_bits[t][CH_COLOUR(p) ? 1 : 0], 24, 24, BLACK);
}

static void panel_button(int y, const char *label, int code)
{
	int on = G.pressed == code;
	if (on)
		fill(PANEL_X + 1, y, SCREEN_W - PANEL_X - 1, PB_H - 1, BLACK);
	text_centre(PANEL_X + 16, y + 17, FONT_SMALL, label, on ? WHITE : BLACK);
	gfx_fill(F, SCREEN_STRIDE, SCREEN_H, PANEL_X, y + PB_H - 1, SCREEN_W - PANEL_X, 1, BLACK);
}

/* the status lines' area (inverted to flash while thinking) */
#define ST_Y (4 * PB_H + 20)
#define ST_H 40

/* "12.4s 4.8k" for half move i, if timed */
static void ch_timing(int i, char *t)
{
	uint32_t ms = ch_mms[i], n = ch_mnodes[i], kps = ms ? n / ms : n;	/* k per s */
	char *q = put_int(t, (int)(ms / 1000));
	*q++ = '.';
	q = put_int(q, (int)(ms / 100 % 10));
	q = put_str(q, "s");
	if (ms < 100)
		return;		/* too quick to say how fast */
	q = put_str(q, " ");
	if (kps < 10) {
		uint32_t h = n * 10 / ms;	/* tenths of k */
		q = put_int(q, (int)(h / 10));
		*q++ = '.';
		q = put_int(q, (int)(h % 10));
	} else
		q = put_int(q, (int)kps);
	put_str(q, "k/s");
}

static void ch_list_draw(void)
{
	int r, i, nrows = (ch_nsan + 1) / 2, nt = 0;
	uint32_t tms = 0;
	char t[24];
	fill(0, 0, ML_W, SCREEN_H, WHITE);
	gfx_fill(F, SCREEN_STRIDE, SCREEN_H, ML_W, 0, 1, SCREEN_H, BLACK);
	fill(0, 0, ML_W, ML_TOP - 2, BLACK);
	text(6, 12, FONT_BOLD, "Moves", WHITE);
	/* the WikiReader's average time a move */
	for (i = 0; i < ch_nsan; ++i)
		if (ch_mknown[i]) {
			tms += ch_mms[i];
			nt++;
		}
	if (nt) {
		uint32_t av = tms / (uint32_t)nt;
		char *q = put_str(t, "mine ");
		q = put_int(q, (int)(av / 1000));
		*q++ = '.';
		q = put_int(q, (int)(av / 100 % 10));
		put_str(q, "s avg");
		text_right(ML_W - 6, 12, FONT_SMALL, t, WHITE);
	} else
		text_right(ML_W - 6, 12, FONT_SMALL, "tap to close", WHITE);
	if (!ch_nsan)
		text_centre(ML_W / 2, ML_TOP + 30, FONT_SMALL, "No moves yet", BLACK);
	for (r = 0; r < ML_ROWS && G.ch_list_top + r < nrows; ++r) {
		int k = G.ch_list_top + r, base = ML_TOP + r * ML_ROW + 10;
		put_str(put_int(t, k + 1), ".");
		text_right(24, base, FONT_SMALL, t, BLACK);
		text(28, base, FONT_SMALL, ch_san[2 * k], BLACK);
		if (2 * k + 1 < ch_nsan)
			text(76, base, FONT_SMALL, ch_san[2 * k + 1], BLACK);
		/* the time of my move in this row */
		for (i = 2 * k; i <= 2 * k + 1 && i < ch_nsan; ++i)
			if (ch_mknown[i]) {
				ch_timing(i, t);
				text_right(ML_W - 8, base, FONT_SMALL, t, BLACK);
			}
	}
	/* a scroll bar when it does not all fit */
	if (nrows > ML_ROWS) {
		int h = SCREEN_H - ML_TOP, bh = h * ML_ROWS / nrows;
		int by = ML_TOP + (h - bh) * G.ch_list_top / (nrows - ML_ROWS);
		fill(ML_W - 4, by, 3, bh, BLACK);
	}
}

static void ch_promo_draw(void)
{
	int i, c = G.ch_human;
	fill(PR_X - 2, PR_Y - 2, PR_W + 4, PR_H + 4, WHITE);
	rect(PR_X, PR_Y, PR_W, PR_H);
	rect(PR_X + 1, PR_Y + 1, PR_W - 2, PR_H - 2);
	text_centre(PR_X + PR_W / 2, PR_Y + 13, FONT_SMALL, "Promote to", BLACK);
	for (i = 0; i < 4; ++i)
		ch_piece_draw(PR_X + 2 + i * SQ + 1, PR_Y + 17, c | pr_types[i]);
}

static void ch_draw(void)
{
	static const int val[7] = { 0, 1, 3, 3, 5, 9, 0 };
	int sq, i, y, bal = 0;
	ch_move_t last = ch_last();
	char t[16];
	const char *l1 = "", *l2 = "", *l3 = "";
	/* squares, dark ones grey (every other pixel) */
	for (sq = 0; sq < 64; ++sq) {
		int x0 = sq_x(sq), y0 = sq_y(sq), p = ch_piece(sq);
		if (!(((sq >> 3) + (sq & 7)) & 1)) {
			int xx, yy;
			for (yy = y0; yy < y0 + SQ; ++yy)
				for (xx = x0 + (yy & 1); xx < x0 + SQ; xx += 2)
					px(xx, yy, BLACK);
		}
		if (last && (sq == CH_FROM(last) || sq == CH_TO(last))) {
			/* the last move: a frame */
			rect(x0, y0, SQ, SQ);
			if (sq == CH_TO(last))
				rect(x0 + 1, y0 + 1, SQ - 2, SQ - 2);
		}
		if (p) {
			ch_piece_draw(x0 + 1, y0 + 1, p);
			bal += (CH_COLOUR(p) == G.ch_human ? 1 : -1) * val[CH_TYPE(p)];
		}
	}
	if (G.ch_status == CH_MATE || (G.ch_status == CH_PLAYING && ch_in_check())) {
		/* the king in check: a thick frame */
		for (sq = 0; sq < 64; ++sq)
			if (ch_piece(sq) == (ch_side() | CH_K)) {
				rect(sq_x(sq), sq_y(sq), SQ, SQ);
				rect(sq_x(sq) + 1, sq_y(sq) + 1, SQ - 2, SQ - 2);
				rect(sq_x(sq) + 2, sq_y(sq) + 2, SQ - 4, SQ - 4);
			}
	}
	if (G.ch_sel >= 0) {
		int x0 = sq_x(G.ch_sel), y0 = sq_y(G.ch_sel);
		fill(x0, y0, SQ, 3, BLACK);
		fill(x0, y0 + SQ - 3, SQ, 3, BLACK);
		fill(x0, y0, 3, SQ, BLACK);
		fill(x0 + SQ - 3, y0, 3, SQ, BLACK);
		/* where it can go: a dot, or corners on a piece it can take */
		for (i = 0; i < G.ch_nmoves; ++i) {
			int to, cx, cy;
			if (CH_FROM(G.ch_moves[i]) != G.ch_sel)
				continue;
			to = CH_TO(G.ch_moves[i]);
			cx = sq_x(to);
			cy = sq_y(to);
			if (ch_piece(to)) {
				int k;
				for (k = 0; k < 6; ++k) {
					fill(cx, cy + k, 6 - k, 1, BLACK);
					fill(cx + SQ - 6 + k, cy + k, 6 - k, 1, BLACK);
					fill(cx, cy + SQ - 1 - k, 6 - k, 1, BLACK);
					fill(cx + SQ - 6 + k, cy + SQ - 1 - k, 6 - k, 1, BLACK);
				}
			} else {
				disc(cx + SQ / 2, cy + SQ / 2, 5, WHITE);
				disc(cx + SQ / 2, cy + SQ / 2, 3, BLACK);
			}
		}
	}
	if (G.ch_hint) {
		/* the hint: a thick arrow from the piece to its square, black
		 * edged in white so it shows on the grey squares */
		int tx = sq_x(CH_TO(G.ch_hint)), ty = sq_y(CH_TO(G.ch_hint));
		int x0 = sq_x(CH_FROM(G.ch_hint)) + SQ / 2, y0 = sq_y(CH_FROM(G.ch_hint)) + SQ / 2;
		int x1 = tx + SQ / 2, y1 = ty + SQ / 2;
		int dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
		/* about the length (octagonal), to leave both pieces clear */
		int len = (ax > ay ? ax + ay / 2 : ay + ax / 2), ox = dx * 13 / len, oy = dy * 13 / len;
		x0 += ox;
		y0 += oy;
		x1 -= ox;
		y1 -= oy;
		fat_line(x0, y0, x1, y1, 3, WHITE);
		disc(x1, y1, 6, WHITE);
		fat_line(x0, y0, x1, y1, 1, BLACK);
		disc(x1, y1, 4, BLACK);
		/* and the square, framed */
		rect(tx, ty, SQ, SQ);
		rect(tx + 1, ty + 1, SQ - 2, SQ - 2);
	}
	/* the panel */
	gfx_fill(F, SCREEN_STRIDE, SCREEN_H, PANEL_X, 0, 1, SCREEN_H, BLACK);
	panel_button(0, "Menu", 100);
	panel_button(PB_H, "Undo", 102);
	panel_button(2 * PB_H, G.ch_new_armed ? "Sure?" : "New", 101);
	if (ch_can_swap())
		panel_button(3 * PB_H, "Swap", 104);
	else
		panel_button(3 * PB_H, "Hint", 103);
	y = 4 * PB_H + 12;
	text_centre(PANEL_X + 16, y, FONT_SMALL, G.level[GM_CHESS] == 1 ? "Med" :
		    chess_levels[G.level[GM_CHESS]], BLACK);
	switch (G.ch_status) {
	case CH_PLAYING:
		if (G.ch_think) {
			l1 = "Think";
			l2 = "ing...";
		} else if (G.ch_hint) {
			l1 = "Hint:";
			l2 = "see";
			l3 = "arrow";
		} else {
			l1 = "Your";
			l2 = "move";
			if (ch_in_check())
				l3 = "Check!";
		}
		break;
	case CH_MATE:
		l1 = "Mate";
		l2 = ch_side() == G.ch_human ? "I win" : "You";
		l3 = ch_side() == G.ch_human ? "" : "win!";
		break;
	case CH_STALEMATE: l1 = "Stale"; l2 = "mate"; l3 = "Draw"; break;
	case CH_DRAW50:	l1 = "Draw"; l2 = "50"; l3 = "moves"; break;
	case CH_DRAWREP: l1 = "Draw"; l2 = "rep-"; l3 = "eated"; break;
	case CH_DRAWLONG: l1 = "Draw"; l2 = "too"; l3 = "long"; break;
	default: l1 = "Draw"; l2 = "no"; l3 = "mate"; break;
	}
	text_centre(PANEL_X + 16, ST_Y + 10, FONT_SMALL, l1, BLACK);
	text_centre(PANEL_X + 16, ST_Y + 22, FONT_SMALL, l2, BLACK);
	text_centre(PANEL_X + 16, ST_Y + 34, FONT_SMALL, l3, BLACK);
	/* material, in pawns, from your side */
	if (bal) {
		char *q = t;
		if (bal > 0)
			*q++ = '+';
		put_int(q, bal);
	} else
		put_str(t, "=");
	text_centre(PANEL_X + 16, ST_Y + ST_H + 12, FONT_SMALL, t, BLACK);
	/* "Mv 12", dotted: tap for the move list */
	put_int(put_str(t, "Mv "), ch_plies() / 2 + 1);
	{
		int w = font_width(FONT_SMALL, t, strlen(t));
		if (G.pressed == 105)
			fill(PANEL_X + 1, MV_Y, SCREEN_W - PANEL_X - 1, SCREEN_H - MV_Y, BLACK);
		text_centre(PANEL_X + 16, SCREEN_H - 6, FONT_SMALL, t, G.pressed == 105 ? WHITE : BLACK);
		gfx_dotted(F, SCREEN_STRIDE, SCREEN_H, PANEL_X + 16 - w / 2, SCREEN_H - 4, w);
	}
	if (G.ch_list)
		ch_list_draw();
	if (G.ch_promo)
		ch_promo_draw();
	/* the next tick thinks, now "Thinking" is on the screen */
	if (G.ch_think == 1)
		G.ch_think = 2;
}

/* play your move, then the WikiReader's turn */
static int ch_human_move(ch_move_t m)
{
	if (ch_play(m) != 0) {
		G.ch_sel = -1;
		G.ch_hint = 0;
		ch_refresh();
		return GAMES_REDRAW;
	}
	G.ch_sel = -1;
	G.ch_hint = 0;
	ch_refresh();
	if (G.ch_status == CH_PLAYING)
		G.ch_think = 1;		/* drawn first, then the reply */
	else
		ch_save();
	return GAMES_REDRAW;
}

static int ch_touch(int phase, int x, int y)
{
	int sq = sq_at(x, y), i;
	ch_move_t m = 0;
	if (G.ch_list) {
		/* the move list: drag to scroll, tap to close */
		int nrows = (ch_nsan + 1) / 2;
		if (phase == GT_MOVE && x < ML_W) {
			int d = (G.ty0 - y) / ML_ROW, top = G.ch_list_top0 + d;
			if (top > nrows - ML_ROWS)
				top = nrows - ML_ROWS;
			if (top < 0)
				top = 0;
			if (top != G.ch_list_top) {
				G.ch_list_top = top;
				return GAMES_REDRAW;
			}
		} else if (phase == GT_DOWN)
			G.ch_list_top0 = G.ch_list_top;
		else if (phase == GT_UP && !G.moved) {
			G.ch_list = 0;
			return GAMES_REDRAW;
		}
		return 0;
	}
	if (G.ch_think || G.ch_status != CH_PLAYING)
		return 0;
	if (G.ch_promo) {
		/* the choice: a piece, or anywhere else to think again */
		if (phase != GT_UP)
			return 0;
		G.ch_promo = 0;
		if (y >= PR_Y + 16 && y < PR_Y + PR_H && x >= PR_X + 2 && x < PR_X + 2 + 4 * SQ) {
			m = CH_MOVE(G.ch_pf, G.ch_pt, pr_types[(x - PR_X - 2) / SQ]);
			return ch_human_move(m);
		}
		G.ch_sel = -1;
		return GAMES_REDRAW;
	}
	if (phase == GT_DOWN) {
		G.ch_down_sq = sq;
		if (own(sq)) {
			G.ch_sel_new = G.ch_sel != sq;
			G.ch_sel = sq;
			return GAMES_REDRAW;
		}
		return 0;
	}
	if (phase != GT_UP || sq < 0)
		return 0;
	if (G.ch_sel < 0 || sq == G.ch_sel) {
		/* a second tap on the selected piece puts it down */
		if (sq == G.ch_sel && sq == G.ch_down_sq && !G.ch_sel_new) {
			G.ch_sel = -1;
			G.ch_hint = 0;
		}
		return GAMES_REDRAW;
	}
	/* a move; a pawn reaching the end asks what it becomes */
	for (i = 0; i < G.ch_nmoves; ++i)
		if (CH_FROM(G.ch_moves[i]) == G.ch_sel && CH_TO(G.ch_moves[i]) == sq &&
		    (!CH_PROMO(G.ch_moves[i]) || CH_PROMO(G.ch_moves[i]) == CH_Q))
			m = G.ch_moves[i];
	if (m && CH_PROMO(m)) {
		G.ch_promo = 1;
		G.ch_pf = CH_FROM(m);
		G.ch_pt = CH_TO(m);
		return GAMES_REDRAW;
	}
	if (!m) {
		G.ch_sel = own(sq) ? sq : -1;
		if (G.ch_sel < 0)
			G.ch_hint = 0;
		return GAMES_REDRAW;
	}
	return ch_human_move(m);
}

/* while thinking: the status lines flash (inverted twice a second),
 * drawn straight to the LCD over the last frame; and the watchdog */
static uint32_t flash_ms;
static void ch_poll(void)
{
	uint32_t now = plat_ms();
	plat_keepalive();
	if (F && now - flash_ms >= 450) {
		flash_ms = now;
		gfx_fill(F, SCREEN_STRIDE, SCREEN_H, PANEL_X + 2, ST_Y, SCREEN_W - PANEL_X - 3, ST_H, INVERT);
		plat_present(F);
	}
}

static int ch_tick(void)
{
	int lv = G.level[GM_CHESS];
	ch_move_t m;
	uint32_t t0;
	if (G.ch_think != 2)
		return 0;
	flash_ms = t0 = plat_ms();
	if (G.ch_hinting && lv < 1)
		lv = 1;		/* hints at least as good as Medium */
	ch_set_noise(rnd(), G.ch_hinting ? 0 : ch_lv[lv].noise);
	m = ch_think(ch_lv[lv].depth, ch_lv[lv].nodes, ch_lv[lv].ms, plat_ms, ch_poll,
		     &G.ch_score, &G.ch_depth, &G.ch_nodes);
	G.ch_think = 0;
	if (G.ch_hinting) {
		/* show it: the piece selected, its square inverted */
		G.ch_hinting = 0;
		G.ch_hints++;
		G.ch_hint = m;
		G.ch_sel = m ? CH_FROM(m) : -1;
		ch_set_noise(rnd(), ch_lv[G.level[GM_CHESS]].noise);
		return GAMES_REDRAW;
	}
	if (m) {
		int i = ch_plies();
		if (i < CH_MAX_PLIES) {
			ch_mms[i] = plat_ms() - t0;
			ch_mnodes[i] = G.ch_nodes;
			ch_mknown[i] = 1;
		}
		ch_play(m);
	}
	ch_refresh();
	ch_save();
	return GAMES_REDRAW;
}

/* ------------------------------------------------------------------ */
/* Reversi: you play Black (first), the WikiReader White.  The board and
 * panel are laid out as for chess */

#define RV_HUMAN RV_BLACK

/* per level: depth, nodes, time, play to the end with this many empty
 * squares, evaluation noise.  About 2,000 positions a second on the
 * WikiReader (each counts both sides' moves) */
static const struct { int depth; uint32_t nodes, ms; int exact, noise; } rv_lv[3] = {
	{ 2, 2000, 1500, 0, 30 },
	{ 64, 6000, 4000, 6, 8 },
	{ 64, 20000, 10000, 8, 2 },
};

static void rv_refresh(void)
{
	G.rv_nleg = rv_side() == RV_HUMAN ? rv_legal(G.rv_leg) : 0;
}

static void rv_start(void)
{
	rv_new();
	G.rv_ready = 1;
	G.rv_think = 0;
	G.rv_note = 0;
	G.ch_new_armed = 0;
	rv_set_noise(rnd(), rv_lv[G.level[GM_REVERSI]].noise);
	rv_refresh();
}

static int rv_in_game(void)
{
	return G.rv_ready && !rv_over() && rv_moves() > 0;
}

/* after a move: whose turn, passing for whoever cannot move */
static void rv_next(void)
{
	uint8_t m[64];
	G.rv_think = 0;
	while (!rv_over() && !rv_legal(m)) {
		G.rv_note = rv_side() == RV_HUMAN ? 1 : 2;
		rv_play(RV_PASS);
	}
	if (!rv_over() && rv_side() != RV_HUMAN)
		G.rv_think = 1;		/* drawn first, then the reply */
	rv_refresh();
}

/* back to your turn before your last move (the WikiReader's replies and
 * any passes go too) */
static void rv_take_back(void)
{
	int undone = 0;
	if (G.rv_think)
		return;
	while (rv_moves() > 0) {
		int mover = 3 - rv_side(), last = rv_last();
		rv_undo();
		if (mover == RV_HUMAN && last != RV_PASS)
			undone = 1;
		if (undone && rv_side() == RV_HUMAN)
			break;
	}
	G.rv_note = 0;
	rv_refresh();
}

static void rv_disc(int cx, int cy, int c, int r)
{
	disc(cx, cy, r + 1, WHITE);
	disc(cx, cy, r, BLACK);
	if (c == RV_WHITE)
		disc(cx, cy, r - 2, WHITE);
}

static void rv_draw(void)
{
	int sq, i, y, nb = rv_count(RV_BLACK), nw = rv_count(RV_WHITE), last = rv_last();
	const char *l1 = "", *l2 = "", *l3 = "";
	char t[16];
	/* the grid */
	for (i = 0; i <= 8; ++i) {
		gfx_fill(F, SCREEN_STRIDE, SCREEN_H, i * SQ - (i == 8), 0, 1, 8 * SQ, BLACK);
		gfx_fill(F, SCREEN_STRIDE, SCREEN_H, 0, i * SQ - (i == 8), 8 * SQ, 1, BLACK);
	}
	/* the four marks of a real board */
	disc(2 * SQ, 2 * SQ, 2, BLACK);
	disc(6 * SQ, 2 * SQ, 2, BLACK);
	disc(2 * SQ, 6 * SQ, 2, BLACK);
	disc(6 * SQ, 6 * SQ, 2, BLACK);
	for (sq = 0; sq < 64; ++sq) {
		int x = (sq & 7) * SQ, yy = (sq >> 3) * SQ, c = rv_at(sq);
		if (c)
			rv_disc(x + SQ / 2, yy + SQ / 2, c, 10);
		if (sq == last) {
			/* the last move: a small mark in its disc */
			fill(x + SQ / 2 - 2, yy + SQ / 2 - 2, 5, 5, c == RV_WHITE ? BLACK : WHITE);
		}
	}
	/* where you can play */
	if (!G.rv_think)
		for (i = 0; i < G.rv_nleg; ++i) {
			int q = G.rv_leg[i];
			disc((q & 7) * SQ + SQ / 2, (q >> 3) * SQ + SQ / 2, 3, BLACK);
		}
	/* the panel */
	gfx_fill(F, SCREEN_STRIDE, SCREEN_H, PANEL_X, 0, 1, SCREEN_H, BLACK);
	panel_button(0, "Menu", 100);
	panel_button(PB_H, "Undo", 102);
	panel_button(2 * PB_H, G.ch_new_armed ? "Sure?" : "New", 101);
	y = 3 * PB_H + 12;
	text_centre(PANEL_X + 16, y, FONT_SMALL, G.level[GM_REVERSI] == 1 ? "Med" :
		    chess_levels[G.level[GM_REVERSI]], BLACK);
	if (rv_over()) {
		l1 = nb > nw ? "You" : nb < nw ? "I" : "Draw";
		l2 = nb != nw ? "win!" : "";
	} else if (G.rv_think) {
		l1 = "Think";
		l2 = "ing...";
		if (G.rv_note == 1)
			l3 = "U pass";
	} else {
		l1 = "Your";
		l2 = "move";
		if (G.rv_note == 2)
			l3 = "I pass";
	}
	text_centre(PANEL_X + 16, ST_Y + 10, FONT_SMALL, l1, BLACK);
	text_centre(PANEL_X + 16, ST_Y + 22, FONT_SMALL, l2, BLACK);
	text_centre(PANEL_X + 16, ST_Y + 34, FONT_SMALL, l3, BLACK);
	/* the counts: black (you) and white */
	rv_disc(PANEL_X + 8, ST_Y + ST_H + 12, RV_BLACK, 5);
	put_int(t, nb);
	text(PANEL_X + 16, ST_Y + ST_H + 16, FONT_SMALL, t, BLACK);
	rv_disc(PANEL_X + 8, ST_Y + ST_H + 28, RV_WHITE, 5);
	put_int(t, nw);
	text(PANEL_X + 16, ST_Y + ST_H + 32, FONT_SMALL, t, BLACK);
	if (G.rv_think == 1)
		G.rv_think = 2;
}

static int rv_touch(int phase, int x, int y)
{
	int sq, i;
	if (phase != GT_UP || G.rv_think || rv_over() || rv_side() != RV_HUMAN)
		return 0;
	if (x >= 8 * SQ || y >= 8 * SQ || G.moved)
		return 0;
	sq = (y / SQ) * 8 + x / SQ;
	for (i = 0; i < G.rv_nleg; ++i)
		if (G.rv_leg[i] == sq) {
			G.rv_note = 0;
			rv_play(sq);
			rv_next();
			return GAMES_REDRAW;
		}
	return 0;
}

static int rv_tick(void)
{
	int lv = G.level[GM_REVERSI], sq;
	if (G.rv_think != 2)
		return 0;
	flash_ms = plat_ms();
	rv_set_noise(rnd(), rv_lv[lv].noise);
	sq = rv_think(rv_lv[lv].depth, rv_lv[lv].nodes, rv_lv[lv].ms, rv_lv[lv].exact,
		      plat_ms, ch_poll, NULL, NULL, NULL);
	if (G.rv_note == 1)
		G.rv_note = 0;
	rv_play(sq);
	rv_next();
	return GAMES_REDRAW;
}

/* ------------------------------------------------------------------ */
/* Patience (Klondike).  Cards 32 x 42: seven columns on a 34 px pitch
 * fill the width.  Tap a card to pick it up (with the cards on it), tap
 * where it goes; tap it again to send it to its best place */

#define PC_W   32
#define PC_H   42
#define PC_TOP 2
#define PC_TAB 48		/* the columns start */
#define PC_BAR 193		/* the bar: Undo, moves and time, Draw 1/3 */
#define PC_X(i) (2 + (i) * 34)
#define PF_X(i) (104 + (i) * 34)	/* foundations */
#define PW_X   36		/* the waste */
#define PW_FAN 12

/* suits, 9 x 9: spade and club solid, heart and diamond outlined (the
 * red suits, on a screen without red) */
static const char *const suit_art[4][9] = {
	{ "....#....", "...###...", "..#####..", ".#######.", "#########", "#########", ".##.#.##.", "....#....", "...###..." },
	{ ".##...##.", "#..#.#..#", "#...#...#", "#.......#", "#.......#", ".#.....#.", "..#...#..", "...#.#...", "....#...." },
	{ "...###...", "..#####..", "..#####..", "...###...", ".##.#.##.", "#########", ".##.#.##.", "....#....", "...###..." },
	{ "....#....", "...#.#...", "..#...#..", ".#.....#.", "#.......#", ".#.....#.", "..#...#..", "...#.#...", "....#...." },
};
static const char *const rank_name[14] = { "", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };

static void pc_suit(int x, int y, int s, int scale)
{
	int r, k;
	for (r = 0; r < 9; ++r)
		for (k = 0; k < 9; ++k)
			if (suit_art[s][r][k] == '#')
				fill(x + k * scale, y + r * scale, scale, scale, BLACK);
}

static void pc_outline(int x, int y)
{
	fill(x + 2, y, PC_W - 4, 1, BLACK);
	fill(x + 2, y + PC_H - 1, PC_W - 4, 1, BLACK);
	fill(x, y + 2, 1, PC_H - 4, BLACK);
	fill(x + PC_W - 1, y + 2, 1, PC_H - 4, BLACK);
	px(x + 1, y + 1, BLACK);
	px(x + PC_W - 2, y + 1, BLACK);
	px(x + 1, y + PC_H - 2, BLACK);
	px(x + PC_W - 2, y + PC_H - 2, BLACK);
}

static void pc_back(int x, int y)
{
	int i, j;
	fill(x + 1, y + 1, PC_W - 2, PC_H - 2, WHITE);
	for (j = 2; j < PC_H - 2; ++j)
		for (i = 2; i < PC_W - 2; ++i)
			if (((i + j) & 3) == 0)
				px(x + i, y + j, BLACK);	/* diagonal hatching */
	pc_outline(x, y);
}

/* a card: full shows the big suit; stacked puts the suit under the rank
 * (for the waste's sideways fan) */
static void pc_face(int x, int y, int c, int full, int stacked)
{
	int s = PT_SUIT(c);
	fill(x + 1, y + 1, PC_W - 2, PC_H - 2, WHITE);
	pc_outline(x, y);
	text(x + 3, y + 11, FONT_BOLD, rank_name[PT_RANK(c)], BLACK);
	if (stacked)
		pc_suit(x + 3, y + 14, s, 1);
	else
		pc_suit(x + PC_W - 12, y + 3, s, 1);
	if (full)
		pc_suit(x + (PC_W - 18) / 2, y + 18, s, 2);
}

static void pc_space(int x, int y)
{
	int i;
	for (i = 2; i < PC_W - 2; i += 2) {
		px(x + i, y, BLACK);
		px(x + i, y + PC_H - 1, BLACK);
	}
	for (i = 2; i < PC_H - 2; i += 2) {
		px(x, y + i, BLACK);
		px(x + PC_W - 1, y + i, BLACK);
	}
}

/* where each card of column col sits: face down cards 5 px apart, face
 * up 13, closer when the column would run into the bar */
static int pc_layout(int col, int *ys)
{
	int p = PT_TAB + col, n = pt_count(p), d = pt_down(p), up = n - d, i, y = PC_TAB;
	int avail = PC_BAR - 2 - PC_TAB, ds = 5, us = 13;
	if (up > 1) {
		us = (avail - PC_H - d * ds) / (up - 1);
		if (us < 8) {
			ds = 2;
			us = (avail - PC_H - d * ds) / (up - 1);
		}
		if (us > 13)
			us = 13;
		if (us < 6)
			us = 6;
	}
	for (i = 0; i < n; ++i) {
		ys[i] = y;
		y += i < d ? ds : us;
	}
	return n;
}

static void pt_start(void)
{
	pt_deal(rnd() | 1, G.level[GM_PATIENCE]);
	G.pt_ready = 1;
	G.pt_sel = -1;
	G.pt_armed = 0;
	G.pt_t0 = plat_ms();
	G.pt_tend = 0;
}

static int pt_in_game(void)
{
	return G.pt_ready && !pt_won() && pt_moves() > 0;
}

static char *pt_time(char *t, uint32_t ms)
{
	uint32_t sec = ms / 1000;
	char *q = put_int(t, (int)(sec / 60));
	*q++ = ':';
	*q++ = (char)('0' + sec % 60 / 10);
	*q++ = (char)('0' + sec % 10);
	*q = 0;
	return q;
}

static void pt_draw(void)
{
	int i, k, ys[52], n;
	char t[48], *q;
	uint32_t now = G.pt_tend ? G.pt_tend : plat_ms();
	/* the stock, with how many are left */
	n = pt_count(PT_STOCK);
	if (n) {
		pc_back(2, PC_TOP);
		put_int(t, n);
		fill(8, PC_TOP + 25, 20, 12, WHITE);
		gfx_rect(F, SCREEN_STRIDE, SCREEN_H, 8, PC_TOP + 25, 20, 12, BLACK);
		text_centre(18, PC_TOP + 35, FONT_SMALL, t, BLACK);
	} else {
		pc_space(2, PC_TOP);
		if (pt_count(PT_WASTE)) {
			/* tap to turn the waste back over: a ring */
			disc(18, PC_TOP + PC_H / 2, 8, BLACK);
			disc(18, PC_TOP + PC_H / 2, 6, WHITE);
		}
	}
	/* the waste: the top three (or one) fanned */
	n = pt_count(PT_WASTE);
	{
		int show = n < (pt_draw3() ? 3 : 1) ? n : (pt_draw3() ? 3 : 1);
		for (k = 0; k < show; ++k) {
			int c = pt_card(PT_WASTE, n - show + k), last = k == show - 1;
			pc_face(PW_X + k * PW_FAN, PC_TOP, c, last, !last);
		}
		if (G.pt_sel == PT_WASTE && n)
			fill(PW_X + (show - 1) * PW_FAN + 1, PC_TOP + 1, PC_W - 2, PC_H - 2, INVERT);
	}
	/* the foundations */
	for (i = 0; i < 4; ++i) {
		int p = PT_FOUND + i;
		n = pt_count(p);
		if (n) {
			pc_face(PF_X(i), PC_TOP, pt_card(p, n - 1), 1, 0);
			if (G.pt_sel == p)
				fill(PF_X(i) + 1, PC_TOP + 1, PC_W - 2, PC_H - 2, INVERT);
		} else
			pc_space(PF_X(i), PC_TOP);
	}
	/* the columns */
	for (i = 0; i < 7; ++i) {
		int p = PT_TAB + i, d = pt_down(p);
		n = pc_layout(i, ys);
		if (!n)
			pc_space(PC_X(i), PC_TAB);
		for (k = 0; k < n; ++k) {
			if (k < d)
				pc_back(PC_X(i), ys[k]);
			else
				pc_face(PC_X(i), ys[k], pt_card(p, k), k == n - 1, 0);
		}
		if (G.pt_sel == p && G.pt_sel_i < n)
			fill(PC_X(i) + 1, ys[G.pt_sel_i] + 1, PC_W - 2, ys[n - 1] + PC_H - 2 - ys[G.pt_sel_i], INVERT);
	}
	/* the bar */
	gfx_fill(F, SCREEN_STRIDE, SCREEN_H, 0, PC_BAR, SCREEN_W, 1, BLACK);
	if (G.pressed == 106)
		fill(2, PC_BAR + 2, 38, 13, BLACK);
	rect(2, PC_BAR + 2, 38, 13);
	text_centre(21, SCREEN_H - 3, FONT_SMALL, "Undo", G.pressed == 106 ? WHITE : BLACK);
	if (G.pressed == 107)
		fill(196, PC_BAR + 2, 42, 13, BLACK);
	rect(196, PC_BAR + 2, 42, 13);
	text_centre(217, SCREEN_H - 3, FONT_SMALL, pt_draw3() ? "Draw 3" : "Draw 1",
		    G.pressed == 107 ? WHITE : BLACK);
	if (G.pt_armed)
		put_str(t, "RANDOM again: new deal");
	else {
		q = put_str(t, "Moves ");
		q = put_int(q, pt_moves());
		q = put_str(q, "   ");
		pt_time(q, now - G.pt_t0);
	}
	text_centre(118, SCREEN_H - 3, FONT_SMALL, t, BLACK);
	if (pt_won()) {
		fill(36, 70, 168, 52, WHITE);
		rect(36, 70, 168, 52);
		rect(37, 71, 166, 50);
		text_centre(120, 90, FONT_TITLE, "You won!", BLACK);
		q = put_int(t, pt_moves());
		q = put_str(q, " moves, ");
		pt_time(q, now - G.pt_t0);
		text_centre(120, 104, FONT_SMALL, t, BLACK);
		text_centre(120, 116, FONT_SMALL, "RANDOM for a new deal", BLACK);
	}
}

/* the pile and card under (x, y): returns the pile or -1; *ci the card
 * (-1 for an empty column) */
static int pt_at(int x, int y, int *ci)
{
	int i, ys[52], n;
	*ci = -1;
	if (y >= PC_TOP && y < PC_TOP + PC_H) {
		if (x >= 2 && x < 2 + PC_W)
			return PT_STOCK;
		n = pt_count(PT_WASTE);
		if (n) {
			int show = n < (pt_draw3() ? 3 : 1) ? n : (pt_draw3() ? 3 : 1);
			int wx = PW_X + (show - 1) * PW_FAN;
			if (x >= PW_X && x < wx + PC_W) {
				*ci = n - 1;
				return PT_WASTE;
			}
		}
		for (i = 0; i < 4; ++i)
			if (x >= PF_X(i) && x < PF_X(i) + PC_W) {
				*ci = pt_count(PT_FOUND + i) - 1;
				return PT_FOUND + i;
			}
		return -1;
	}
	if (y < PC_TAB - 3 || y >= PC_BAR)
		return -1;
	i = (x - 2) / 34;
	if (i < 0 || i > 6)
		return -1;
	n = pc_layout(i, ys);
	while (n > 0 && ys[n - 1] > y)
		n--;
	*ci = n ? n - 1 : -1;
	return PT_TAB + i;
}

static void pt_after(void)
{
	G.pt_sel = -1;
	pt_finish();
	if (pt_won() && !G.pt_tend)
		G.pt_tend = plat_ms();
}

static int pt_touch(int phase, int x, int y)
{
	int pile, ci;
	if (phase != GT_UP || G.moved || pt_won())
		return 0;
	G.pt_armed = 0;
	pile = pt_at(x, y, &ci);
	if (pile < 0) {
		G.pt_sel = -1;
		return GAMES_REDRAW;
	}
	if (pile == PT_STOCK) {
		G.pt_sel = -1;
		pt_turn();
		pt_after();
		return GAMES_REDRAW;
	}
	if (G.pt_sel >= 0) {
		/* the same card again: its best place */
		if (pile == G.pt_sel && (ci == G.pt_sel_i || pile < PT_TAB)) {
			int to = pt_best(G.pt_sel, G.pt_sel_i);
			if (to >= 0)
				pt_move(G.pt_sel, G.pt_sel_i, to);
			pt_after();
			return GAMES_REDRAW;
		}
		if (pt_move(G.pt_sel, G.pt_sel_i, pile) == 0) {
			pt_after();
			return GAMES_REDRAW;
		}
	}
	/* pick up a face up card (and those on it) */
	if (ci >= 0 && ci >= pt_down(pile)) {
		G.pt_sel = pile;
		G.pt_sel_i = ci;
	} else
		G.pt_sel = -1;
	return GAMES_REDRAW;
}

/* ------------------------------------------------------------------ */
/* the picker */

#define MB_W   45
#define MB_H   21
#define MB_X(i) (99 + (i) * (MB_W + 2))
#define MB_ROW 37
#define MB_Y(g) (20 + (g) * MB_ROW)
#define NGAMES 5

/* buttons in game g's row (Patience has two: draw 1, draw 3) */
static int menu_nb(int g)
{
	return g == 4 ? 2 : 3;
}

static int menu_button(int x, int y)
{
	int g, i;
	for (g = 0; g < NGAMES; ++g)
		for (i = 0; i < menu_nb(g); ++i)
			if (x >= MB_X(i) && x < MB_X(i) + MB_W && y >= MB_Y(g) && y < MB_Y(g) + MB_H)
				return g * 3 + i;
	return -1;
}

static void menu_draw(void)
{
	static const char *const names[NGAMES] = { "Untangle", "Net", "Chess", "Reversi", "Patience" };
	static const char *const help[NGAMES] = {
		"Drag the dots until no lines cross",
		"Turn tiles to join them all to the middle",
		"You play White against the WikiReader",
		"You play Black (first) against the WikiReader",
		"Klondike: turn one or three from the stock" };
	int g, i;
	bar("Back", "Games", NULL);
	for (g = 0; g < NGAMES; ++g) {
		const char *h = help[g];
		int y0 = MB_Y(g);
		if ((g == 2 && ch_in_game()) || (g == 3 && rv_in_game()) || (g == 4 && pt_in_game()))
			h = "A game is on: tap a button to carry on";
		text(6, y0 + 17, FONT_TITLE, names[g], BLACK);
		text(6, y0 + 32, FONT_SMALL, h, BLACK);
		for (i = 0; i < menu_nb(g); ++i) {
			char t[16], *p;
			int on = G.pressed == g * 3 + i;
			if (g == 0) {
				p = put_int(t, ut_sizes[i]);
				put_str(p, " dots");
			} else if (g == 1) {
				p = put_int(t, net_sizes[i]);
				p = put_str(p, "\xc3\x97");
				put_int(p, net_sizes[i]);
			} else if (g == 4)
				put_str(t, i ? "Draw 3" : "Draw 1");
			else
				put_str(t, chess_levels[i]);
			if (on)
				fill(MB_X(i), y0, MB_W, MB_H, BLACK);
			rect(MB_X(i), y0, MB_W, MB_H);
			if (G.level[g + 1] == i && !on)
				rect(MB_X(i) + 1, y0 + 1, MB_W - 2, MB_H - 2);
			text_centre(MB_X(i) + MB_W / 2, y0 + 15, FONT_SMALL, t, on ? WHITE : BLACK);
		}
		if (g)
			gfx_dotted(F, SCREEN_STRIDE, SCREEN_H, 0, y0 - 2, SCREEN_W);
	}
}

static void start(int game, int level)
{
	G.game = game;
	if (level >= 0)
		G.level[game] = level;
	G.mode = game;
	G.won = 0;
	G.moves = 0;
	G.cell = -1;
	G.drag = -1;
	G.playing = 1;
	if (game == GM_NET)
		net_new();
	else if (game == GM_UNTANGLE)
		ut_new();
	else if (game == GM_PATIENCE) {
		if (!pt_in_game())
			pt_start();
		else
			pt_set_draw3(G.level[GM_PATIENCE]);
		G.pt_sel = -1;
	} else if (game == GM_REVERSI) {
		if (!rv_in_game())
			rv_start();
		else
			rv_set_noise(rnd(), rv_lv[G.level[GM_REVERSI]].noise);
	} else if (!ch_in_game())
		ch_start();
	else {
		ch_set_noise(rnd(), ch_lv[G.level[GM_CHESS]].noise);	/* level changed */
		ch_save();
	}
}

/* ------------------------------------------------------------------ */
/* the interface */

void games_open(uint32_t seed)
{
	G.rng ^= seed | 1;
	rnd();
	G.down = 0;
	G.pressed = -1;
	G.ch_new_armed = 0;
	if (!G.game) {
		G.game = GM_UNTANGLE;
		G.level[GM_UNTANGLE] = 1;
		G.level[GM_CHESS] = 1;
		G.level[GM_REVERSI] = 1;
		G.ch_sel = -1;
		G.ch_human = CH_WHITE;
	}
	if (!G.ch_loaded) {
		ch_load();
		if (ch_in_game())
			G.game = GM_CHESS;	/* switched on with a game going */
	}
	if (G.ch_think == 2)
		G.ch_think = 1;		/* show the board before thinking */
	/* back into an unfinished puzzle or a game of chess; otherwise
	 * the list */
	if (G.rv_think == 2)
		G.rv_think = 1;
	if (G.game == GM_CHESS)
		G.mode = G.ch_ready ? GM_CHESS : GM_MENU;
	else if (G.game == GM_REVERSI)
		G.mode = G.rv_ready ? GM_REVERSI : GM_MENU;
	else if (G.game == GM_PATIENCE)
		G.mode = G.pt_ready ? GM_PATIENCE : GM_MENU;
	else
		G.mode = G.playing && !G.won ? G.game : GM_MENU;
}

void games_draw(uint8_t *fb)
{
	F = fb;
	memset(fb, 0, SCREEN_H * SCREEN_STRIDE);
	if (G.mode == GM_UNTANGLE)
		ut_draw();
	else if (G.mode == GM_NET)
		net_draw();
	else if (G.mode == GM_CHESS)
		ch_draw();
	else if (G.mode == GM_REVERSI)
		rv_draw();
	else if (G.mode == GM_PATIENCE)
		pt_draw();
	else
		menu_draw();
}

/* the button under (x, y): 0-8 the list's, 100 back, 101 new, 102 undo,
 * 103 hint, 104 swap, 105 the move list */
static int hit(int x, int y)
{
	if (G.mode == GM_MENU)
		return y < GBAR && x < BAR_LEFT_W ? 100 : menu_button(x, y);
	if (G.mode == GM_CHESS) {
		if (x < PANEL_X || G.ch_list)
			return -1;	/* the board, or the move list (its own taps) */
		return y < PB_H ? 100 : y < 2 * PB_H ? 102 : y < 3 * PB_H ? 101 :
		       y < 4 * PB_H ? (ch_can_swap() ? 104 : 103) : y >= MV_Y ? 105 : -1;
	}
	if (G.mode == GM_PATIENCE) {
		if (y < PC_BAR)
			return -1;
		return x < 42 ? 106 : x >= 194 ? 107 : -1;
	}
	if (G.mode == GM_REVERSI) {
		if (x < PANEL_X)
			return -1;
		return y < PB_H ? 100 : y < 2 * PB_H ? 102 : y < 3 * PB_H ? 101 : -1;
	}
	if (y < GBAR && x < BAR_LEFT_W)
		return 100;
	if (y < GBAR && x >= BAR_RIGHT_X)
		return 101;
	return -1;
}

int games_touch(int phase, int x, int y, uint32_t ms)
{
	if (phase == GT_DOWN) {
		G.down = 1;
		G.moved = 0;
		G.held = 0;
		G.tx0 = x;
		G.ty0 = y;
		G.down_ms = ms;
		G.pressed = hit(x, y);
		if (G.pressed != 101 && G.ch_new_armed) {
			G.ch_new_armed = 0;
			if (G.pressed < 0 && G.mode == GM_CHESS) {
				ch_touch(phase, x, y);
				return GAMES_REDRAW;
			}
		}
		if (G.pressed >= 0 || G.mode == GM_MENU)
			return GAMES_REDRAW;
	} else {
		if (!G.down)
			return 0;
		if (x - G.tx0 > 6 || G.tx0 - x > 6 || y - G.ty0 > 6 || G.ty0 - y > 6)
			G.moved = 1;
		if (G.pressed >= 0) {
			/* a button: acts if the finger is still on it */
			int on = hit(x, y) == G.pressed;
			if (phase == GT_UP) {
				int p = G.pressed;
				G.pressed = -1;
				G.down = 0;
				if (!on)
					return GAMES_REDRAW;
				if (p == 100) {
					if (G.mode == GM_MENU)
						return GAMES_LEAVE;
					G.mode = GM_MENU;
				} else if (p == 106) {
					pt_undo();
					G.pt_sel = -1;
					G.pt_armed = 0;
				} else if (p == 107) {
					pt_set_draw3(!pt_draw3());
					G.level[GM_PATIENCE] = pt_draw3();
					G.pt_armed = 0;
				} else if (p == 101 && G.mode == GM_REVERSI) {
					if (rv_in_game() && !G.ch_new_armed)
						G.ch_new_armed = 1;	/* tap again to be sure */
					else if (!G.rv_think)
						rv_start();
				} else if (p == 102 && G.mode == GM_REVERSI) {
					rv_take_back();
				} else if (p == 101) {
					if (G.mode != GM_CHESS)
						start(G.game, -1);
					else if (ch_in_game() && !G.ch_new_armed)
						G.ch_new_armed = 1;	/* tap again to be sure */
					else if (!G.ch_think)
						ch_start();
				} else if (p == 102) {
					ch_take_back();
				} else if (p == 103) {
					ch_ask_hint();
				} else if (p == 104) {
					ch_swap();
				} else if (p == 105) {
					ch_open_list();
				} else {
					start(p / 3 + 1, p % 3);
				}
				return GAMES_REDRAW;
			}
			if (!on) {
				G.pressed = -1;
				return GAMES_REDRAW;
			}
			return 0;
		}
		if (phase == GT_UP)
			G.down = 0;
	}
	if (G.pressed >= 0)
		return 0;
	if (G.mode == GM_UNTANGLE)
		return ut_touch(phase, x, y);
	if (G.mode == GM_NET)
		return net_touch(phase, x, y);
	if (G.mode == GM_CHESS)
		return ch_touch(phase, x, y);
	if (G.mode == GM_REVERSI)
		return rv_touch(phase, x, y);
	if (G.mode == GM_PATIENCE)
		return pt_touch(phase, x, y);
	return 0;
}

int games_button(int code)
{
	G.down = 0;
	G.pressed = -1;
	G.drag = -1;
	G.cell = -1;
	G.ch_new_armed = 0;
	if (code != BTN_RANDOM)
		G.pt_armed = 0;
	switch (code) {
	case BTN_SEARCH:
		return GAMES_LEAVE;
	case BTN_HISTORY:
		if (G.mode == GM_CHESS && G.ch_list) {
			G.ch_list = 0;	/* the move list closes first */
			return GAMES_REDRAW;
		}
		if (G.mode == GM_MENU)
			return GAMES_LEAVE;
		G.mode = GM_MENU;
		return GAMES_REDRAW;
	case BTN_RANDOM:
		/* chess: a new game only once this one is over (a stray
		 * press must not lose it) */
		if (G.game == GM_CHESS && (ch_in_game() || G.ch_think))
			return G.mode == GM_MENU ? (G.mode = GM_CHESS, GAMES_REDRAW) : 0;
		if (G.game == GM_CHESS) {
			G.mode = GM_CHESS;
			ch_start();
			return GAMES_REDRAW;
		}
		if (G.game == GM_PATIENCE) {
			/* a new deal: at once if nothing is lost, else press twice */
			if (G.mode == GM_MENU && pt_in_game()) {
				G.mode = GM_PATIENCE;
				return GAMES_REDRAW;
			}
			G.mode = GM_PATIENCE;
			if (pt_in_game() && !G.pt_armed) {
				G.pt_armed = 1;
				return GAMES_REDRAW;
			}
			pt_start();
			return GAMES_REDRAW;
		}
		if (G.game == GM_REVERSI) {
			if (rv_in_game() || G.rv_think)
				return G.mode == GM_MENU ? (G.mode = GM_REVERSI, GAMES_REDRAW) : 0;
			G.mode = GM_REVERSI;
			rv_start();
			return GAMES_REDRAW;
		}
		start(G.game, -1);
		return GAMES_REDRAW;
	}
	return 0;
}

int games_tick(uint32_t ms)
{
	/* Net: a tile held still locks (or unlocks) */
	if (G.mode == GM_NET && G.down && !G.held && !G.moved && G.cell >= 0 &&
	    ms - G.down_ms >= HOLD_MS) {
		G.held = 1;
		G.lock[G.cell] ^= 1;
		return GAMES_REDRAW;
	}
	if (G.mode == GM_CHESS)
		return ch_tick();
	if (G.mode == GM_REVERSI)
		return rv_tick();
	return 0;
}

int games_awake(void)
{
	return (G.mode == GM_NET && G.down && !G.held && G.cell >= 0) ||
	       (G.mode == GM_CHESS && G.ch_think) || (G.mode == GM_REVERSI && G.rv_think);
}

void games_describe(char *out, int cap)
{
	int i, nl = 0;
	if (G.mode == GM_UNTANGLE)
		snprintf(out, (size_t)cap, "untangle n=%d lines=%d crossings=%d moves=%d%s",
			 G.n, G.ne, G.cross, G.moves, G.won ? " won" : "");
	else if (G.mode == GM_NET) {
		for (i = 0; i < G.w * G.h; ++i)
			nl += G.lock[i];
		snprintf(out, (size_t)cap, "net %dx%d lit=%d/%d moves=%d locked=%d%s",
			 G.w, G.h, G.live, G.w * G.h, G.moves, nl, G.won ? " won" : "");
	} else if (G.mode == GM_CHESS)
		snprintf(out, (size_t)cap, "chess level=%d plies=%d status=%d sel=%d think=%d "
			 "depth=%d nodes=%u score=%d%s%s hints=%d%s", G.level[GM_CHESS], ch_plies(),
			 G.ch_status, G.ch_sel, G.ch_think, G.ch_depth, (unsigned)G.ch_nodes, G.ch_score,
			 G.ch_new_armed ? " armed" : "", G.ch_human == CH_BLACK ? " black" : "",
			 G.ch_hints, G.ch_hint ? " hint" : G.ch_list ? " list" : "");
	else if (G.mode == GM_REVERSI)
		snprintf(out, (size_t)cap, "reversi level=%d moves=%d black=%d white=%d think=%d%s%s",
			 G.level[GM_REVERSI], rv_moves(), rv_count(RV_BLACK), rv_count(RV_WHITE),
			 G.rv_think, rv_over() ? " over" : "", G.rv_note == 1 ? " youpass" :
			 G.rv_note == 2 ? " ipass" : "");
	else if (G.mode == GM_PATIENCE)
		snprintf(out, (size_t)cap, "patience draw=%d moves=%d stock=%d waste=%d found=%d sel=%d%s%s",
			 pt_draw3() ? 3 : 1, pt_moves(), pt_count(PT_STOCK), pt_count(PT_WASTE),
			 pt_count(PT_FOUND) + pt_count(PT_FOUND + 1) + pt_count(PT_FOUND + 2) +
			 pt_count(PT_FOUND + 3), G.pt_sel, pt_won() ? " won" : "", G.pt_armed ? " armed" : "");
	else
		snprintf(out, (size_t)cap, "games menu");
}
