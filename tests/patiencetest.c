/* patiencetest: the Klondike rules. */
#include <stdio.h>
#include <string.h>
#include "patience.h"

#define C(s, r) ((uint8_t)((s) * 13 + (r) - 1))
enum { S, H, CL, D };
static int bad;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL %s\n", what); bad++; } }

static int all_cards_once(void)
{
	int seen[52] = { 0 }, p, i, n = 0;
	for (p = 0; p < PT_PILES; ++p)
		for (i = 0; i < pt_count(p); ++i) {
			seen[pt_card(p, i)]++;
			n++;
		}
	for (i = 0; i < 52; ++i)
		if (seen[i] != 1)
			return 0;
	return n == 52;
}

/* a greedy player: foundations, moves that turn a card over, then the
 * stock; returns 1 if it won */
static int greedy(void)
{
	int turns_without = 0, k;
	for (k = 0; k < 2000 && !pt_won(); ++k) {
		int p, done = 0;
		for (p = PT_WASTE; p < PT_PILES && !done; ++p) {
			int n = pt_count(p), f;
			if (!n || (p >= PT_FOUND && p < PT_TAB))
				continue;
			for (f = PT_FOUND; f < PT_FOUND + 4 && !done; ++f)
				if (pt_move(p, n - 1, f) == 0)
					done = 1;
		}
		for (p = PT_TAB; p < PT_PILES && !done; ++p) {
			int i = pt_down(p), to;
			if (i >= pt_count(p) || (i == 0 && PT_RANK(pt_card(p, 0)) == 13))
				continue;
			for (to = PT_TAB; to < PT_PILES && !done; ++to)
				if (pt_count(to) && pt_move(p, i, to) == 0)
					done = 1;
			if (!done && pt_down(p) > 0)
				for (to = PT_TAB; to < PT_PILES && !done; ++to)
					if (!pt_count(to) && pt_move(p, i, to) == 0)
						done = 1;
		}
		if (!done && pt_count(PT_WASTE)) {
			int to = pt_best(PT_WASTE, pt_count(PT_WASTE) - 1);
			if (to >= 0 && pt_move(PT_WASTE, pt_count(PT_WASTE) - 1, to) == 0)
				done = 1;
		}
		if (done) {
			turns_without = 0;
			pt_finish();
			continue;
		}
		if (pt_turn() != 0 || ++turns_without > 60)
			break;
	}
	return pt_won();
}

int main(void)
{
	int g, wins1 = 0, wins3 = 0;
	uint8_t a[13];
	/* the deal */
	pt_deal(12345, 0);
	check(all_cards_once(), "deal has every card once");
	check(pt_count(PT_STOCK) == 24 && pt_count(PT_TAB + 6) == 7 && pt_down(PT_TAB + 6) == 6, "deal shape");
	/* the stock: one at a time, then back */
	{
		int k;
		for (k = 0; k < 24; ++k)
			pt_turn();
		check(pt_count(PT_STOCK) == 0 && pt_count(PT_WASTE) == 24, "turn one at a time");
		pt_turn();
		check(pt_count(PT_STOCK) == 24 && pt_count(PT_WASTE) == 0, "waste back to stock");
		pt_set_draw3(1);
		pt_turn();
		check(pt_count(PT_WASTE) == 3, "turn three");
		check(all_cards_once(), "cards after turning");
		pt_undo();
		check(pt_count(PT_WASTE) == 0 && pt_count(PT_STOCK) == 24, "undo a turn");
	}
	/* the rules on set piles */
	{
		static const uint8_t empty[1] = { 0 };
		int p;
		for (p = 0; p < PT_PILES; ++p)
			pt_set(p, empty, 0, 0);
		a[0] = C(S, 9); a[1] = C(H, 8);
		pt_set(PT_TAB, a, 2, 1);
		a[0] = C(CL, 7);
		pt_set(PT_TAB + 1, a, 1, 0);
		check(pt_can(PT_TAB + 1, 0, PT_TAB), "black 7 on red 8");
		a[0] = C(D, 7);
		pt_set(PT_TAB + 1, a, 1, 0);
		check(!pt_can(PT_TAB + 1, 0, PT_TAB), "red 7 not on red 8");
		check(!pt_can(PT_TAB, 0, PT_TAB + 2), "face down card stays");
		a[0] = C(H, 13); a[1] = C(S, 12);
		pt_set(PT_TAB + 3, a, 2, 0);
		check(pt_can(PT_TAB + 3, 0, PT_TAB + 2), "king and its run to a space");
		check(!pt_can(PT_TAB + 3, 1, PT_TAB + 2), "queen not to a space");
		a[0] = C(H, 1);
		pt_set(PT_WASTE, a, 1, 0);
		check(pt_best(PT_WASTE, 0) == PT_FOUND, "ace to a foundation");
		pt_move(PT_WASTE, 0, PT_FOUND);
		a[0] = C(H, 2); a[1] = C(H, 3);
		pt_set(PT_TAB + 4, a, 2, 0);
		check(!pt_can(PT_TAB + 4, 0, PT_FOUND), "two cards not to a foundation");
		check(!pt_can(PT_TAB + 4, 1, PT_FOUND), "3 of hearts not on the ace");
		/* moving off a face down card turns it over */
		a[0] = C(S, 9); a[1] = C(H, 8);
		pt_set(PT_TAB, a, 2, 1);
		a[0] = C(CL, 9);
		pt_set(PT_TAB + 5, a, 1, 0);
		check(pt_move(PT_TAB, 1, PT_TAB + 5) == 0 && pt_down(PT_TAB) == 0, "card turned over");
		/* finishing: everything face up, stock and waste empty */
		for (p = 0; p < PT_PILES; ++p)
			pt_set(p, empty, 0, 0);
		{
			int s, r, k = 0;
			uint8_t col[7][13];
			int n[7] = { 0 };
			for (r = 13; r >= 1; --r)
				for (s = 0; s < 4; ++s) {
					col[k % 7][n[k % 7]++] = C(s, r);
					k++;
				}
			for (k = 0; k < 7; ++k)
				pt_set(PT_TAB + k, col[k], n[k], 0);
		}
		check(pt_finish() == 52 && pt_won(), "finish puts all 52 up");
	}
	/* a few hundred games by the greedy player: nothing lost or doubled */
	for (g = 1; g <= 300; ++g) {
		pt_deal((uint32_t)g * 2654435761u, 0);
		wins1 += greedy();
		if (!all_cards_once()) { printf("FAIL cards lost in game %d\n", g); bad++; break; }
		while (pt_undo() == 0)
			;
		if (!all_cards_once() || pt_count(PT_STOCK) != 24) { printf("FAIL undo all in game %d\n", g); bad++; break; }
		pt_deal((uint32_t)g * 40503u, 1);
		wins3 += greedy();
	}
	printf("greedy wins: draw 1 %d/300, draw 3 %d/300\n", wins1, wins3);
	check(wins1 > 10, "some draw-1 games won");
	printf("%s\n", bad ? "FAIL" : "ok");
	return bad != 0;
}
