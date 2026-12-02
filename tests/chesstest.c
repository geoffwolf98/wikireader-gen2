/* chesstest: move generation checked by perft against the published
 * counts for the standard test positions, then engine sanity checks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "chess.h"

void *zw_calloc(size_t n) { return calloc(1, n); }

static int bad;

static void perft(const char *fen, int depth, uint32_t want)
{
	uint32_t got;
	ch_set_fen(fen);
	got = ch_perft(depth);
	if (got != want) {
		printf("FAIL perft %d %s: %u want %u\n", depth, fen, (unsigned)got, (unsigned)want);
		bad++;
	}
}

static uint32_t clk(void) { return (uint32_t)(clock() * 1000.0 / CLOCKS_PER_SEC); }

static ch_move_t mv(const char *s)
{
	int f = (s[0] - 'a') + (s[1] - '1') * 8, t = (s[2] - 'a') + (s[3] - '1') * 8;
	int pr = s[4] == 'q' ? CH_Q : s[4] == 'r' ? CH_R : s[4] == 'b' ? CH_B : s[4] == 'n' ? CH_N : 0;
	return CH_MOVE(f, t, pr);
}

static void name(ch_move_t m, char *o)
{
	o[0] = (char)('a' + CH_FROM(m) % 8); o[1] = (char)('1' + CH_FROM(m) / 8);
	o[2] = (char)('a' + CH_TO(m) % 8); o[3] = (char)('1' + CH_TO(m) / 8);
	o[4] = CH_PROMO(m) ? "  nbrq"[CH_PROMO(m)] : 0; o[5] = 0;
}

/* the engine finds the expected move */
static void best(const char *fen, int depth, const char *want)
{
	char o[8];
	int sc, d;
	uint32_t n;
	ch_move_t m;
	ch_set_fen(fen);
	m = ch_think(depth, 50000000, 100000, NULL, NULL, &sc, &d, &n);
	name(m, o);
	if (strcmp(o, want)) {
		printf("FAIL best %s: %s (score %d depth %d) want %s\n", fen, o, sc, d, want);
		bad++;
	}
}

