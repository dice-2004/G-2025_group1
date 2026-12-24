// G2 エンジンのテスト用ツール
//
//   g2-test selftest [rule]      ランダムに打って戻す操作を繰り返し、差分更新が作り直しと一致するか
//   g2-test forbid <rule>        標準入力の各行 (黒から順の手 "x,y x,y ...") について、
//                                黒が打つと禁じ手になる空点を "x,y:F" 形式で出力 (Python 照合用)
//   g2-test bench [rule]         パターン表生成と着手/戻しの速度
//   g2-test timed <rule> <ms> [threads] 標準入力の各行を時間を決めて探索し "手 点 深さ ノード数 ms 理由" を出す
//   g2-test speed <rule> <depth> 標準入力の各行 (手順 "x,y x,y ...") を固定深さで探索し、ノード数・時間・nps を出す
//   g2-test features <rule>      標準入力の各行 "結果 x,y x,y ..." (結果は黒から見て 1/0/-1) の静かな局面ごとに
//                                評価の特徴量 (空点の線パターン数・Pattern4 数を手番側/相手側) を CSV で出す (tune_eval.py 用)
// rule は Gomocup 番号 (0/1/4) か class<check> (例 class7)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/board.h"
#include "../src/eval.h"
#include "../src/search.h"
#include "../src/dfpn.h"
#include "../src/tz.h"
#include "../src/vcf.h"
#include "../src/mc.h"

static Rule parse_rule(const char *s) {
    if (!s) return rule_from_gomocup(4);
    if (!strncmp(s, "class", 5)) return rule_from_class_check(atoi(s + 5));
    // 名前でも受ける (以前は atoi("renju") = 0 で自由ルールになっていた)
    if (!strcmp(s, "renju")) return rule_from_gomocup(4);
    if (!strcmp(s, "freestyle")) return rule_from_gomocup(0);
    if (!strcmp(s, "standard")) return rule_from_gomocup(1);
    return rule_from_gomocup(atoi(s));
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int random_empty_near(Board *b) {
    for (int tries = 0; tries < 1000; tries++) {
        int p;
        if (b->nmoves == 0) {
            p = to_pos(b->size / 2, b->size / 2);
        } else {
            int base = b->moves[rand() % b->nmoves];
            p = base + (rand() % 5 - 2) * STRIDE + (rand() % 5 - 2);
        }
        if (b->cell[p] == EMPTY) return p;
    }
    return -1;
}

static void apply_env_params(Rule rule);

static int selftest(Rule rule) {
    static Board b;
    pattern_init(&rule);
    apply_env_params(rule);   // G2_PARAMS で評価の重みを変えた盤の差分更新も確かめる
    int checks = 0;
    for (int game = 0; game < 300; game++) {
        board_init(&b, 15, &rule);
        int target = 20 + rand() % 120;
        while (b.nmoves < target) {
            int p = random_empty_near(&b);
            if (p < 0) break;
            board_move(&b, p);
            if (rand() % 4 == 0) {
                board_undo(&b);
                if (!board_verify(&b)) { printf("FAIL after undo (game %d, move %d)\n", game, b.nmoves); return 1; }
                board_move(&b, p);
            }
            if (!board_verify(&b)) { printf("FAIL after move (game %d, move %d)\n", game, b.nmoves); return 1; }
            checks++;
        }
        while (b.nmoves) board_undo(&b);
        if (!board_verify(&b)) { printf("FAIL after full undo (game %d)\n", game); return 1; }
    }
    printf("selftest OK (%d positions verified)\n", checks);
    return 0;
}

static int forbid(Rule rule) {
    static Board b;
    pattern_init(&rule);
    char line[8192];
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = strtok(line, " \t\r\n");
        while (s) {
            int x, y;
            if (sscanf(s, "%d,%d", &x, &y) == 2) board_move(&b, to_pos(x, y));
            s = strtok(NULL, " \t\r\n");
        }
        int first = 1;
        for (int y = 0; y < 15; y++) {
            for (int x = 0; x < 15; x++) {
                int p = to_pos(x, y);
                if (b.cell[p] == EMPTY && board_is_forbidden(&b, p)) {
                    printf("%s%d,%d", first ? "" : " ", x, y);
                    first = 0;
                }
            }
        }
        printf("\n");
    }
    return 0;
}

static int bench(Rule rule) {
    static Board b;
    double t0 = now_sec();
    pattern_init(&rule);
    double t1 = now_sec();
    long ops = 0;
    board_init(&b, 15, &rule);
    srand(1);
    double t2 = now_sec();
    while (now_sec() - t2 < 1.0) {
        board_init(&b, 15, &rule);
        for (int i = 0; i < 60; i++) {
            int p = random_empty_near(&b);
            if (p < 0) break;
            board_move(&b, p);
            ops++;
        }
        while (b.nmoves) { board_undo(&b); ops++; }
    }
    double t3 = now_sec();
    printf("pattern_init: %.3f s, move/undo: %.0f ops/s\n", t1 - t0, ops / (t3 - t2));
    return 0;
}

