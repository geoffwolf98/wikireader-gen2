/*
 * zimwiki - Patience (Klondike) rules (see patience.h)
 *
 * The whole state is small (about 130 bytes), so Undo keeps a copy of
 * it before every change.
 */
#include "patience.h"

#define MAXP   52
#define UNDOS  400

typedef struct pile {
	uint8_t c[MAXP];
	uint8_t n, down;
} pile_t;

typedef struct state {
	pile_t p[PT_PILES];
	uint8_t draw3;
	uint16_t moves;
} state_t;

static state_t S;
static state_t undo[UNDOS];
static int nundo;

static void save(void)
{
	if (nundo == UNDOS) {
		memmove(undo, undo + 1, sizeof(state_t) * (UNDOS - 1));	/* drop the oldest */
		nundo--;
	}
	undo[nundo++] = S;
}

void pt_deal(uint32_t seed, int draw3)
{
	uint8_t deck[52];
	uint32_t x = seed ? seed : 1;
	int i, j, k = 0;
	for (i = 0; i < 52; ++i)
		deck[i] = (uint8_t)i;
	for (i = 51; i > 0; --i) {
		uint8_t t;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		j = (int)(x % (uint32_t)(i + 1));
		t = deck[i];
		deck[i] = deck[j];
		deck[j] = t;
	}
	memset(&S, 0, sizeof(S));
	S.draw3 = (uint8_t)(draw3 != 0);
	for (i = 0; i < 7; ++i) {
		pile_t *p = &S.p[PT_TAB + i];
		for (j = 0; j <= i; ++j)
			p->c[p->n++] = deck[k++];
		p->down = (uint8_t)i;
	}
	while (k < 52)
		S.p[PT_STOCK].c[S.p[PT_STOCK].n++] = deck[k++];
	nundo = 0;
}

void pt_set_draw3(int d) { S.draw3 = (uint8_t)(d != 0); }
int pt_draw3(void) { return S.draw3; }
int pt_count(int p) { return S.p[p].n; }
int pt_card(int p, int i) { return S.p[p].c[i]; }
int pt_down(int p) { return S.p[p].down; }
int pt_moves(void) { return S.moves; }

int pt_won(void)
{
	return S.p[PT_FOUND].n + S.p[PT_FOUND + 1].n + S.p[PT_FOUND + 2].n + S.p[PT_FOUND + 3].n == 52;
}

void pt_set(int p, const uint8_t *cards, int n, int down)
{
	memcpy(S.p[p].c, cards, (size_t)n);
	S.p[p].n = (uint8_t)n;
	S.p[p].down = (uint8_t)down;
}

int pt_turn(void)
{
	pile_t *st = &S.p[PT_STOCK], *w = &S.p[PT_WASTE];
	int k;
	if (!st->n && !w->n)
		return -1;
	save();
	if (st->n) {
		for (k = 0; k < (S.draw3 ? 3 : 1) && st->n; ++k)
			w->c[w->n++] = st->c[--st->n];
	} else {
		/* the waste turned back over to be the stock */
		while (w->n)
			st->c[st->n++] = w->c[--w->n];
	}
	S.moves++;
	return 0;
}

int pt_can(int from, int i, int to)
{
	pile_t *f = &S.p[from], *t = &S.p[to];
	int c, top;
	if (from == to || from == PT_STOCK || to == PT_STOCK || to == PT_WASTE)
		return 0;
	if (i < 0 || i >= f->n || i < f->down)
		return 0;
	if (from < PT_TAB && i != f->n - 1)
		return 0;		/* the waste and foundations give their top card only */
	c = f->c[i];
	if (to < PT_TAB) {
		/* a foundation: one card, ace first, then up in suit */
		if (i != f->n - 1)
			return 0;
		if (!t->n)
			return PT_RANK(c) == 1;
		top = t->c[t->n - 1];
		return PT_SUIT(top) == PT_SUIT(c) && PT_RANK(c) == PT_RANK(top) + 1;
	}
	/* a column: a king on a space, else down in alternate colours */
	if (!t->n)
		return PT_RANK(c) == 13;
	top = t->c[t->n - 1];
	return PT_RED(top) != PT_RED(c) && PT_RANK(c) == PT_RANK(top) - 1;
}

int pt_move(int from, int i, int to)
{
	pile_t *f = &S.p[from], *t = &S.p[to];
	int k;
	if (!pt_can(from, i, to))
		return -1;
	save();
	for (k = i; k < f->n; ++k)
		t->c[t->n++] = f->c[k];
	f->n = (uint8_t)i;
	/* the card underneath turns over */
	if (from >= PT_TAB && f->n && f->down >= f->n)
		f->down = (uint8_t)(f->n - 1);
	S.moves++;
	return 0;
}

int pt_best(int from, int i)
{
	int to;
	for (to = PT_FOUND; to < PT_FOUND + 4; ++to)
		if (pt_can(from, i, to))
			return to;
	/* a column with cards before an empty one (a king to a space only
	 * when it is not already at the bottom of its column) */
	for (to = PT_TAB; to < PT_TAB + 7; ++to)
		if (S.p[to].n && pt_can(from, i, to))
			return to;
	if (!(from >= PT_TAB && i == 0))
		for (to = PT_TAB; to < PT_TAB + 7; ++to)
			if (!S.p[to].n && pt_can(from, i, to))
				return to;
	return -1;
}

int pt_finish(void)
{
	int p, moved = 0, any = 1;
	if (S.p[PT_STOCK].n || S.p[PT_WASTE].n)
		return 0;
	for (p = PT_TAB; p < PT_TAB + 7; ++p)
		if (S.p[p].down)
			return 0;
	while (any) {
		any = 0;
		for (p = PT_TAB; p < PT_TAB + 7; ++p) {
			int f;
			if (!S.p[p].n)
				continue;
			for (f = PT_FOUND; f < PT_FOUND + 4; ++f)
				if (pt_move(p, S.p[p].n - 1, f) == 0) {
					moved++;
					any = 1;
					break;
				}
		}
	}
	return moved;
}

int pt_undo(void)
{
	if (!nundo)
		return -1;
	S = undo[--nundo];
	return 0;
}
