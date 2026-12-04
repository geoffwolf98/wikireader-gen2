/* gamestest: every Untangle and Net puzzle made can be solved, and starts
 * unsolved.  Includes games.c to reach its state. */
#include <stdio.h>
#include <stdlib.h>
#include "../src/games.c"

/* the platform, as far as games.c needs it */
static uint32_t fake_ms;
uint32_t plat_ms(void) { return fake_ms += 7; }
void plat_keepalive(void) {}
int plat_save(const char *name, const void *data, uint32_t len) { return 0; }
int plat_load_max(const char *name, uint32_t max, uint8_t **data, uint32_t *len) { return -1; }
void bd_invalidate(void) {}
static int presents;
void plat_present(const uint8_t *fb) { presents++; }
void *zw_calloc(size_t n) { return calloc(1, n); }
void zw_free(void *p) { free(p); }

int main(void)
{
	int seed, lv, bad = 0, crosses = 0, uwon = 0;
	for (seed = 1; seed <= 1000; ++seed)
		for (lv = 0; lv < 3; ++lv) {
			int i, n;
			games_open((uint32_t)seed * 2654435761u);
			start(GM_UNTANGLE, lv);
			if (G.cross == 0) { printf("untangle seed %d lv %d starts solved\n", seed, lv); bad++; }
			for (i = 0; i < G.n; ++i)
				if (!G.ne) bad++;
			crosses += G.cross;
			memcpy(G.vx, G.sx, sizeof(G.vx));
			memcpy(G.vy, G.sy, sizeof(G.vy));
			if (ut_count()) { printf("untangle seed %d lv %d: solution crosses\n", seed, lv); bad++; }
			start(GM_NET, lv);
			n = G.w * G.h;
			if (net_light()) { printf("net seed %d lv %d starts solved\n", seed, lv); bad++; }
			memcpy(G.tile, G.sol, sizeof(G.tile));
			for (i = 0; i < n; ++i)
				if (!G.tile[i]) { printf("net seed %d: empty tile\n", seed); bad++; }
			if (!net_light()) { printf("net seed %d lv %d: solution not solved\n", seed, lv); bad++; }
		}
	/* solve through the touch interface */
	for (seed = 1; seed <= 200; ++seed)
		for (lv = 0; lv < 3; ++lv) {
			int i, n;
			int16_t tx[UT_MAX], ty[UT_MAX];
			games_open((uint32_t)seed * 40503u);
			start(GM_UNTANGLE, lv);
			memcpy(tx, G.sx, sizeof(tx));
			memcpy(ty, G.sy, sizeof(ty));
			for (i = 0; i < G.n; ++i) {
				/* grab the point exactly; skip if another sits closer */
				games_touch(GT_DOWN, G.vx[i], G.vy[i], 0);
				if (G.drag != i) { games_touch(GT_UP, G.vx[i], G.vy[i], 0); continue; }
				games_touch(GT_MOVE, tx[i], ty[i], 10);
				games_touch(GT_UP, tx[i], ty[i], 20);
			}
			if (G.won) uwon++; else if (!G.cross) bad++;
			start(GM_NET, lv);
			n = G.w * G.h;
			for (i = 0; i < n; ++i) {
				int x = G.ox + (i % G.w) * G.cs + G.cs / 2, y = G.oy + (i / G.w) * G.cs + G.cs / 2;
				int k = 0;
				while (G.tile[i] != G.sol[i] && k++ < 4) {
					games_touch(GT_DOWN, x, y, 0);
					games_touch(GT_UP, x, y, 50);
				}
			}
			if (!G.won) { printf("net ui seed %d lv %d not won\n", seed, lv); bad++; }
			/* a hold locks; a tap on a locked tile does nothing */
			start(GM_NET, lv);
			{
				int x = G.ox + G.cs / 2, y = G.oy + G.cs / 2, t = G.tile[0];
				games_touch(GT_DOWN, x, y, 1000);
				games_tick(1600);
				games_touch(GT_UP, x, y, 1700);
				games_touch(GT_DOWN, x, y, 2000);
				games_touch(GT_UP, x, y, 2050);
				if (!G.lock[0] || G.tile[0] != t) { printf("lock failed\n"); bad++; }
			}
		}
	/* chess through the touch interface */
	{
		static uint8_t fb[SCREEN_H * SCREEN_STRIDE];
		int k;
		games_open(12345);
		start(GM_CHESS, 0);
		games_draw(fb);
		/* e2-e4 by two taps, then the reply */
		games_touch(GT_DOWN, 4 * SQ + 13, 6 * SQ + 13, 0);
		games_touch(GT_UP, 4 * SQ + 13, 6 * SQ + 13, 10);
		games_touch(GT_DOWN, 4 * SQ + 13, 4 * SQ + 13, 20);
		games_touch(GT_UP, 4 * SQ + 13, 4 * SQ + 13, 30);
		if (G.ch_think != 1 || ch_plies() != 1) { printf("chess: move not made\n"); bad++; }
		games_draw(fb);
		games_tick(100);
		if (G.ch_think || ch_plies() != 2) { printf("chess: no reply\n"); bad++; }
		/* a drag: g1 to f3 */
		games_touch(GT_DOWN, 6 * SQ + 13, 7 * SQ + 13, 0);
		games_touch(GT_MOVE, 5 * SQ + 13, 6 * SQ + 13, 10);
		games_touch(GT_UP, 5 * SQ + 13, 5 * SQ + 13, 20);
		if (ch_plies() != 3) { printf("chess: drag move not made\n"); bad++; }
		games_draw(fb);
		games_tick(200);
		/* mate in one by tapping: Qh5xf7 */
		ch_set_fen("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 0 1");
		ch_refresh();
		G.ch_think = 0;
		games_touch(GT_DOWN, 7 * SQ + 13, 3 * SQ + 13, 0);
		games_touch(GT_UP, 7 * SQ + 13, 3 * SQ + 13, 10);
		games_touch(GT_DOWN, 5 * SQ + 13, 1 * SQ + 13, 20);
		games_touch(GT_UP, 5 * SQ + 13, 1 * SQ + 13, 30);
		games_draw(fb);
		if (G.ch_status != CH_MATE || G.ch_think) { printf("chess: mate not seen\n"); bad++; }
		if (getenv("SHOT")) { FILE *f = fopen(getenv("SHOT"), "wb"); fprintf(f, "P4\n256 208\n"); fwrite(fb, 1, sizeof(fb), f); fclose(f); }
		/* a move after mate does nothing; Undo takes the mate back */
		games_touch(GT_DOWN, 0 * SQ + 13, 6 * SQ + 13, 0);
		games_touch(GT_UP, 0 * SQ + 13, 6 * SQ + 13, 10);
		if (G.ch_sel != -1) { printf("chess: played on after mate\n"); bad++; }
		games_touch(GT_DOWN, PANEL_X + 10, PB_H + 10, 0);
		games_touch(GT_UP, PANEL_X + 10, PB_H + 10, 10);
		if (G.ch_status != CH_PLAYING || ch_side() != CH_WHITE) { printf("chess: undo after mate\n"); bad++; }
		/* Swap: you play Black, the WikiReader opens; once only */
		start(GM_CHESS, 1);
		ch_start();
		games_draw(fb);
		games_touch(GT_DOWN, PANEL_X + 10, 3 * PB_H + 10, 0);
		games_touch(GT_UP, PANEL_X + 10, 3 * PB_H + 10, 10);
		if (G.ch_human != CH_BLACK || G.ch_think != 1) { printf("chess: swap\n"); bad++; }
		games_draw(fb);
		games_tick(0);
		if (ch_plies() != 1 || ch_side() != CH_BLACK || ch_can_swap()) { printf("chess: swap opening\n"); bad++; }
		/* the board is turned: e7 (Black's pawn) is near the bottom */
		if (sq_at(3 * SQ + 13, 6 * SQ + 13) != 52) { printf("chess: flip %d\n", sq_at(3 * SQ + 13, 6 * SQ + 13)); bad++; }
		/* a hint: thinks, then selects a black piece and marks its square */
		games_touch(GT_DOWN, PANEL_X + 10, 3 * PB_H + 10, 0);
		games_touch(GT_UP, PANEL_X + 10, 3 * PB_H + 10, 10);
		if (G.ch_think != 1 || !G.ch_hinting) { printf("chess: hint not asked\n"); bad++; }
		presents = 0;
		games_draw(fb);
		games_tick(0);
		if (!G.ch_hint || G.ch_sel != CH_FROM(G.ch_hint) || ch_plies() != 1 || G.ch_hints != 1)
			{ printf("chess: hint not shown\n"); bad++; }
		if (CH_COLOUR(ch_piece(G.ch_sel)) != CH_BLACK) { printf("chess: hint for the wrong side\n"); bad++; }
		/* play the hint by tapping its square */
		{
			int to = CH_TO(G.ch_hint);
			games_draw(fb);
			games_touch(GT_DOWN, sq_x(to) + 13, sq_y(to) + 13, 0);
			games_touch(GT_UP, sq_x(to) + 13, sq_y(to) + 13, 10);
			if (ch_plies() != 2 || G.ch_hint) { printf("chess: hint move not played\n"); bad++; }
			games_draw(fb);
			games_tick(0);
		}
		/* the move list opens from "Mv", closes with a tap */
		games_touch(GT_DOWN, PANEL_X + 10, SCREEN_H - 6, 0);
		games_touch(GT_UP, PANEL_X + 10, SCREEN_H - 6, 10);
		if (!G.ch_list || ch_nsan != 3 || ch_plies() != 3) { printf("chess: move list %d\n", ch_nsan); bad++; }
		games_draw(fb);
		if (getenv("SHOT2")) { FILE *f = fopen(getenv("SHOT2"), "wb"); fprintf(f, "P4\n256 208\n"); fwrite(fb, 1, sizeof(fb), f); fclose(f); }
		games_touch(GT_DOWN, 60, 100, 0);
		games_touch(GT_UP, 60, 100, 10);
		if (G.ch_list) { printf("chess: move list did not close\n"); bad++; }
		/* timing: the WikiReader's replies are timed */
		if (!ch_mknown[0] || ch_mknown[1] || !ch_mknown[2] || !ch_mnodes[0]) { printf("chess: move timing\n"); bad++; }
		/* promotion: a choice; pick the knight (it gives check) */
		start(GM_CHESS, 0);
		ch_start();
		ch_set_fen("8/1P3k2/8/8/8/8/8/4K3 w - - 0 1");
		ch_refresh();
		games_touch(GT_DOWN, 1 * SQ + 13, 1 * SQ + 13, 0);
		games_touch(GT_UP, 1 * SQ + 13, 1 * SQ + 13, 10);
		games_touch(GT_DOWN, 1 * SQ + 13, 0 * SQ + 13, 20);
		games_touch(GT_UP, 1 * SQ + 13, 0 * SQ + 13, 30);
		if (!G.ch_promo || ch_plies() != 0) { printf("chess: no promotion choice\n"); bad++; }
		games_draw(fb);
		if (getenv("SHOT3")) { FILE *f = fopen(getenv("SHOT3"), "wb"); fprintf(f, "P4\n256 208\n"); fwrite(fb, 1, sizeof(fb), f); fclose(f); }
		games_touch(GT_DOWN, PR_X + 2 + 3 * SQ + 13, PR_Y + 30, 40);
		games_touch(GT_UP, PR_X + 2 + 3 * SQ + 13, PR_Y + 30, 50);
		if (G.ch_promo || ch_piece(57) != (CH_WHITE | CH_N)) { printf("chess: underpromotion %d\n", ch_piece(57)); bad++; }
		/* engine against engine through ch_tick until the game ends */
		start(GM_CHESS, 0);
		ch_start();
		for (k = 0; k < 400 && G.ch_status == CH_PLAYING; ++k) {
			int lv = G.level[GM_CHESS];
			ch_move_t m = ch_think(2, 3000, 100000, NULL, NULL, NULL, NULL, NULL);
			(void)lv;
			ch_play(m);
			ch_refresh();
			G.ch_think = G.ch_status == CH_PLAYING;
			games_draw(fb);
			games_tick(0);
		}
		if (G.ch_status == CH_PLAYING) { printf("chess: game did not end\n"); bad++; }
	}
	/* Reversi through the touch interface */
	{
		static uint8_t fb[SCREEN_H * SCREEN_STRIDE];
		int k, sq;
		games_open(777);
		start(GM_REVERSI, 0);
		games_draw(fb);
		if (G.rv_nleg != 4) { printf("reversi: %d opening moves\n", G.rv_nleg); bad++; }
		sq = G.rv_leg[0];
		games_touch(GT_DOWN, (sq & 7) * SQ + 13, (sq >> 3) * SQ + 13, 0);
		games_touch(GT_UP, (sq & 7) * SQ + 13, (sq >> 3) * SQ + 13, 10);
		if (rv_moves() != 1 || G.rv_think != 1) { printf("reversi: move not made\n"); bad++; }
		games_draw(fb);
		games_tick(0);
		if (rv_moves() != 2 || rv_side() != RV_BLACK || G.rv_think) { printf("reversi: no reply\n"); bad++; }
		/* Undo: back to the start */
		games_touch(GT_DOWN, PANEL_X + 10, PB_H + 10, 0);
		games_touch(GT_UP, PANEL_X + 10, PB_H + 10, 10);
		if (rv_moves() != 0 || rv_count(RV_BLACK) != 2) { printf("reversi: undo %d\n", rv_moves()); bad++; }
		/* a whole game: you play the first move each time */
		for (k = 0; k < 200 && !rv_over(); ++k) {
			games_draw(fb);
			if (G.rv_think) {
				games_draw(fb);
				games_tick(0);
				continue;
			}
			if (!G.rv_nleg) { printf("reversi: your turn with no moves\n"); bad++; break; }
			sq = G.rv_leg[0];
			games_touch(GT_DOWN, (sq & 7) * SQ + 13, (sq >> 3) * SQ + 13, 0);
			games_touch(GT_UP, (sq & 7) * SQ + 13, (sq >> 3) * SQ + 13, 10);
		}
		games_draw(fb);
		if (!rv_over()) { printf("reversi: game did not end\n"); bad++; }
		if (getenv("SHOT4")) { FILE *f = fopen(getenv("SHOT4"), "wb"); fprintf(f, "P4\n256 208\n"); fwrite(fb, 1, sizeof(fb), f); fclose(f); }
	}
	/* Patience through the touch interface */
	{
		static uint8_t fb[SCREEN_H * SCREEN_STRIDE];
		static const uint8_t none[1] = { 0 };
		uint8_t a[4];
		int p, ys[52], n;
#define TAP(x, y) do { games_touch(GT_DOWN, (x), (y), 0); games_touch(GT_UP, (x), (y), 10); } while (0)
		games_open(4242);
		start(GM_PATIENCE, 0);
		games_draw(fb);
		TAP(18, 20);			/* the stock */
		if (pt_count(PT_WASTE) != 1 || pt_moves() != 1) { printf("patience: stock\n"); bad++; }
		TAP(18, 200);			/* Undo */
		if (pt_count(PT_WASTE) != 0 || pt_moves() != 0) { printf("patience: undo\n"); bad++; }
		/* set a position: an ace in the waste, a red 8 on column 1, a
		 * black 7 on column 2 */
		for (p = 0; p < PT_PILES; ++p)
			pt_set(p, none, 0, 0);
		a[0] = 13 + 0;			/* ace of hearts */
		pt_set(PT_WASTE, a, 1, 0);
		a[0] = 13 + 7; pt_set(PT_TAB + 1, a, 1, 0);	/* 8 of hearts */
		a[0] = 26 + 6; pt_set(PT_TAB + 2, a, 1, 0);	/* 7 of clubs */
		a[0] = 13 + 1; pt_set(PT_TAB + 3, a, 1, 0);	/* 2 of hearts */
		a[0] = 4; a[1] = 5; pt_set(PT_TAB + 6, a, 2, 1);	/* one face down: no finishing */
		games_draw(fb);
		/* the ace: tap, tap again: to a foundation */
		TAP(PW_X + 10, 20);
		if (G.pt_sel != PT_WASTE) { printf("patience: waste not picked up\n"); bad++; }
		TAP(PW_X + 10, 20);
		if (pt_count(PT_FOUND) != 1 || G.pt_sel != -1) { printf("patience: ace not sent up\n"); bad++; }
		/* the 7 onto the 8: tap it, tap the column */
		TAP(PC_X(2) + 16, PC_TAB + 20);
		TAP(PC_X(1) + 16, PC_TAB + 20);
		n = pc_layout(1, ys);
		if (n != 2 || pt_count(PT_TAB + 2) != 0) { printf("patience: 7 not moved (%d)\n", n); bad++; }
		/* the last move undone */
		TAP(18, 200);
		if (pt_count(PT_TAB + 2) != 1) { printf("patience: undo move\n"); bad++; }
		/* a won game: the two of hearts finishes... set all but the last
		 * card up, then the win screen and RANDOM for a new deal */
		for (p = 0; p < PT_PILES; ++p)
			pt_set(p, none, 0, 0);
		{
			uint8_t f[13];
			int s2, r;
			for (s2 = 0; s2 < 4; ++s2) {
				for (r = 0; r < 13; ++r)
					f[r] = (uint8_t)(s2 * 13 + r);
				pt_set(PT_FOUND + s2, f, s2 == 3 ? 12 : 13, 0);
			}
			f[0] = 3 * 13 + 12;	/* king of diamonds */
			pt_set(PT_TAB, f, 1, 0);
		}
		TAP(PC_X(0) + 16, PC_TAB + 20);
		TAP(PC_X(0) + 16, PC_TAB + 20);
		games_draw(fb);
		if (!pt_won()) { printf("patience: not won\n"); bad++; }
		if (getenv("SHOT5")) { FILE *f = fopen(getenv("SHOT5"), "wb"); fprintf(f, "P4\n256 208\n"); fwrite(fb, 1, sizeof(fb), f); fclose(f); }
		games_button(BTN_RANDOM);
		if (pt_won() || pt_count(PT_STOCK) != 24) { printf("patience: no new deal after a win\n"); bad++; }
		/* in a game RANDOM needs pressing twice */
		TAP(18, 20);
		games_button(BTN_RANDOM);
		if (!G.pt_armed || pt_moves() != 1) { printf("patience: RANDOM not guarded\n"); bad++; }
		games_button(BTN_RANDOM);
		if (pt_moves() != 0) { printf("patience: second RANDOM no deal\n"); bad++; }
	}
	printf("%s (mean crossings %d, untangle solved by touch %d/600)\n", bad ? "FAIL" : "ok", crosses / 3000, uwon);
	return bad != 0;
}
