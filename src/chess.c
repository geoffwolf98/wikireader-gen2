/*
 * zimwiki - a small chess engine (see chess.h)
 *
 * Board: 0x88 (square = rank * 16 + file; off board when sq & 0x88).
 * Moves inside the engine keep 0x88 squares and flags; the interface
 * (chess.h) uses 0..63.  Legal moves = pseudo-legal moves that do not
 * leave the king attacked (made, tested, unmade).
 */
#include "chess.h"

#define OFF(s)      ((s) & 0x88)
#define TO64(s)     ((((s) >> 4) << 3) | ((s) & 7))
#define TO88(s)     ((((s) >> 3) << 4) | ((s) & 7))
#define WHITE       CH_WHITE
#define BLACK       CH_BLACK
#define KIDX(c)     ((c) >> 3)	/* 0 white, 1 black */

/* internal moves: from (7 bits) | to << 7 | promo << 14 | flags << 17 */
#define M_FROM(m)   ((int)((m) & 127))
#define M_TO(m)     ((int)(((m) >> 7) & 127))
#define M_PROMO(m)  ((int)(((m) >> 14) & 7))
#define M_FLAGS(m)  ((int)((m) >> 17))
#define F_CAP       1
#define F_EP        2
#define F_CASTLE    4
#define F_DOUBLE    8
#define MV(f, t, pr, fl) ((uint32_t)(f) | ((uint32_t)(t) << 7) | ((uint32_t)(pr) << 14) | ((uint32_t)(fl) << 17))

#define MAX_HIST    1024	/* game plus search plies */
#define MAX_PLY     64
#define INF         32000
#define MATE        30000
#define MATE_NEAR   (MATE - 200)

static uint8_t bd[128];
/* 1 where a move from the square at (king + d) can uncover the king:
 * d along a rank, file or diagonal (index d + 119) */
static uint8_t aligned[240];

static uint32_t z1[16][128], z2[16][128];
static int side, castle, ep, half, ksq[2];
static uint32_t h1, h2;

/* kept up to date as pieces move (place, lift): piece-square sums for
 * the middle and end game (white minus black), game phase, piece
 * counts, pawns per file as rank bit masks, rooks per file */
static int16_t pst_mg[16][128], pst_eg[16][128];
static int mg, eg, phase, cnt[16];
static uint8_t pmask[2][8];
static uint8_t rfile[2][8];
static const int ph_of[7] = { 0, 0, 1, 1, 2, 4, 0 };
static uint32_t pk1, pk2;		/* hash of the pawns alone */
/* piece lists: the squares of each side's pieces, and each square's
 * place in its list */
static uint8_t plist[2][16], pidx[128];
static int pn[2];

static void place(int s, int p)
{
	int c = KIDX(p), t = CH_TYPE(p);
	bd[s] = (uint8_t)p;
	mg += pst_mg[p][s];
	eg += pst_eg[p][s];
	phase += ph_of[t];
	cnt[p]++;
	pidx[s] = (uint8_t)pn[c];
	plist[c][pn[c]++] = (uint8_t)s;
	if (t == CH_P) {
		pmask[c][s & 7] |= (uint8_t)(1 << (s >> 4));
		pk1 ^= z1[p][s];
		pk2 ^= z2[p][s];
	} else if (t == CH_R)
		rfile[c][s & 7]++;
}

static void lift(int s)
{
	int p = bd[s], c = KIDX(p), t = CH_TYPE(p);
	bd[s] = 0;
	mg -= pst_mg[p][s];
	eg -= pst_eg[p][s];
	phase -= ph_of[t];
	cnt[p]--;
	{
		int i = pidx[s], last = plist[c][--pn[c]];
		plist[c][i] = (uint8_t)last;
		pidx[last] = (uint8_t)i;
	}
	if (t == CH_P) {
		pmask[c][s & 7] &= (uint8_t)~(1 << (s >> 4));
		pk1 ^= z1[p][s];
		pk2 ^= z2[p][s];
	} else if (t == CH_R)
		rfile[c][s & 7]--;
}

typedef struct undo {
	uint32_t m, h1, h2;
	uint8_t cap, castle;
	int16_t ep;
	uint16_t half;
} undo_t;
static undo_t hist[MAX_HIST];
static int nhist, game_start_half;

static uint32_t zs1, zs2, zc1[16], zc2[16], ze1[8], ze2[8];
static uint8_t castle_mask[128];
static int inited;

static const int8_t knight_d[8] = { 33, 31, 18, 14, -33, -31, -18, -14 };
static const int8_t king_d[8] = { 1, -1, 16, -16, 15, 17, -15, -17 };
static const int8_t bishop_d[4] = { 15, 17, -15, -17 };
static const int8_t rook_d[4] = { 1, -1, 16, -16 };

/* ------------------------------------------------------------------ */
/* setup */

/* centre distance 0 (d4, e5 ...) to 3 (edge) */
static int cdist(int s)
{
	int f = s & 7, r = s >> 4;
	int df = f < 4 ? 3 - f : f - 4, dr = r < 4 ? 3 - r : r - 4;
	return df > dr ? df : dr;
}

