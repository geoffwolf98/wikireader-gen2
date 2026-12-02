/* gamestest: every Untangle and Net puzzle made can be solved, and starts
 * unsolved.  Includes games.c to reach its state. */
#include <stdio.h>
#include "../src/games.c"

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
	printf("%s (mean crossings %d, untangle solved by touch %d/600)\n", bad ? "FAIL" : "ok", crosses / 3000, uwon);
	return bad != 0;
}
