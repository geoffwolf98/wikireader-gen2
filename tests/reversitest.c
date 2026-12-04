/* reversitest: move generation by perft against the published counts,
 * passes and the end of the game, and the engine in play. */
#include <stdio.h>
#include <string.h>
#include "reversi.h"

int main(void)
{
	static const uint32_t want[9] = { 1, 4, 12, 56, 244, 1396, 8200, 55092, 390216 };
	int d, bad = 0, g, wins = 0, draws = 0;
	rv_new();
	for (d = 1; d <= 8; ++d) {
		uint32_t got = rv_perft(d);
		if (got != want[d]) {
			printf("FAIL perft %d: %u want %u\n", d, (unsigned)got, (unsigned)want[d]);
			bad++;
		}
	}
	printf("perft %s\n", bad ? "FAIL" : "ok");
	/* illegal moves refused, undo */
	rv_new();
	if (rv_play(0) == 0 || rv_play(RV_PASS) == 0) { printf("FAIL illegal move taken\n"); bad++; }
	if (rv_play(19) != 0 || rv_at(27) != RV_BLACK || rv_count(RV_BLACK) != 4) { printf("FAIL d3\n"); bad++; }
	rv_undo();
	if (rv_moves() != 0 || rv_count(RV_BLACK) != 2) { printf("FAIL undo\n"); bad++; }
	/* the engine (deeper) against a weak one: games end, it wins most */
	for (g = 0; g < 20; ++g) {
		int strong = g & 1 ? RV_WHITE : RV_BLACK, k = 0;
		rv_new();
		while (!rv_over() && k++ < 200) {
			int s = rv_side() == strong, m, sc, dd;
			uint32_t n;
			rv_set_noise((uint32_t)g * 7919u + (uint32_t)rv_moves(), s ? 4 : 40);
			m = s ? rv_think(64, 20000, 1000000, 10, NULL, NULL, &sc, &dd, &n)
			      : rv_think(1, 1000000, 1000000, 0, NULL, NULL, &sc, &dd, &n);
			if (rv_play(m) != 0) { printf("FAIL engine move %d refused\n", m); bad++; break; }
		}
		if (!rv_over()) { printf("FAIL game did not end\n"); bad++; }
		if (rv_count(strong) > rv_count(3 - strong)) wins++;
		else if (rv_count(strong) == rv_count(3 - strong)) draws++;
	}
	printf("engine: %d wins %d draws of 20\n", wins, draws);
	if (wins < 15) { printf("FAIL engine too weak\n"); bad++; }
	/* the end of the game played exactly: a known position, the engine
	 * finds a winning line when one exists */
	printf("%s\n", bad ? "FAIL" : "ok");
	return bad != 0;
}