// 環境変数 G2_PARAMS="tz=1,tz_depth=2" で探索の値を変える (speed / timed)
static void apply_env_params(Rule rule) {
    const char *env = getenv("G2_PARAMS");
    if (!env) return;
    char buf[8192], *save = NULL;
    snprintf(buf, sizeof buf, "%s", env);
    for (char *t = strtok_r(buf, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
        char *eq = strchr(t, '=');
        if (!eq) continue;
        *eq = 0;
        if (!search_set_param(t, atol(eq + 1))) fprintf(stderr, "unknown param %s\n", t);
    }
    pattern_init(&rule);
}

// 固定深さの探索速度 (詰み探索は使わずに本探索だけを測る)
static int speed(Rule rule, int depth, int threads) {
    static Board b;
    char line[8192];
    long total_nodes = 0;
    double total_ms = 0;
    int npos = 0;
    pattern_init(&rule);
    search_set_param("vct_pct", 0);
    search_set_threads(threads);
    apply_env_params(rule);
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        if (!getenv("G2_KEEPGAME")) search_new_game();   // G2_KEEPGAME: 局面の間で対局の表 (履歴・案 SV の数) を消さない (1 局の続きの手のように)
        SearchLimits lim = {0};
        lim.max_depth = depth;
        if (getenv("G2_NODES")) lim.max_nodes = atol(getenv("G2_NODES")), lim.max_depth = 60;   // 決まったノード数で届いた深さを見る
        SearchResult r;
        double t0 = now_sec();
        search_root(&b, &lim, &r);
        double ms = (now_sec() - t0) * 1000;
        printf("pos %2d: move %d,%d score %6d depth %d nodes %9ld time %7.1f ms (%s)\n", npos, pos_x(r.move), pos_y(r.move),
               r.score, r.depth, r.nodes, ms, r.reason);
        total_nodes += r.nodes;
        total_ms += ms;
        npos++;
    }
    if (getenv("G2_RSSTAT")) {
        extern long rs_stat[16];
        printf("rs_stat:");
        for (int k = 0; k < 16; k++) printf(" %d=%ld", k, rs_stat[k]);
        extern long g_rx_stat;
        printf(" rx=%ld\n", g_rx_stat);
        extern long rs_etcs[8];
        if (rs_etcs[0]) printf("etc: checked %ld hit %ld hit-subtree %ld hit-fh %ld probes %ld found %ld checked-subtree %ld\n", rs_etcs[0], rs_etcs[1], rs_etcs[2], rs_etcs[3], rs_etcs[4], rs_etcs[5], rs_etcs[6]);
    }
    printf("total: %d positions, nodes %ld, time %.1f ms, nps %.0f\n", npos, total_nodes, total_ms,
           total_ms > 0 ? total_nodes / total_ms * 1000 : 0);
    {   // 案 SV (16.138): 確かめた数・外れ・確かめに使ったノード (全体のノードに含まれる)
        extern long g_sv_ver, g_sv_miss, g_sv_nodes;
        extern void rs_sv_dump(FILE *f);
        if (g_sv_ver && getenv("G2_SVDUMP")) rs_sv_dump(stdout);
        if (g_sv_ver) printf("sv: verified %ld miss %ld (%.2f%%) verify-nodes %ld (%.1f%% of nodes)\n", g_sv_ver, g_sv_miss, 100.0 * g_sv_miss / g_sv_ver, g_sv_nodes,
                             total_nodes ? 100.0 * g_sv_nodes / total_nodes : 0);
    }
    extern long nmp_stat[4];
    if (nmp_stat[0]) printf("nmp: want %ld safe %ld tried %ld cut %ld\n", nmp_stat[0], nmp_stat[1], nmp_stat[2], nmp_stat[3]);
    extern long tvct_stat[3];
    if (tvct_stat[0]) printf("tvct: calls %ld wins %ld fail-nodes %ld\n", tvct_stat[0], tvct_stat[1], tvct_stat[2]);
    if (getenv("G2_MVSTAT")) {
        extern long leaf_stat[4];
        printf("leaf: eval-leaves %ld no-b4 %ld\n", leaf_stat[0], leaf_stat[1]);
        extern long mv_stat[2][13][13], mv_cnt[2][13][13];

        long tot = 0;
        for (int i = 0; i < 2 * 169; i++) tot += ((long *)mv_stat)[i];
        for (int o = 0; o < 2; o++)
            for (int x = 0; x < 13; x++)
                for (int y = 0; y < 13; y++)
                    if (mv_stat[o][x][y] * 200 >= tot) printf("mv: thr=%d own=%d opp=%d %5.1f%% n=%ld avg=%.1f\n", o, x, y, 100.0 * mv_stat[o][x][y] / tot, mv_cnt[o][x][y], (double)mv_stat[o][x][y] / mv_cnt[o][x][y]);
    }
    extern long bd_stat[6];
    if (bd_stat[0] || bd_stat[4]) printf("bd: tests %ld ok %ld pruned %ld stones %ld def-tests %ld def-ok %ld\n", bd_stat[0], bd_stat[1], bd_stat[2], bd_stat[3], bd_stat[4], bd_stat[5]);
    extern long sing_stat[3];
    if (sing_stat[0]) printf("sing: tests %ld ext %ld mc %ld\n", sing_stat[0], sing_stat[1], sing_stat[2]);
    extern long l3x_stat[4];
    if (l3x_stat[0]) printf("l3x: nodes %ld checked %ld threat %ld ext %ld\n", l3x_stat[0], l3x_stat[1], l3x_stat[2], l3x_stat[3]);
    extern long vz_stat[6];
    if (vz_stat[0]) printf("vz: calls %ld vct %ld zone %ld moves %ld -> %ld root-cut %ld\n", vz_stat[0], vz_stat[1], vz_stat[2], vz_stat[3], vz_stat[4], vz_stat[5]);
    TzStats z = tz_stats();
    if (z.probes) printf("tz: probes %ld cache %ld replay %ld solves %ld found %ld\n", z.probes, z.cache_hits, z.replay_hits, z.solves, z.found);
    return 0;
}


// 脅威圏の健全性: 局面列 (1 行 1 局面) について tz_probe が圏を返したら、圏の外の空点 (自分の四・禁じ手を除く) に
// 打っても相手の VCF が残ることを tss_solve で確かめる
static int tzcheck(Rule rule) {
    static Board b;
    char line[8192];
    long probes = 0, zones = 0, cells = 0, outside = 0, bad = 0, unknown = 0, zsum = 0;
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        int mv[400], nmv = 0;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { mv[nmv++] = to_pos(x, y); s += k; }
        for (int i = 0; i < nmv; i++) {
            if (b.cell[mv[i]] != EMPTY) break;
            board_move(&b, mv[i]);
            if (board_last_move_wins(&b)) break;
            int me = board_side(&b), op = opp_color(me);
            if (b.p4cnt[op][P4_FIVE] || b.p4cnt[me][P4_FIVE]) continue;
            if (!tz_gate(&b, op)) continue;
            probes++;
            TzZone z;
            if (tz_probe(&b, 2000, &z) != 1) continue;
            zones++;
            zsum += z.n;
            static uint8_t in[NCELL];
            memset(in, 0, sizeof in);
            for (int j = 0; j < z.n; j++) in[z.cells[j]] = 1;
            for (int yy = 0; yy < 15; yy++)
                for (int xx = 0; xx < 15; xx++) {
                    int q = to_pos(xx, yy);
                    if (b.cell[q] != EMPTY) continue;
                    cells++;
                    if (in[q] || b.pat4[me][q] >= P4_BLOCK4) continue;
                    if (me == BLACK && rule_has_forbidden(&b.rule) && board_is_forbidden(&b, q)) continue;
                    if (!b.near[q] && (q % 7)) continue;   // 遠い点は一部だけ
                    outside++;
                    board_move(&b, q);
                    TssResult r;
                    tss_solve(&b, op, TSS_VCF, 40, 200000, &r);
                    board_undo(&b);
                    if (!r.win) {
                        if (r.aborted) unknown++;
                        else {
                            bad++;
                            if (bad <= 10) {
                                printf("BAD: move %d,%d outside zone breaks VCF. position:", xx, yy);
                                for (int t = 0; t < b.nmoves; t++) printf(" %d,%d", pos_x(b.moves[t]), pos_y(b.moves[t]));
                                printf("\n");
                            }
                        }
                    }
                }
        }
    }
    printf("tzcheck: probes %ld zones %ld avg_zone %.1f empty_cells %ld checked_outside %ld bad %ld unknown %ld\n", probes,
           zones, zones ? (double)zsum / zones : 0, cells, outside, bad, unknown);
    return bad > 0;
}