int main(int argc, char **argv)
{
	const char *start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
	const char *kiwi = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
	const char *p3 = "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
	const char *p4 = "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
	const char *p5 = "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8";
	int quick = argc > 1 && !strcmp(argv[1], "-q");
	ch_init();
	perft(start, 1, 20); perft(start, 2, 400); perft(start, 3, 8902); perft(start, 4, 197281);
	if (!quick) perft(start, 5, 4865609);
	perft(kiwi, 1, 48); perft(kiwi, 2, 2039); perft(kiwi, 3, 97862);
	if (!quick) perft(kiwi, 4, 4085603);
	perft(p3, 1, 14); perft(p3, 2, 191); perft(p3, 3, 2812); perft(p3, 4, 43238); perft(p3, 5, 674624);
	perft(p4, 1, 6); perft(p4, 2, 264); perft(p4, 3, 9467);
	if (!quick) perft(p4, 4, 422333);
	perft(p5, 1, 44); perft(p5, 2, 1486); perft(p5, 3, 62379);
	if (!quick) perft(p5, 4, 2103487);
	printf("perft %s\n", bad ? "FAIL" : "ok");
	/* play, undo, status */
	ch_new();
	if (ch_play(mv("e2e4")) || ch_play(mv("e7e5")) || ch_play(mv("d1h5")) || ch_play(mv("b8c6")) ||
	    ch_play(mv("f1c4")) || ch_play(mv("g8f6")) || ch_play(mv("h5f7")))
		{ printf("FAIL scholar's mate moves\n"); bad++; }
	if (ch_status() != CH_MATE) { printf("FAIL mate not seen\n"); bad++; }
	if (ch_play(mv("e2e5")) == 0) { printf("FAIL illegal move taken\n"); bad++; }
	ch_undo();
	if (ch_status() != CH_PLAYING || ch_plies() != 6) { printf("FAIL undo\n"); bad++; }
	ch_set_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
	if (ch_status() != CH_STALEMATE) { printf("FAIL stalemate\n"); bad++; }
	ch_set_fen("8/8/4k3/8/8/3NK3/8/8 w - - 0 1");
	if (ch_status() != CH_DRAWMAT) { printf("FAIL insufficient material\n"); bad++; }
	ch_new();
	{
		const char *seq[] = { "g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8" };
		int i;
		for (i = 0; i < 8; ++i)
			ch_play(mv(seq[i]));
		if (ch_status() != CH_DRAWREP) { printf("FAIL repetition\n"); bad++; }
	}
	/* tactics */
	best("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", 4, "a1a8");		/* back rank mate */
	best("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 0 1", 3, "h5f7");	/* mate */
	best("4k3/8/8/3q4/8/8/3R4/3RK3 w - - 0 1", 3, "d2d5");			/* win the queen */
	best("kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1", 4, "a1a6");			/* Morphy: mate in 2 */
	/* notation: Morphy's Opera game (castling long, Nbd7, checks, mate) */
	{
		static const char *uci[] = { "e2e4", "e7e5", "g1f3", "d7d6", "d2d4", "c8g4", "d4e5", "g4f3",
			"d1f3", "d6e5", "f1c4", "g8f6", "f3b3", "d8e7", "b1c3", "c7c6", "c1g5", "b7b5",
			"c3b5", "c6b5", "c4b5", "b8d7", "e1c1", "a8d8", "d1d7", "d8d7", "h1d1", "e7e6",
			"b5d7", "f6d7", "b3b8", "d7b8", "d1d8" };
		static const char *want = "e4 e5 Nf3 d6 d4 Bg4 dxe5 Bxf3 Qxf3 dxe5 Bc4 Nf6 Qb3 Qe7 "
			"Nc3 c6 Bg5 b5 Nxb5 cxb5 Bxb5+ Nbd7 O-O-O Rd8 Rxd7 Rxd7 Rd1 Qe6 Bxd7+ Nxd7 Qb8+ Nxb8 Rd8#";
		static char sl[64][8];
		char got[512] = "";
		int i, n;
		ch_new();
		for (i = 0; i < 33; ++i)
			if (ch_play(mv(uci[i]))) { printf("FAIL opera move %d %s\n", i, uci[i]); bad++; break; }
		n = ch_san_list(sl, 64);
		for (i = 0; i < n; ++i) { if (i) strcat(got, " "); strcat(got, sl[i]); }
		if (strcmp(got, want)) { printf("FAIL san:\n got  %s\n want %s\n", got, want); bad++; }
		if (ch_status() != CH_MATE || ch_plies() != 33) { printf("FAIL san list changed the game\n"); bad++; }
		/* en passant, promotion with check, rank disambiguation, short castling */
		ch_set_fen("1k6/4P3/8/3pP3/R7/8/8/R3K2R w K d6 0 1");
		ch_play(mv("e5d6")); ch_play(mv("b8b7")); ch_play(mv("e7e8q")); ch_play(mv("b7b6"));
		ch_play(mv("a4a2")); ch_play(mv("b6c5")); ch_play(mv("e1g1"));
		n = ch_san_list(sl, 64);
		got[0] = 0;
		for (i = 0; i < n; ++i) { if (i) strcat(got, " "); strcat(got, sl[i]); }
		if (strcmp(got, "exd6 Kb7 e8=Q Kb6 R4a2 Kc5 O-O")) { printf("FAIL san 2: %s\n", got); bad++; }
	}
	/* the length cap ends the game as a draw: knights wander (the
	 * repetition and 50 move rules are not checked by ch_play) */
	{
		int i, ok = 1;
		ch_new();
		for (i = 0; i < CH_MAX_PLIES && ok; ++i) {
			static const char *seq[] = { "g1f3", "g8f6", "f3g1", "f6g8" };
			ok = ch_play(mv(seq[i & 3])) == 0;
		}
		if (!ok || ch_status() != CH_DRAWLONG || ch_play(mv("g1f3")) == 0) {
			printf("FAIL length cap (%d plies, status %d)\n", ch_plies(), ch_status());
			bad++;
		}
	}
	/* speed: the starting position */
	{
		int sc, d;
		uint32_t n, t = clk();
		ch_new();
		ch_think(64, 300000, 100000, NULL, NULL, &sc, &d, &n);
		printf("search: %u nodes, depth %d, %u ms on this PC\n", (unsigned)n, d, (unsigned)(clk() - t));
	}
	printf("%s\n", bad ? "FAIL" : "ok");
	return bad != 0;
}