/* piece-square values for white, as (middle game, end game) including
 * material; black's are the mirror image, negated */
static int8_t lo_bit[256], hi_bit[256];

static void pst_init(void)
{
	int s, t, i, b;
	for (i = 0; i < 256; ++i) {
		lo_bit[i] = 8;
		hi_bit[i] = -1;
		for (b = 0; b < 8; ++b)
			if (i & (1 << b)) {
				if (b < lo_bit[i]) lo_bit[i] = (int8_t)b;
				hi_bit[i] = (int8_t)b;
			}
	}
	for (s = 0; s < 128; ++s) {
		int r, f, cd, m[7], e[7];
		if (OFF(s))
			continue;
		r = s >> 4;
		f = s & 7;
		cd = cdist(s);
		m[CH_P] = 100 + r * 5 + (r >= 3 && cd <= 1 ? 10 : 0) - (r == 1 && (f == 3 || f == 4) ? 10 : 0);
		e[CH_P] = 100 + r * 10;
		m[CH_N] = e[CH_N] = 320 + (2 - cd) * 10;
		m[CH_B] = 330 + (3 - cd) * 5 - (r == 0 ? 10 : 0);
		e[CH_B] = 330 + (3 - cd) * 5;
		m[CH_R] = 500 + (r == 6 ? 15 : 0);
		e[CH_R] = 500 + (r == 6 ? 10 : 0);
		m[CH_Q] = 900 + (3 - cd) * 3;
		e[CH_Q] = 900 + (3 - cd) * 5;
		m[CH_K] = r == 0 ? (f <= 2 || f >= 6 ? 20 : 0) : -15 * r;
		e[CH_K] = (3 - cd) * 12;
		for (t = CH_P; t <= CH_K; ++t) {
			int bs = ((7 - r) << 4) | f;	/* the same square for black */
			pst_mg[WHITE | t][s] = (int16_t)m[t];
			pst_eg[WHITE | t][s] = (int16_t)e[t];
			pst_mg[BLACK | t][bs] = (int16_t)-m[t];
			pst_eg[BLACK | t][bs] = (int16_t)-e[t];
		}
	}
}

static void atk_init(void);

static uint32_t zrng = 0x9e3779b9u;
static uint32_t zrand(void)
{
	zrng ^= zrng << 13;
	zrng ^= zrng >> 17;
	zrng ^= zrng << 5;
	return zrng;
}

void ch_init(void)
{
	int p, s;
	if (inited)
		return;
	for (p = 0; p < 16; ++p)
		for (s = 0; s < 128; ++s) {
			z1[p][s] = zrand();
			z2[p][s] = zrand();
		}
	zs1 = zrand();
	zs2 = zrand();
	for (p = 0; p < 16; ++p) {
		zc1[p] = zrand();
		zc2[p] = zrand();
	}
	for (p = 0; p < 8; ++p) {
		ze1[p] = zrand();
		ze2[p] = zrand();
	}
	memset(castle_mask, 15, sizeof(castle_mask));
	castle_mask[0x04] = 15 & ~3;	/* e1 */
	castle_mask[0x07] = 15 & ~1;	/* h1 */
	castle_mask[0x00] = 15 & ~2;	/* a1 */
	castle_mask[0x74] = 15 & ~12;	/* e8 */
	castle_mask[0x77] = 15 & ~4;	/* h8 */
	castle_mask[0x70] = 15 & ~8;	/* a8 */
	pst_init();
	atk_init();
	{
		int d, k;
		for (d = 0; d < 8; ++d) {
			int step = king_d[d];
			for (k = 1; k < 8; ++k)
				aligned[step * k + 119] = 1;
		}
	}
	inited = 1;
}

static void rehash(void)
{
	int s;
	h1 = h2 = 0;
	for (s = 0; s < 128; ++s)
		if (!OFF(s) && bd[s]) {
			h1 ^= z1[bd[s]][s];
			h2 ^= z2[bd[s]][s];
		}
	if (side == BLACK) {
		h1 ^= zs1;
		h2 ^= zs2;
	}
	h1 ^= zc1[castle];
	h2 ^= zc2[castle];
	if (ep >= 0) {
		h1 ^= ze1[ep & 7];
		h2 ^= ze2[ep & 7];
	}
}