static void cell_features(const Board *b, int color, int *f) {
    // f[0..P_COUNT-1]: 線パターンの数、f[P_COUNT..]: Pattern4 の数 (評価と同じ補正)
    memset(f, 0, sizeof(int) * (P_COUNT + P4_COUNT));
    for (int y = 0; y < b->size; y++)
        for (int x = 0; x < b->size; x++) {
            int q = to_pos(x, y);
            if (b->cell[q] != EMPTY) continue;
            int p4 = eval_cell_class(&b->rule, color, b->pat[color][q]);
            if (p4 < 0) continue;
            f[P_COUNT + p4]++;
            for (int d = 0; d < 4; d++) f[b->pat[color][q][d]]++;
        }
}

static int features(Rule rule) {
    static Board b;
    char line[8192];
    int game = 0;
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        int moves[MAX_MOVES], n = 0, result, off;
        if (sscanf(line, "%d%n", &result, &off) != 1) continue;
        char *s = line + off;
        int x, y, k;
        while (n < MAX_MOVES && sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { moves[n++] = to_pos(x, y); s += k; }
        board_init(&b, 15, &rule);
        for (int i = 0; i < n; i++) {
            if (i >= 8 && i < n - 2) {
                int me = board_side(&b), op = opp_color(me);
                int quiet = !b.p4cnt[me][P4_FIVE] && !b.p4cnt[op][P4_FIVE] && !b.p4cnt[me][P4_FLEX4] && !b.p4cnt[op][P4_FLEX4];
                if (quiet) {
                    int f[2][P_COUNT + P4_COUNT];
                    cell_features(&b, me, f[0]);
                    cell_features(&b, op, f[1]);
                    int rs = me == BLACK ? result : -result;
                    printf("%d,%d,%d,%d", game, i, me, rs);
                    for (int c = 0; c < 2; c++)
                        for (int j = 0; j < P_COUNT + P4_COUNT; j++) printf(",%d", f[c][j]);
                    // 脅威のビット (手番側, 相手側)
                    int bits[2] = {eval_threat_bits(b.p4cnt[me]), eval_threat_bits(b.p4cnt[op])};
                    for (int c = 0; c < 2; c++)
                        for (int k = 0; k < THREAT_COUNT; k++) printf(",%d", bits[c] >> k & 1);
                    printf("\n");
                }
            }
            board_move(&b, moves[i]);
        }
        game++;
    }
    return 0;
}

// 各行の局面で、近くの空点に打った後の静的評価 (打った側から見た値) を良い順に出す (評価の確認用)
// 突き合わせ検査 (THINKING_LOG 15.85): 局面ごとに、空点の 4 方向合成の形 (pat4)・空点の値・候補 (near)・黒の禁じ手を出す。
// bench/xcheck/p4cmp.py が古典 Rapfi の TRACEBOARD と比べる。1 行 = 1 局面 ("x,y x,y ...")
static int p4dump(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        printf("P %d %d %d %d\n", b.nmoves, (int)b.vsum[BLACK], (int)b.vsum[WHITE], evaluate(&b));
        for (int c = BLACK; c <= WHITE; c++) {
            printf("C%d ", c);
            for (int yy = 0; yy < 15; yy++)
                for (int xx = 0; xx < 15; xx++) {
                    int q = to_pos(xx, yy);
                    if (b.cell[q] != EMPTY) { putchar('#'); continue; }
                    int p4 = b.pat4[c][q];
                    putchar(p4 ? 'A' + P4_FIVE - p4 : '.');
                }
            printf("\nV%d", c);
            for (int yy = 0; yy < 15; yy++)
                for (int xx = 0; xx < 15; xx++) {
                    int q = to_pos(xx, yy);
                    printf(" %d", b.cell[q] == EMPTY ? g_cell_value[c][b.pidx[c][q]] : 0);
                }
            printf("\n");
        }
        printf("N ");
        for (int yy = 0; yy < 15; yy++)
            for (int xx = 0; xx < 15; xx++) { int q = to_pos(xx, yy); putchar(b.cell[q] != EMPTY ? '#' : b.near[q] ? '*' : '.'); }
        printf("\nF ");
        for (int yy = 0; yy < 15; yy++)
            for (int xx = 0; xx < 15; xx++) { int q = to_pos(xx, yy); putchar(b.cell[q] != EMPTY ? '#' : board_is_forbidden(&b, q) ? 'X' : '.'); }
        printf("\n");
    }
    return 0;
}

static int evalmoves(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int mv[MAX_MOVES], val[MAX_MOVES], n = 0;
        for (int q = 0; q < NCELL; q++) {
            if (b.cell[q] != EMPTY || !b.near[q]) continue;
            board_move(&b, q);
            mv[n] = q;
            val[n++] = -evaluate(&b);
            board_undo(&b);
        }
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                if (val[j] > val[i]) { int t = val[i]; val[i] = val[j]; val[j] = t; t = mv[i]; mv[i] = mv[j]; mv[j] = t; }
        printf("static %d: vsum %d %d |", evaluate(&b), (int)b.vsum[board_side(&b)], (int)b.vsum[opp_color(board_side(&b))]);
        for (int i = 0; i < n && i < 15; i++) printf(" %d,%d=%d", pos_x(mv[i]), pos_y(mv[i]), val[i]);
        printf("\n");
    }
    return 0;
}


