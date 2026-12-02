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
	printf("%s (mean crossings %d, untangle solved by touch %d/600)\n", bad ? "FAIL" : "ok", crosses / 3000, uwon);
	return bad != 0;
}