int ch_set_fen(const char *f)
{
	int r = 7, c = 0, s;
	ch_init();
	memset(bd, 0, sizeof(bd));
	mg = eg = phase = 0;
	memset(cnt, 0, sizeof(cnt));
	memset(pmask, 0, sizeof(pmask));
	memset(rfile, 0, sizeof(rfile));
	pn[0] = pn[1] = 0;
	pk1 = pk2 = 0;
	ksq[0] = ksq[1] = -1;
	while (*f && *f != ' ') {
		int ch = *f++;
		if (ch == '/') {
			r--;
			c = 0;
		} else if (ch >= '1' && ch <= '8') {
			c += ch - '0';
		} else {
			const char *pc = "PNBRQKpnbrqk";
			const char *q = pc;
			int p;
			while (*q && *q != ch)
				q++;
			if (!*q || r < 0 || c > 7)
				return -1;
			p = (int)(q - pc);
			p = (p % 6 + 1) | (p >= 6 ? BLACK : WHITE);
			s = r * 16 + c;
			place(s, p);
			if (CH_TYPE(p) == CH_K)
				ksq[KIDX(p)] = s;
			c++;
		}
	}
	if (ksq[0] < 0 || ksq[1] < 0)
		return -1;
	while (*f == ' ')
		f++;
	side = *f == 'b' ? BLACK : WHITE;
	while (*f && *f != ' ')
		f++;
	while (*f == ' ')
		f++;
	castle = 0;
	while (*f && *f != ' ') {
		if (*f == 'K') castle |= 1;
		if (*f == 'Q') castle |= 2;
		if (*f == 'k') castle |= 4;
		if (*f == 'q') castle |= 8;
		f++;
	}
	while (*f == ' ')
		f++;
	ep = -1;
	if (f[0] >= 'a' && f[0] <= 'h' && f[1] >= '1' && f[1] <= '8') {
		ep = (f[1] - '1') * 16 + (f[0] - 'a');
		f += 2;
	}
	while (*f && *f != ' ')
		f++;
	while (*f == ' ')
		f++;
	half = 0;
	while (*f >= '0' && *f <= '9')
		half = half * 10 + (*f++ - '0');
	nhist = 0;
	game_start_half = half;
	rehash();
	return 0;
}