// 15.64 の振るい: 静かな局面の小さな優劣を「その場の計算」で見分けられるか。各行 "手順<TAB>手A<TAB>手B" の 2 手について、
// 打った後の静的評価・熱い点の交換 (K 手) の後の評価・守りに要る手数 (被覆数)・温度を打った側から出す
static int pf_legal(Board *b, int q) {
    return !(board_side(b) == BLACK && rule_has_forbidden(&b->rule) && board_is_forbidden(b, q));
}
static int pf_hot(Board *b, int *tmp) {   // 手番側の熱い点 (自分の値 + 相手の値が最大の点)
    int s = board_side(b), o = opp_color(s), bq = -1, bv = -1;
    for (int q = 0; q < NCELL; q++) {
        if (b->cell[q] != EMPTY || !b->near[q]) continue;
        int v = g_cell_value[s][board_pidx(b, s, q)] + g_cell_value[o][board_pidx(b, o, q)];
        if (v > bv && pf_legal(b, q)) bv = v, bq = q;
    }
    if (tmp) *tmp = bv;
    return bq;
}
static int pf_xq(Board *b, int K) {   // 手番側から見た、熱い点を K 手交換した後の評価
    int made = 0;
    for (int k = 0; k < K; k++) {
        int s = board_side(b), o = opp_color(s);
        if (b->p4cnt[s][P4_FIVE] || b->p4cnt[o][P4_FIVE] || b->p4cnt[s][P4_FLEX4]) break;
        int q = pf_hot(b, NULL);
        if (q < 0) break;
        board_move(b, q);
        made++;
    }
    int v = evaluate(b);
    if (made & 1) v = -v;
    for (int k = 0; k < made; k++) board_undo(b);
    return v;
}
static int pf_cover(Board *b, int c) {   // 色 c の「相手の石がなく自分の石 2 個以上の 5 マスの窓」を全部つぶす点の数 (欲張り法)
    static const int D[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    int o = opp_color(c), nw = 0;
    static int win[1200][5];
    static char alive[1200];
    for (int d = 0; d < 4; d++)
        for (int y = 0; y < b->size; y++)
            for (int x = 0; x < b->size; x++) {
                int ex = x + 4 * D[d][0], ey = y + 4 * D[d][1];
                if (ex < 0 || ey < 0 || ex >= b->size || ey >= b->size) continue;
                int own = 0, bad = 0;
                for (int i = 0; i < 5; i++) {
                    int q = to_pos(x + i * D[d][0], y + i * D[d][1]);
                    if (b->cell[q] == o) bad = 1;
                    else if (b->cell[q] == c) own++;
                    win[nw][i] = q;
                }
                if (!bad && own >= 2) alive[nw++] = 1;
            }
    int picks = 0;
    static int cnt[NCELL];
    for (;;) {
        memset(cnt, 0, sizeof cnt);
        int any = 0;
        for (int w = 0; w < nw; w++)
            if (alive[w]) { any = 1; for (int i = 0; i < 5; i++) if (b->cell[win[w][i]] == EMPTY) cnt[win[w][i]]++; }
        if (!any) break;
        int bq = -1, bc = 0;
        for (int q = 0; q < NCELL; q++) if (cnt[q] > bc) bc = cnt[q], bq = q;
        if (bq < 0) break;
        for (int w = 0; w < nw; w++)
            if (alive[w]) for (int i = 0; i < 5; i++) if (win[w][i] == bq) { alive[w] = 0; break; }
        picks++;
    }
    return picks;
}
static int pairfeat(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    apply_env_params(rule);   // 評価の重みを G2_PARAMS で変えて比べる (15.78 TD)
    while (fgets(line, sizeof line, stdin)) {
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        *t1++ = 0;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        s = t1;
        for (int m = 0; m < 2; m++) {
            if (sscanf(s, " %d,%d%n", &x, &y, &k) != 2) break;
            s += k;
            while (*s == '\t' || *s == ' ') s++;
            int me = board_side(&b), op = opp_color(me), tmp;
            board_move(&b, to_pos(x, y));
            int st = -evaluate(&b), x2 = -pf_xq(&b, 2), x4 = -pf_xq(&b, 4);
            int cm = pf_cover(&b, me), co = pf_cover(&b, op);
            pf_hot(&b, &tmp);   // 相手 (次の手番) の温度
            board_undo(&b);
            printf("%s%d %d %d %d %d %d", m ? "\t" : "", st, x2, x4, cm, co, tmp);
        }
        printf("\n");
        fflush(stdout);
    }
    return 0;
}

// 実現確率の当てはめ用: 各行の局面で、近くの空点ごとに「x,y 自分の形 相手の形 相手の直前手との距離 並び 自分の直前手との距離 並び」を出す
static int candfeat(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int me = board_side(&b), op = opp_color(me);
        int l1 = b.nmoves >= 1 ? b.moves[b.nmoves - 1] : -1, l2 = b.nmoves >= 2 ? b.moves[b.nmoves - 2] : -1;
        for (int q = 0; q < NCELL; q++) {
            if (b.cell[q] != EMPTY || !b.near[q]) continue;
            if (me == BLACK && rule_has_forbidden(&b.rule) && board_is_forbidden(&b, q)) continue;
            int d1 = 99, a1 = 0, d2 = 99, a2 = 0;
            if (l1 >= 0) { int dx = abs(pos_x(q) - pos_x(l1)), dy = abs(pos_y(q) - pos_y(l1)); d1 = dx > dy ? dx : dy; a1 = dx == 0 || dy == 0 || dx == dy; }
            if (l2 >= 0) { int dx = abs(pos_x(q) - pos_x(l2)), dy = abs(pos_y(q) - pos_y(l2)); d2 = dx > dy ? dx : dy; a2 = dx == 0 || dy == 0 || dx == dy; }
            printf(" %d,%d:%d:%d:%d:%d:%d:%d", pos_x(q), pos_y(q), b.pat4[me][q], b.pat4[op][q], d1, a1, d2, a2);
        }
        printf("\n");
    }
    return 0;
}