void ch_new(void)
{
	ch_set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

int ch_piece(int sq)
{
	return bd[TO88(sq)];
}

int ch_side(void)
{
	return side;
}

/* ------------------------------------------------------------------ */
/* attacks and moves */

/* attacks by table: for each 0x88 offset (target - attacker + 119),
 * which piece kinds can attack along it (bit 1 << type; white pawns
 * bit 0, black pawns bit 7) and the step to walk for sliders */
static uint8_t atk_bits[240];
static int8_t atk_step[240];

static void atk_init(void)
{
	int d, k;
	atk_bits[15 + 119] |= 1;		/* a white pawn takes up a file */
	atk_bits[17 + 119] |= 1;
	atk_bits[-15 + 119] |= 0x80;		/* a black pawn down */
	atk_bits[-17 + 119] |= 0x80;
	for (d = 0; d < 8; ++d) {
		atk_bits[knight_d[d] + 119] |= 1 << CH_N;
		atk_bits[king_d[d] + 119] |= 1 << CH_K;
	}
	for (d = 0; d < 4; ++d)
		for (k = 1; k < 8; ++k) {
			atk_bits[bishop_d[d] * k + 119] |= (1 << CH_B) | (1 << CH_Q);
			atk_step[bishop_d[d] * k + 119] = bishop_d[d];
			atk_bits[rook_d[d] * k + 119] |= (1 << CH_R) | (1 << CH_Q);
			atk_step[rook_d[d] * k + 119] = rook_d[d];
		}
}

/* is square s attacked by colour by?  Each of its pieces is tried
 * against the table; a slider's ray is walked only when it lines up */
static int attacked(int s, int by)
{
	const uint8_t *pl = plist[KIDX(by)];
	int k, n = pn[KIDX(by)];
	for (k = 0; k < n; ++k) {
		int f = pl[k], p = bd[f], t = CH_TYPE(p), d = s - f + 119, bit;
		bit = t == CH_P ? (by == WHITE ? 1 : 0x80) : 1 << t;
		if (!(atk_bits[d] & bit))
			continue;
		if (t == CH_B || t == CH_R || t == CH_Q) {
			int st = atk_step[d], q = f + st;
			while (q != s && !bd[q])
				q += st;
			if (q != s)
				continue;
		}
		return 1;
	}
	return 0;
}

static int in_check(void)
{
	return attacked(ksq[KIDX(side)], side ^ 8);
}

int ch_in_check(void)
{
	return in_check();
}

static void add_pawn(uint32_t *ml, int *n, int f, int t, int fl)
{
	int r = t >> 4;
	if (r == 7 || r == 0) {
		ml[(*n)++] = MV(f, t, CH_Q, fl);
		ml[(*n)++] = MV(f, t, CH_N, fl);
		ml[(*n)++] = MV(f, t, CH_R, fl);
		ml[(*n)++] = MV(f, t, CH_B, fl);
	} else
		ml[(*n)++] = MV(f, t, 0, fl);
}

/* pseudo-legal moves; caps_only: captures and queen promotions */
static int gen(uint32_t *ml, int caps_only)
{
	int n = 0, s, i, t, p, them = side ^ 8;
	int fwd = side == WHITE ? 16 : -16;
	int start = side == WHITE ? 1 : 6, k, us = KIDX(side);
	for (k = 0; k < pn[us]; ++k) {
		s = plist[us][k];
		p = bd[s];
		switch (CH_TYPE(p)) {
		case CH_P:
			t = s + fwd;
			if (!OFF(t) && !bd[t]) {
				int r = t >> 4;
				if (!caps_only || r == 7 || r == 0) {
					if (caps_only)
						ml[n++] = MV(s, t, CH_Q, 0);
					else
						add_pawn(ml, &n, s, t, 0);
				}
				if (!caps_only && (s >> 4) == start && !bd[t + fwd])
					ml[n++] = MV(s, t + fwd, 0, F_DOUBLE);
			}
			for (i = -1; i <= 1; i += 2) {
				t = s + fwd + i;
				if (OFF(t))
					continue;
				if (bd[t] && CH_COLOUR(bd[t]) == them) {
					if (caps_only && ((t >> 4) == 7 || (t >> 4) == 0))
						ml[n++] = MV(s, t, CH_Q, F_CAP);
					else
						add_pawn(ml, &n, s, t, F_CAP);
				} else if (t == ep)
					ml[n++] = MV(s, t, 0, F_CAP | F_EP);
			}
			break;
		case CH_N:
		case CH_K: {
			const int8_t *d = CH_TYPE(p) == CH_N ? knight_d : king_d;
			for (i = 0; i < 8; ++i) {
				t = s + d[i];
				if (OFF(t))
					continue;
				if (!bd[t]) {
					if (!caps_only)
						ml[n++] = MV(s, t, 0, 0);
				} else if (CH_COLOUR(bd[t]) == them)
					ml[n++] = MV(s, t, 0, F_CAP);
			}
			break;
		}
		default: {
			int ty = CH_TYPE(p), j;
			for (j = 0; j < 8; ++j) {
				int d;
				if (ty == CH_B && j >= 4) break;
				if (ty == CH_R && j >= 4) break;
				d = ty == CH_B ? bishop_d[j] : ty == CH_R ? rook_d[j] :
				    (j < 4 ? rook_d[j] : bishop_d[j - 4]);
				t = s + d;
				while (!OFF(t)) {
					if (!bd[t]) {
						if (!caps_only)
							ml[n++] = MV(s, t, 0, 0);
					} else {
						if (CH_COLOUR(bd[t]) == them)
							ml[n++] = MV(s, t, 0, F_CAP);
						break;
					}
					t += d;
				}
			}
		}
		}
	}
	/* castling (the squares between empty, the king's path not attacked) */
	if (!caps_only) {
		if (side == WHITE) {
			if ((castle & 1) && !bd[0x05] && !bd[0x06] && !attacked(0x04, BLACK) &&
			    !attacked(0x05, BLACK) && !attacked(0x06, BLACK))
				ml[n++] = MV(0x04, 0x06, 0, F_CASTLE);
			if ((castle & 2) && !bd[0x03] && !bd[0x02] && !bd[0x01] && !attacked(0x04, BLACK) &&
			    !attacked(0x03, BLACK) && !attacked(0x02, BLACK))
				ml[n++] = MV(0x04, 0x02, 0, F_CASTLE);
		} else {
			if ((castle & 4) && !bd[0x75] && !bd[0x76] && !attacked(0x74, WHITE) &&
			    !attacked(0x75, WHITE) && !attacked(0x76, WHITE))
				ml[n++] = MV(0x74, 0x76, 0, F_CASTLE);
			if ((castle & 8) && !bd[0x73] && !bd[0x72] && !bd[0x71] && !attacked(0x74, WHITE) &&
			    !attacked(0x73, WHITE) && !attacked(0x72, WHITE))
				ml[n++] = MV(0x74, 0x72, 0, F_CASTLE);
		}
	}
	return n;
}

#define PUT(s, p) do { place(s, p); h1 ^= z1[p][s]; h2 ^= z2[p][s]; } while (0)
#define TAKE(s) do { int pp_ = bd[s]; h1 ^= z1[pp_][s]; h2 ^= z2[pp_][s]; lift(s); } while (0)

/* make a pseudo-legal move; returns 0 (and leaves it unmade) if it
 * leaves the mover's king attacked.  chk: the mover is in check now
 * (1 when not known).  Only a king move, en passant, a move out of
 * check or a move off the king's lines can do that: the rest skip the
 * test */
static int make_c(uint32_t m, int chk);

static int make(uint32_t m)
{
	return make_c(m, 1);
}

static int make_c(uint32_t m, int chk)
{
	int f = M_FROM(m), t = M_TO(m), fl = M_FLAGS(m), pr = M_PROMO(m);
	int p = bd[f], us = side;
	int test = chk || CH_TYPE(p) == CH_K || (fl & F_EP) || aligned[f - ksq[KIDX(us)] + 119];
	undo_t *u = &hist[nhist++];
	u->m = m;
	u->h1 = h1;
	u->h2 = h2;
	u->castle = (uint8_t)castle;
	u->ep = (int16_t)ep;
	u->half = (uint16_t)half;
	u->cap = 0;
	if (ep >= 0) {
		h1 ^= ze1[ep & 7];
		h2 ^= ze2[ep & 7];
	}
	h1 ^= zc1[castle];
	h2 ^= zc2[castle];
	if (fl & F_EP) {
		int cs = us == WHITE ? t - 16 : t + 16;
		u->cap = bd[cs];
		TAKE(cs);
	} else if (bd[t]) {
		u->cap = bd[t];
		TAKE(t);
	}
	TAKE(f);
	PUT(t, pr ? (us | pr) : p);
	if (fl & F_CASTLE) {
		int rf = t > f ? f + 3 : f - 4, rt = t > f ? f + 1 : f - 1;
		int rk = bd[rf];
		TAKE(rf);
		PUT(rt, rk);
	}
	if (CH_TYPE(p) == CH_K)
		ksq[KIDX(us)] = t;
	castle &= castle_mask[f] & castle_mask[t];
	ep = (fl & F_DOUBLE) ? (f + t) / 2 : -1;
	half = (CH_TYPE(p) == CH_P || u->cap) ? 0 : half + 1;
	side ^= 8;
	h1 ^= zs1 ^ zc1[castle];
	h2 ^= zs2 ^ zc2[castle];
	if (ep >= 0) {
		h1 ^= ze1[ep & 7];
		h2 ^= ze2[ep & 7];
	}
	if (test && attacked(ksq[KIDX(us)], side))
		return 0;
	return 1;
}

static void unmake(void)
{
	undo_t *u = &hist[--nhist];
	uint32_t m = u->m;
	int f = M_FROM(m), t = M_TO(m), fl = M_FLAGS(m);
	int us = side ^ 8, p = bd[t];
	side = us;
	lift(t);
	if (M_PROMO(m))
		p = us | CH_P;
	place(f, p);
	if (u->cap)
		place((fl & F_EP) ? (us == WHITE ? t - 16 : t + 16) : t, u->cap);
	if (fl & F_CASTLE) {
		int rf = t > f ? f + 3 : f - 4, rt = t > f ? f + 1 : f - 1;
		int rk = bd[rt];
		lift(rt);
		place(rf, rk);
	}
	if (CH_TYPE(p) == CH_K)
		ksq[KIDX(us)] = f;
	castle = u->castle;
	ep = u->ep;
	half = u->half;
	h1 = u->h1;
	h2 = u->h2;
}

static int legal88(uint32_t *out)
{
	uint32_t ml[CH_MAX_MOVES];
	int n = gen(ml, 0), i, k = 0, chk = in_check();
	for (i = 0; i < n; ++i) {
		if (make_c(ml[i], chk))
			out[k++] = ml[i];
		unmake();
	}
	return k;
}

static ch_move_t to_pub(uint32_t m)
{
	return CH_MOVE(TO64(M_FROM(m)), TO64(M_TO(m)), M_PROMO(m));
}

int ch_legal(ch_move_t *out)
{
	uint32_t ml[CH_MAX_MOVES];
	int n = legal88(ml), i;
	for (i = 0; i < n; ++i)
		out[i] = to_pub(ml[i]);
	return n;
}

int ch_play(ch_move_t m)
{
	uint32_t ml[CH_MAX_MOVES];
	int n = legal88(ml), i;
	if (nhist >= CH_MAX_PLIES)
		return -1;
	for (i = 0; i < n; ++i)
		if (to_pub(ml[i]) == m) {
			make(ml[i]);
			return 0;
		}
	return -1;
}

int ch_undo(void)
{
	if (!nhist)
		return -1;
	unmake();
	return 0;
}

int ch_plies(void)
{
	return nhist;
}

ch_move_t ch_last(void)
{
	return nhist ? to_pub(hist[nhist - 1].m) : 0;
}

ch_move_t ch_history(int i)
{
	return i >= 0 && i < nhist ? to_pub(hist[i].m) : 0;
}

uint32_t ch_perft(int depth)
{
	uint32_t ml[CH_MAX_MOVES], c = 0;
	int n, i, chk;
	if (!depth)
		return 1;
	n = gen(ml, 0);
	chk = in_check();
	for (i = 0; i < n; ++i) {
		if (make_c(ml[i], chk))
			c += depth == 1 ? 1 : ch_perft(depth - 1);
		unmake();
	}
	return c;
}

/* m (a legal internal move) in SAN, for the position now */
static void san(uint32_t m, char *o)
{
	static const char pc[] = " PNBRQK";
	uint32_t ml[CH_MAX_MOVES];
	int f = M_FROM(m), t = M_TO(m), fl = M_FLAGS(m), p = CH_TYPE(bd[f]), n, i;
	char *q = o;
	if (fl & F_CASTLE) {
		q += t > f ? (memcpy(q, "O-O", 3), 3) : (memcpy(q, "O-O-O", 5), 5);
	} else {
		if (p == CH_P) {
			if (fl & F_CAP)
				*q++ = (char)('a' + (f & 7));
		} else {
			/* another piece of the kind that can go there: say
			 * which by file, else rank, else both */
			int same = 0, file = 0, rank = 0;
			*q++ = pc[p];
			n = legal88(ml);
			for (i = 0; i < n; ++i) {
				int g = M_FROM(ml[i]);
				if (g == f || M_TO(ml[i]) != t || CH_TYPE(bd[g]) != p)
					continue;
				same = 1;
				if ((g & 7) == (f & 7)) file = 1;
				if ((g >> 4) == (f >> 4)) rank = 1;
			}
			if (same) {
				if (!file)
					*q++ = (char)('a' + (f & 7));
				else if (!rank)
					*q++ = (char)('1' + (f >> 4));
				else {
					*q++ = (char)('a' + (f & 7));
					*q++ = (char)('1' + (f >> 4));
				}
			}
		}
		if (fl & F_CAP)
			*q++ = 'x';
		*q++ = (char)('a' + (t & 7));
		*q++ = (char)('1' + (t >> 4));
		if (M_PROMO(m)) {
			*q++ = '=';
			*q++ = pc[M_PROMO(m)];
		}
	}
	make(m);
	if (in_check())
		*q++ = legal88(ml) ? '+' : '#';
	unmake();
	*q = 0;
}

int ch_san_list(char (*out)[8], int max)
{
	/* the moves are copied first: working out SAN makes moves, which
	 * writes over the history above the position */
	static uint32_t mv[MAX_HIST];
	int n = nhist, i;
	for (i = 0; i < n; ++i)
		mv[i] = hist[i].m;
	while (nhist)
		unmake();
	for (i = 0; i < n; ++i) {
		if (i < max)
			san(mv[i], out[i]);
		make(mv[i]);
	}
	return n < max ? n : max;
}

/* has this position been seen before (twice for a claim, once in search)
 * since the last capture or pawn move? */
static int repeats(void)
{
	int i, c = 0, lim = nhist - half;
	if (lim < 0)
		lim = 0;
	for (i = nhist - 2; i >= lim; i -= 2)
		if (hist[i].h1 == h1 && hist[i].h2 == h2)
			c++;
	return c;
}

static int no_mating_material(void)
{
	int s, minors = 0;
	for (s = 0; s < 128; ++s) {
		int t;
		if (OFF(s)) {
			s += 7;
			continue;
		}
		t = CH_TYPE(bd[s]);
		if (t == CH_P || t == CH_R || t == CH_Q)
			return 0;
		if (t == CH_N || t == CH_B)
			minors++;
	}
	return minors <= 1;
}

int ch_status(void)
{
	uint32_t ml[CH_MAX_MOVES];
	if (!legal88(ml))
		return in_check() ? CH_MATE : CH_STALEMATE;
	if (nhist >= CH_MAX_PLIES)
		return CH_DRAWLONG;
	if (half >= 100)
		return CH_DRAW50;
	if (repeats() >= 2)
		return CH_DRAWREP;
	if (no_mating_material())
		return CH_DRAWMAT;
	return CH_PLAYING;
}

/* ------------------------------------------------------------------ */
/* evaluation (from white's side, then for the side to move) */

static uint32_t noise_seed;
static int noise_amt;

void ch_set_noise(uint32_t seed, int amount)
{
	noise_seed = seed;
	noise_amt = amount;
}

/* pawn structure (doubled, isolated, passed), white minus black; kept
 * in a small table by the pawns' hash, as pawns seldom move */
#define PC_SIZE 2048
static struct { uint32_t key; int16_t mg, eg; } pcache[PC_SIZE];

/* *pm, *pe: middle and end game scores */
static void pawns(int *pmg, int *peg)
{
	int c, f, sc[2] = { 0, 0 }, se[2] = { 0, 0 };
	unsigned i = pk1 & (PC_SIZE - 1);
	if (pcache[i].key == pk2 && pk2) {
		*pmg = pcache[i].mg;
		*peg = pcache[i].eg;
		return;
	}
	for (c = 0; c < 2; ++c) {
		const uint8_t *pm = pmask[c], *om = pmask[c ^ 1];
		for (f = 0; f < 8; ++f) {
			int m = pm[f], n, lead, g, passed = 1;
			if (!m)
				continue;
			n = (m & 1) + ((m >> 1) & 1) + ((m >> 2) & 1) + ((m >> 3) & 1) +
			    ((m >> 4) & 1) + ((m >> 5) & 1) + ((m >> 6) & 1) + ((m >> 7) & 1);
			if (n > 1) {
				sc[c] -= 12 * (n - 1);
				se[c] -= 20 * (n - 1);
			}
			if ((f == 0 || !pm[f - 1]) && (f == 7 || !pm[f + 1])) {
				sc[c] -= 12;
				se[c] -= 15;
			}
			/* passed: no enemy pawn ahead of the most advanced one
			 * on this file or the two beside it */
			lead = c == 0 ? hi_bit[m] : lo_bit[m];
			for (g = f - 1; g <= f + 1 && passed; ++g) {
				if (g < 0 || g > 7 || !om[g])
					continue;
				if (c == 0 ? hi_bit[om[g]] > lead : lo_bit[om[g]] < lead)
					passed = 0;
			}
			if (passed) {
				int rr = c == 0 ? lead : 7 - lead;
				sc[c] += rr * rr * 2 + 5;
				se[c] += rr * rr * 8 + 10;	/* rank 7: 402 */
			}
		}
	}
	pcache[i].key = pk2;
	pcache[i].mg = (int16_t)(sc[0] - sc[1]);
	pcache[i].eg = (int16_t)(se[0] - se[1]);
	*pmg = sc[0] - sc[1];
	*peg = se[0] - se[1];
}

static int eval(void)
{
	int c, f, ph = phase > 24 ? 24 : phase, total, pmg, peg;
	int sc = 0;
	if (cnt[WHITE | CH_B] >= 2) sc += 30;
	if (cnt[BLACK | CH_B] >= 2) sc -= 30;
	/* rooks on open (15) and half open (8) files */
	for (c = 0; c < 2; ++c)
		if (cnt[(c << 3) | CH_R])
			for (f = 0; f < 8; ++f)
				if (rfile[c][f] && !pmask[c][f]) {
					int v = (pmask[c ^ 1][f] ? 8 : 15) * rfile[c][f];
					sc += c ? -v : v;
				}
	pawns(&pmg, &peg);
	total = ((mg + pmg) * ph + (eg + peg) * (24 - ph)) / 24 + sc;
	if (side == BLACK)
		total = -total;
	if (noise_amt)
		total += (int)(((h1 ^ noise_seed) * 2654435761u) >> 24) % (noise_amt + 1) - noise_amt / 2;
	return total + 8;	/* a little for the move */
}

/* ------------------------------------------------------------------ */
/* search */

typedef struct tt {
	uint32_t key;
	uint32_t move;
	int16_t score;
	int8_t depth;
	uint8_t flag;		/* 1 exact, 2 lower bound, 3 upper bound */
} tt_t;
#define TT_BITS 14
#define TT_SIZE (1u << TT_BITS)	/* 16384 x 12 bytes = 192 KB */
static tt_t *tt;

static uint32_t killer[MAX_PLY][2];
static uint16_t hscore[128][128];	/* history: from, to */
static uint32_t nodes, max_nodes, max_ms, t0;
static uint32_t (*now_fn)(void);
static void (*poll_fn)(void);
static int stop, can_stop;
static uint32_t root_best;

static void check_stop(void)
{
	if (poll_fn)
		poll_fn();
	if (!can_stop)
		return;
	if (nodes >= max_nodes || (now_fn && now_fn() - t0 >= max_ms))
		stop = 1;
}

static int to_tt(int v, int ply)
{
	return v > MATE_NEAR ? v + ply : v < -MATE_NEAR ? v - ply : v;
}

static int from_tt(int v, int ply)
{
	return v > MATE_NEAR ? v - ply : v < -MATE_NEAR ? v + ply : v;
}

/* order: best first, by picking the highest left */
static void pick(uint32_t *ml, int *ms, int n, int i)
{
	int j, b = i;
	for (j = i + 1; j < n; ++j)
		if (ms[j] > ms[b])
			b = j;
	if (b != i) {
		uint32_t tm = ml[i];
		int ts = ms[i];
		ml[i] = ml[b]; ms[i] = ms[b];
		ml[b] = tm; ms[b] = ts;
	}
}

static int score_move(uint32_t m, uint32_t ttm, int ply)
{
	int f = M_FROM(m), t = M_TO(m);
	if (m == ttm)
		return 1000000;
	if (M_FLAGS(m) & F_CAP) {
		int v = (M_FLAGS(m) & F_EP) ? CH_P : CH_TYPE(bd[t]);
		return 100000 + v * 10 - CH_TYPE(bd[f]) + (M_PROMO(m) == CH_Q ? 1000 : 0);
	}
	if (M_PROMO(m) == CH_Q)
		return 99000;
	if (ply < MAX_PLY) {
		if (m == killer[ply][0]) return 90000;
		if (m == killer[ply][1]) return 89000;
	}
	return hscore[f][t];
}

static int qsearch(int alpha, int beta, int ply)
{
	uint32_t ml[CH_MAX_MOVES];
	int ms[CH_MAX_MOVES], n, i, stand, chk;
	nodes++;
	if (!(nodes & 1023))
		check_stop();
	if (stop)
		return 0;
	stand = eval();
	if (stand >= beta)
		return stand;
	if (stand > alpha)
		alpha = stand;
	if (ply >= MAX_PLY - 1)
		return stand;
	n = gen(ml, 1);
	if (!n)
		return alpha;
	chk = in_check();
	for (i = 0; i < n; ++i)
		ms[i] = score_move(ml[i], 0, MAX_PLY);
	for (i = 0; i < n; ++i) {
		int v;
		pick(ml, ms, n, i);
		if (!make_c(ml[i], chk)) {
			unmake();
			continue;
		}
		v = -qsearch(-beta, -alpha, ply + 1);
		unmake();
		if (stop)
			return 0;
		if (v >= beta)
			return v;
		if (v > alpha)
			alpha = v;
	}
	return alpha;
}

static int search(int depth, int alpha, int beta, int ply)
{
	uint32_t ml[CH_MAX_MOVES], best = 0, ttm = 0;
	int ms[CH_MAX_MOVES], n, i, legal = 0, chk, bestv = -INF, a0 = alpha;
	tt_t *e = NULL;

	if (ply && (half >= 100 || repeats()))
		return 0;
	chk = in_check();
	if (chk)
		depth++;
	if (depth <= 0)
		return qsearch(alpha, beta, ply);
	nodes++;
	if (!(nodes & 1023))
		check_stop();
	if (stop)
		return 0;
	if (ply >= MAX_PLY - 1)
		return eval();
	if (tt) {
		e = &tt[h1 & (TT_SIZE - 1)];
		if (e->key == h2) {
			ttm = e->move;
			if (ply && e->depth >= depth) {
				int v = from_tt(e->score, ply);
				if (e->flag == 1 ||
				    (e->flag == 2 && v >= beta) ||
				    (e->flag == 3 && v <= alpha))
					return v;
			}
		}
	}
	n = gen(ml, 0);
	for (i = 0; i < n; ++i)
		ms[i] = score_move(ml[i], ttm, ply);
	for (i = 0; i < n; ++i) {
		int v;
		pick(ml, ms, n, i);
		if (!make_c(ml[i], chk)) {
			unmake();
			continue;
		}
		legal++;
		/* the first move with the full window, the rest with a null
		 * window first (principal variation search) */
		if (legal == 1)
			v = -search(depth - 1, -beta, -alpha, ply + 1);
		else {
			v = -search(depth - 1, -alpha - 1, -alpha, ply + 1);
			if (v > alpha && v < beta && !stop)
				v = -search(depth - 1, -beta, -alpha, ply + 1);
		}
		unmake();
		if (stop)
			return 0;
		if (v > bestv) {
			bestv = v;
			best = ml[i];
			if (!ply)
				root_best = best;
		}
		if (v > alpha)
			alpha = v;
		if (alpha >= beta) {
			if (!(M_FLAGS(ml[i]) & F_CAP) && ply < MAX_PLY) {
				if (killer[ply][0] != ml[i]) {
					killer[ply][1] = killer[ply][0];
					killer[ply][0] = ml[i];
				}
				{
					int hf = M_FROM(ml[i]), ht = M_TO(ml[i]);
					uint32_t hv = hscore[hf][ht] + (uint32_t)(depth * depth);
					hscore[hf][ht] = (uint16_t)(hv > 60000 ? 60000 : hv);
				}
			}
			break;
		}
	}
	if (!legal)
		return chk ? -MATE + ply : 0;
	if (e) {
		e->key = h2;
		e->move = best;
		e->score = (int16_t)to_tt(bestv, ply);
		e->depth = (int8_t)depth;
		e->flag = (uint8_t)(bestv >= beta ? 2 : bestv > a0 ? 1 : 3);
	}
	return bestv;
}

ch_move_t ch_think(int max_depth, uint32_t mn, uint32_t mms,
		   uint32_t (*now)(void), void (*poll)(void),
		   int *score, int *depth, uint32_t *nodes_out)
{
	uint32_t ml[CH_MAX_MOVES], best;
	int d, n, v = 0, got = 0;
	n = legal88(ml);
	if (score) *score = 0;
	if (depth) *depth = 0;
	if (nodes_out) *nodes_out = 0;
	if (!n)
		return 0;
	if (!tt)
		tt = zw_calloc(TT_SIZE * sizeof(tt_t));	/* no table if this fails */
	memset(killer, 0, sizeof(killer));
	memset(hscore, 0, sizeof(hscore));
	best = ml[0];
	nodes = 0;
	max_nodes = mn;
	max_ms = mms;
	now_fn = now;
	poll_fn = poll;
	t0 = now ? now() : 0;
	stop = 0;
	can_stop = 0;
	for (d = 1; d <= max_depth && d < MAX_PLY - 4; ++d) {
		int r;
		root_best = 0;
		r = search(d, -INF, INF, 0);
		if (stop) {
			/* a part searched depth: its best so far is still at
			 * least as good as the last depth's (searched first) */
			if (root_best)
				best = root_best;
			break;
		}
		best = root_best ? root_best : best;
		v = r;
		got = d;
		can_stop = 1;
		/* stop early on a forced mate, or with one move */
		if (v > MATE_NEAR || v < -MATE_NEAR || n == 1)
			break;
		if (nodes >= max_nodes || (now && now() - t0 >= mms / 2))
			break;	/* the next depth would not finish */
	}
	if (score) *score = v;
	if (depth) *depth = got;
	if (nodes_out) *nodes_out = nodes;
	return to_pub(best);
}