// λ3 の脅威の数: 各行の局面で、手番側の候補 w ごとに、相手の手 m のうち「m の後に手番側がパスすると相手に VCT
// (df-pn) がある」ものの数を出す。lambda3 <rule> <1 回の ms (負ならノード数)> <候補の数>
static int lambda3(Rule rule, int ms, int ncand) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int me = board_side(&b), op = opp_color(me);
        int cand[MAX_MOVES], nc = 0;
        for (int q = 0; q < NCELL; q++)
            if (b.cell[q] == EMPTY && b.near[q]) cand[nc++] = q;
        for (int i = 0; i < nc && i < ncand; i++) {
            int w = cand[i];
            board_move(&b, w);
            DfpnResult r;
            int direct = ms < 0 ? dfpn_vct(&b, op, -ms * 4L, 0, &r) : dfpn_vct(&b, op, 1L << 40, ms * 4, &r);
            int cnt = 0, tot = 0;
            char buf[2048] = "";
            if (!direct) {
                for (int q = 0; q < NCELL; q++) {
                    if (b.cell[q] != EMPTY || !b.near[q]) continue;
                    if (op == BLACK && rule_has_forbidden(&b.rule) && board_is_forbidden(&b, q)) continue;
                    board_move(&b, q);
                    tot++;
                    if (ms < 0 ? dfpn_vct(&b, op, -ms, 0, &r) : dfpn_vct(&b, op, 1L << 40, ms, &r)) {
                        cnt++;
                        snprintf(buf + strlen(buf), sizeof buf - strlen(buf), " %d,%d", pos_x(q), pos_y(q));
                    }
                    board_undo(&b);
                }
            }
            printf("%d,%d: %s threats %d / %d%s\n", pos_x(w), pos_y(w), direct ? "VCT" : "-", cnt, tot, buf);
            fflush(stdout);
            board_undo(&b);
        }
    }
    return 0;
}

// 時間を決めて探索し、各行 "move score depth nodes ms" を出す (詰みを何局面で見つけるかなどの測定用)
// 標準入力の各行 "手順<TAB>手" について、手の並べ方の順位を出す: 候補手の点 (攻め + 守り*52/64、探索の手の並べ方と同じ) での順位と、
// 打った後の静的評価での順位 (1 が最上位)。Rapfi の最善手が G2 の並べ方で何番目かを見る
static int moverank(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        int tx, ty;
        if (sscanf(tab + 1, "%d,%d", &tx, &ty) != 2) continue;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int me = board_side(&b), op = opp_color(me), target = to_pos(tx, ty);
        int tv = 0, te = 0, n = 0, rv = 1, re = 1, found = 0;
        static int val[NCELL], ev[NCELL];
        int pos[NCELL];
        for (int q = 0; q < NCELL; q++) {
            if (b.cell[q] != EMPTY || !b.near[q]) continue;
            val[n] = g_cell_value[me][board_pidx(&b, me, q)] + g_cell_value[op][board_pidx(&b, op, q)] * 52 / 64;
            board_move(&b, q);
            ev[n] = -evaluate(&b);
            board_undo(&b);
            pos[n] = q;
            if (q == target) { tv = val[n]; te = ev[n]; found = 1; }
            n++;
        }
        if (!found) { printf("-1 -1 %d\n", n); continue; }
        for (int i = 0; i < n; i++) {
            if (pos[i] == target) continue;
            rv += val[i] > tv;
            re += ev[i] > te;
        }
        printf("%d %d %d\n", rv, re, n);
    }
    return 0;
}

// 手の並べ方 (policy) の当てはめ用: 各行 "手順<TAB>手" について、候補手ごとに
// "行番号 手番の色 自分の4方向パターン(昇順の添字) 相手の(同) 直前の相手の手との距離 自分の前の手との距離 正解か 今の候補手の点 自分の Pattern4 相手の Pattern4" を出す
static int sorted_pidx4(const uint8_t pats[4]) {
    uint8_t p[4] = {pats[0], pats[1], pats[2], pats[3]};
    for (int i = 1; i < 4; i++)
        for (int j = i; j > 0 && p[j - 1] > p[j]; j--) { uint8_t t = p[j]; p[j] = p[j - 1]; p[j - 1] = t; }
    return pattern_index(p);
}

static int cheb(int a, int b) {
    if (a < 0 || b < 0) return 9;
    int dx = abs(pos_x(a) - pos_x(b)), dy = abs(pos_y(a) - pos_y(b));
    return dx > dy ? dx : dy;
}

static int polfeat(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    int row = 0;
    while (fgets(line, sizeof line, stdin)) {
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        int tx, ty;
        if (sscanf(tab + 1, "%d,%d", &tx, &ty) != 2) continue;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        if (b.nmoves < 2) continue;
        int me = board_side(&b), op = opp_color(me), target = to_pos(tx, ty);
        int last = b.moves[b.nmoves - 1], mylast = b.moves[b.nmoves - 2];
        if (target < 0 || b.cell[target] != EMPTY || !b.near[target]) continue;
        for (int q = 0; q < NCELL; q++) {
            if (b.cell[q] != EMPTY || !b.near[q]) continue;
            int dl = cheb(q, last), dm = cheb(q, mylast);
            int v = g_cell_value[me][board_pidx(&b, me, q)] + g_cell_value[op][board_pidx(&b, op, q)] * 52 / 64;
            printf("%d %d %d %d %d %d %d %d %d %d\n", row, me, sorted_pidx4(b.pat[me][q]), sorted_pidx4(b.pat[op][q]),
                   dl > 6 ? 6 : dl, dm > 6 ? 6 : dm, q == target, v, b.pat4[me][q], b.pat4[op][q]);
        }
        row++;
    }
    return 0;
}

// 局面の空点・方向ごとの線パターンの細かい種類 (g_pattern_sub) の数: [自分/相手][B1..F3 の 6 種][上げる点 0..7]
static void print_subcnt(const Board *b, int me, int op) {
    int cnt[2][6][8];
    memset(cnt, 0, sizeof cnt);
    for (int q = 0; q < NCELL; q++) {
        if (b->cell[q] != EMPTY) continue;
        for (int d = 0; d < 4; d++)
            for (int c = 0; c < 2; c++) {
                int col = c ? op : me, p = b->pat[col][q][d];
                if (p >= P_B1 && p <= P_F3) cnt[c][p - P_B1][g_pattern_sub[col][board_key(b, q, d)]]++;
            }
    }
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < 6; i++)
            for (int j = 0; j < 8; j++) printf(" %d", cnt[c][i][j]);
}

// 形の分析用: 局面ごとに細かい種類の数を出す (五・達四の点がある局面は飛ばす)
// 入力: 手順 (タブ以降は無視)。出力: 入力の行番号 (0 から) 手番の色 静的評価 自分の数 48 個 相手の数 48 個
static int subfeat(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    pattern_sub_init(&rule);
    int row = -1;
    while (fgets(line, sizeof line, stdin)) {
        row++;
        char *tab = strchr(line, '\t');
        if (tab) *tab = 0;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int me = board_side(&b), op = opp_color(me);
        if (b.p4cnt[me][P4_FIVE] || b.p4cnt[op][P4_FIVE] || b.p4cnt[me][P4_FLEX4] || b.p4cnt[op][P4_FLEX4]) continue;
        printf("%d %d %d", row, me, evaluate(&b));
        print_subcnt(&b, me, op);
        printf("\n");
    }
    return 0;
}

// 静かな手の分析用: 候補手ごとに、打った後の空点の形の数と評価を出す
// 入力: 手順<TAB>手。出力: 入力の行番号 正解か (-1 = 打つ前の局面) 評価 (打った側から) 自分の p4cnt[1..12] 相手の p4cnt[1..12]
// (G2_FINE があれば続けて細かい種類の数 96 個)
static int census(Rule rule) {
    static Board b;
    char line[8192];
    int fine = getenv("G2_FINE") != NULL;
    pattern_init(&rule);
    if (fine) pattern_sub_init(&rule);
    int row = -1;
    while (fgets(line, sizeof line, stdin)) {
        row++;
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        int tx, ty;
        if (sscanf(tab + 1, "%d,%d", &tx, &ty) != 2) continue;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int me = board_side(&b), op = opp_color(me), target = to_pos(tx, ty);
        if (target < 0 || b.cell[target] != EMPTY) continue;
        for (int q = -1; q < NCELL; q++) {
            if (q >= 0 && (b.cell[q] != EMPTY || !b.near[q])) continue;
            if (q >= 0) board_move(&b, q);
            printf("%d %d %d", row, q < 0 ? -1 : q == target, q < 0 ? evaluate(&b) : -evaluate(&b));
            for (int i = 1; i < P4_COUNT; i++) printf(" %d", b.p4cnt[me][i]);
            for (int i = 1; i < P4_COUNT; i++) printf(" %d", b.p4cnt[op][i]);
            if (fine) print_subcnt(&b, me, op);
            printf("\n");
            if (q >= 0) board_undo(&b);
        }
    }
    return 0;
}

// 診断 (16.104): 黒の禁じ手で受けられない白の四の点 (白が打つと四になり、五の点がすべて黒の禁じ手) を数える
static int fbcensus(Rule rule) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    int row = -1;
    while (fgets(line, sizeof line, stdin)) {
        row++;
        char *tab = strchr(line, '\t');
        if (tab) *tab = 0;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int nf = 0, h4 = 0, h3 = 0, w4 = 0;
        for (int q = 0; q < NCELL; q++) {
            if (b.cell[q] != EMPTY || !b.near[q]) continue;
            if (board_is_forbidden(&b, q)) nf++;
        }
        for (int r = 0; r < NCELL; r++) {
            if (b.cell[r] != EMPTY || !b.near[r]) continue;
            int p = b.pat4[WHITE][r];
            if (p < P4_BLOCK4 || p == P4_FIVE || p == P4_FLEX4) continue;
            w4++;
            board_move_color(&b, r, WHITE);
            int nfive = 0, nok = 0;
            for (int d = 0; d < 4; d++)
                for (int t = -4; t <= 4; t++) {
                    int q = r + t * DIR_OFFSET[d];
                    if (!t || q < 0 || q >= NCELL || b.cell[q] != EMPTY) continue;
                    if (b.pat4[WHITE][q] != P4_FIVE) continue;
                    nfive++;
                    if (!board_is_forbidden(&b, q)) nok++;
                }
            board_undo(&b);
            if (nfive && !nok) h4++;
        }
        printf("%d %d %d %d %d %d\n", row, b.nmoves, board_side(&b) == BLACK, nf, w4, h4);
        (void)h3;
    }
    return 0;
}

static int timed(Rule rule, int ms, int threads) {
    static Board b;
    char line[8192];
    pattern_init(&rule);
    search_set_threads(threads);
    apply_env_params(rule);
    if (getenv("G2_TTMB")) search_set_tt_size(atoi(getenv("G2_TTMB")));   // 置換表の大きさ (MB、既定 32)
    while (fgets(line, sizeof line, stdin)) {
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        search_new_game();
        SearchLimits lim = {0};
        lim.hard_ms = ms;
        lim.verbose = getenv("G2_VERBOSE") != NULL;
        lim.soft_ms = ms * search_soft_pct() / 100;
        if (getenv("G2_NODES")) lim.max_nodes = atol(getenv("G2_NODES"));   // ノード数で止める (bench/longwin.py --nodes)
        if (getenv("G2_DEPTH")) lim.max_depth = atoi(getenv("G2_DEPTH")), lim.hard_ms = 1 << 30, lim.soft_ms = 0;
        SearchResult r;
        search_root(&b, &lim, &r);
        printf("%d,%d %d %d %ld %d %s", pos_x(r.move), pos_y(r.move), r.score, r.depth, r.nodes, r.ms, r.reason);
        if (getenv("G2_PV")) { printf(" pv"); for (int i = 0; i < r.pvlen && i < 8; i++) printf(" %d,%d", pos_x(r.pv[i]), pos_y(r.pv[i])); }   // 15.86: 読み筋 (予想した応手)
        printf("\n");
        extern long tstree_stat[12];
        if (tstree_stat[0] && getenv("G2_TSSTAT")) {
            fprintf(stderr, "ts_tree calls %ld nodes %ld wins %ld by depth", tstree_stat[0], tstree_stat[1], tstree_stat[10]);
            for (int d = 0; d < 8; d++) fprintf(stderr, " %ld", tstree_stat[2 + d]);
            fprintf(stderr, "\n");
            memset(tstree_stat, 0, sizeof tstree_stat);
        }
        if (getenv("G2_NSSTAT")) {
            extern long ns_stat[8];
            fprintf(stderr, "ns vcf calls %ld wins %ld fut %ld mcp %ld red %ld research %ld\n", ns_stat[0], ns_stat[1], ns_stat[2], ns_stat[3], ns_stat[4], ns_stat[5]);
            memset(ns_stat, 0, sizeof ns_stat);
            extern long ns_vstat[2][4][2];
            for (int f = 0; f < 2; f++) for (int k = 1; k < 4; k++) fprintf(stderr, "vstat f43=%d n4=%d calls %ld wins %ld\n", f, k, ns_vstat[f][k][0], ns_vstat[f][k][1]);
            memset(ns_vstat, 0, sizeof ns_vstat);
            extern long qs_stat[4];
            fprintf(stderr, "qs leaf %ld nodes %ld wins %ld\n", qs_stat[0], qs_stat[1], qs_stat[2]);
            memset(qs_stat, 0, sizeof qs_stat);
        }
#ifdef G2_RDUMP
        { extern long rd_cut[6][4]; fprintf(stderr, "CUT"); for (int g = 0; g < 6; g++) for (int j = 0; j < 4; j++) fprintf(stderr, " %ld", rd_cut[g][j]); extern long rd_low[6]; for (int g = 0; g < 6; g++) fprintf(stderr, " %ld", rd_low[g]); extern long rd_mv[4][2]; for (int g = 0; g < 4; g++) fprintf(stderr, " %ld %ld", rd_mv[g][0], rd_mv[g][1]); memset(rd_mv, 0, sizeof rd_mv); extern long rd_cat2[4][4]; for (int g = 0; g < 16; g++) fprintf(stderr, " %ld", rd_cat2[g / 4][g % 4]); memset(rd_cat2, 0, sizeof rd_cat2); fprintf(stderr, "\n"); memset(rd_cut, 0, sizeof rd_cut); memset(rd_low, 0, sizeof rd_low); }
        { extern double rs_eb[3][32][6]; for (int t = 0; t < 3; t++) for (int d = 0; d < 32; d++) if (rs_eb[t][d][0] > 0) fprintf(stderr, "EB %d %d %.0f %.0f %.0f %.2f %.0f %.0f\n", t, d, rs_eb[t][d][0], rs_eb[t][d][1], rs_eb[t][d][2], rs_eb[t][d][3], rs_eb[t][d][4], rs_eb[t][d][5]); memset(rs_eb, 0, sizeof rs_eb); }
        { extern double rs_sh[48][24], rs_km[3][6][8]; extern long sh_ps_nodes[256]; extern int sh_ps_depth[256], sh_np; extern void rs_sh_reset(void);
          for (int p = 0; p < 48; p++) if (rs_sh[p][0] + rs_sh[p][1] > 0) { fprintf(stderr, "SH %d", p); for (int k = 0; k < 24; k++) fprintf(stderr, " %.0f", rs_sh[p][k]); fprintf(stderr, "\n"); }
          for (int t = 0; t < 3; t++) for (int g = 0; g < 6; g++) { fprintf(stderr, "KM %d %d", t, g); for (int k = 0; k < 8; k++) fprintf(stderr, " %.0f", rs_km[t][g][k]); fprintf(stderr, "\n"); }
          for (int i = 0; i < sh_np; i++) fprintf(stderr, "PS %d %d %ld\n", i, sh_ps_depth[i], sh_ps_nodes[i]);
          { extern double rs_ek[2][2][9]; for (int t = 0; t < 2; t++) for (int o = 0; o < 2; o++) { fprintf(stderr, "EK %d %d", t, o); for (int k = 0; k < 9; k++) fprintf(stderr, " %.0f", rs_ek[t][o][k]); fprintf(stderr, "\n"); } memset(rs_ek, 0, sizeof rs_ek); }
          { extern double rs_lf[2][4][4], rs_lfo; for (int t = 0; t < 2; t++) for (int k = 0; k < 4; k++) fprintf(stderr, "LF %d %d %.0f %.0f %.0f %.0f\n", t, k, rs_lf[t][k][0], rs_lf[t][k][1], rs_lf[t][k][2], rs_lf[t][k][3]); fprintf(stderr, "LFO %.0f\n", rs_lfo); memset(rs_lf, 0, sizeof rs_lf); rs_lfo = 0; }
          rs_sh_reset(); }
        { extern double rd_sv[1152][4], rd_svn, rd_tr[24][7], rd_re[8];   // 16.138 案 SV・TR・RE の計測
          for (int k = 0; k < 1152; k++) if (rd_sv[k][0] > 0) fprintf(stderr, "SV %d %.0f %.0f %.0f %.0f\n", k, rd_sv[k][0], rd_sv[k][1], rd_sv[k][2], rd_sv[k][3]);
          fprintf(stderr, "SVN %.0f\n", rd_svn);
          for (int k = 0; k < 24; k++) { fprintf(stderr, "TR %d", k); for (int j = 0; j < 7; j++) fprintf(stderr, " %.3f", rd_tr[k][j]); fprintf(stderr, "\n"); }
          fprintf(stderr, "RE"); for (int j = 0; j < 8; j++) fprintf(stderr, " %.0f", rd_re[j]); fprintf(stderr, "\n");
          memset(rd_sv, 0, sizeof rd_sv), rd_svn = 0, memset(rd_tr, 0, sizeof rd_tr), memset(rd_re, 0, sizeof rd_re); }
        { extern void rd16139_dump(FILE *); rd16139_dump(stderr); }   // 16.139 案 GL・EV・FB の計測
        { extern double rs_hn[32][6]; for (int d = 0; d < 32; d++) if (rs_hn[d][0] > 0) fprintf(stderr, "HN %d %.0f %.0f %.0f %.0f %.0f %.1f\n", d, rs_hn[d][0], rs_hn[d][1], rs_hn[d][2], rs_hn[d][3], rs_hn[d][4], rs_hn[d][5]); memset(rs_hn, 0, sizeof rs_hn); }
#endif
        if (getenv("G2_ORDSTAT")) {
            extern long ord_stat[6];
            fprintf(stderr, "ord cut %ld first %ld top3 %ld avgidx %.2f allnodes %ld\n", ord_stat[0], ord_stat[1], ord_stat[2], ord_stat[0] ? (double)ord_stat[3] / ord_stat[0] : 0, ord_stat[4]);
            memset(ord_stat, 0, sizeof ord_stat);
        }
        fflush(stdout);
    }
    return 0;
}

// 4 方向のパターンを小さい順に並べた組の添字 (方向によらない「組み合わせ」の番号)
static int sorted_pidx(const uint8_t pats[4]) {
    uint8_t s[4] = {pats[0], pats[1], pats[2], pats[3]};
    for (int i = 1; i < 4; i++)
        for (int j = i; j > 0 && s[j - 1] > s[j]; j--) { uint8_t t = s[j]; s[j] = s[j - 1]; s[j - 1] = t; }
    return pattern_index(s);
}

// 評価の表の調整用: 標準入力の各行 "手順<TAB>ラベル" の局面ごとに
// "ラベル 手番 静か 評価 | 手番側の組:数 ... | 相手側の組:数 ..." を出す (組 = sorted_pidx、禁じ手の点は除く)
static int msdump(Rule rule) {
    static Board b;
    static char line[16384];
    g_eval_params.use_table = 0;   // 補正なしの評価に対して補正を合わせる
    pattern_init(&rule);
    while (fgets(line, sizeof line, stdin)) {
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        char label[64];
        if (sscanf(tab + 1, "%63s", label) != 1) continue;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        int me = board_side(&b), op = opp_color(me);
        int quiet = !b.p4cnt[me][P4_FIVE] && !b.p4cnt[op][P4_FIVE] && !b.p4cnt[me][P4_FLEX4] && !b.p4cnt[op][P4_FLEX4];
        printf("%s %d %d %d", label, me, quiet, evaluate(&b));
        for (int side = 0; side < 2; side++) {
            int color = side == 0 ? me : op;
            static int cnt[PIDX_COUNT];
            memset(cnt, 0, sizeof cnt);
            printf(" |");
            for (int q = 0; q < NCELL; q++) {
                if (b.cell[q] != EMPTY) continue;
                if (eval_cell_class(&b.rule, color, b.pat[color][q]) < 0) continue;
                int id = sorted_pidx(b.pat[color][q]);
                if (id) cnt[id]++;
            }
            for (int i = 1; i < PIDX_COUNT; i++)
                if (cnt[i]) printf(" %d:%d", i, cnt[i]);
        }
        printf("\n");
    }
    return 0;
}

// 試し打ちの勝率: 標準入力の各行 "手順[<TAB>候補;候補...]"。候補がなければ手番側の勝率、あれば候補ごとに打った後の手番側 (打った側) の勝率。
// 環境変数 G2_MC_TOPK / G2_MC_TEMP / G2_MC_MAXPLY / G2_MC_DEF で方策を変える
static int mc_cmd(Rule rule, int n) {
    static Board b;
    static char line[16384];
    pattern_init(&rule);
    apply_env_params(rule);
    if (getenv("G2_MC_TOPK")) g_mc_params.topk = atoi(getenv("G2_MC_TOPK"));
    if (getenv("G2_MC_TEMP")) g_mc_params.temp = atoi(getenv("G2_MC_TEMP"));
    if (getenv("G2_MC_MAXPLY")) g_mc_params.maxply = atoi(getenv("G2_MC_MAXPLY"));
    if (getenv("G2_MC_DEF")) g_mc_params.def_scale = atoi(getenv("G2_MC_DEF"));
    uint64_t seed = 1;
    while (fgets(line, sizeof line, stdin)) {
        char *tab = strchr(line, '\t');
        if (tab) *tab++ = 0;
        board_init(&b, 15, &rule);
        char *s = line;
        int x, y, k;
        while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) { board_move(&b, to_pos(x, y)); s += k; }
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        if (!tab || !*tab || *tab == '\n') {
            printf("%.4f", mc_value(&b, n, seed++));
        } else {
            s = tab;
            while (sscanf(s, " %d,%d%n", &x, &y, &k) == 2) {
                s += k;
                while (*s == ';' || *s == ' ') s++;
                board_move(&b, to_pos(x, y));
                printf("%s%d,%d:%.4f", s == tab ? "" : " ", x, y, 1.0 - mc_value(&b, n, seed++));
                board_undo(&b);
            }
        }
        clock_gettime(CLOCK_MONOTONIC, &t1);
        printf("\t%.1f\n", (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) * 1e-6);
        fflush(stdout);
    }
    return 0;
}

int main(int argc, char **argv) {
    board_global_init();
    srand(12345);
    if (argc < 2) {
        fprintf(stderr, "usage: g2-test selftest|forbid|bench [rule]\n");
        return 2;
    }
    Rule rule = parse_rule(argc > 2 ? argv[2] : NULL);
    if (!strcmp(argv[1], "selftest")) return selftest(rule);
    if (!strcmp(argv[1], "forbid")) return forbid(rule);
    if (!strcmp(argv[1], "bench")) return bench(rule);
    if (!strcmp(argv[1], "features")) return features(rule);
    if (!strcmp(argv[1], "lambda3")) return lambda3(rule, argc > 3 ? atoi(argv[3]) : 20, argc > 4 ? atoi(argv[4]) : 400);
    if (!strcmp(argv[1], "evalmoves")) return evalmoves(rule);
    if (!strcmp(argv[1], "p4dump")) return p4dump(rule);
    if (!strcmp(argv[1], "pairfeat")) return pairfeat(rule);
    if (!strcmp(argv[1], "candfeat")) return candfeat(rule);
    if (!strcmp(argv[1], "moverank")) return moverank(rule);
    if (!strcmp(argv[1], "polfeat")) return polfeat(rule);
    if (!strcmp(argv[1], "census")) return census(rule);
    if (!strcmp(argv[1], "fbcensus")) return fbcensus(rule);
    if (!strcmp(argv[1], "subfeat")) return subfeat(rule);
    if (!strcmp(argv[1], "timed")) return timed(rule, argc > 3 ? atoi(argv[3]) : 1000, argc > 4 ? atoi(argv[4]) : 1);
    if (!strcmp(argv[1], "msdump")) return msdump(rule);
    if (!strcmp(argv[1], "tzcheck")) return tzcheck(rule);
    if (!strcmp(argv[1], "mc")) return mc_cmd(rule, argc > 3 ? atoi(argv[3]) : 1000);
    if (!strcmp(argv[1], "speed")) return speed(rule, argc > 3 ? atoi(argv[3]) : 8, argc > 4 ? atoi(argv[4]) : 1);
    fprintf(stderr, "unknown command\n");
    return 2;
}
