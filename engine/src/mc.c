#include "mc.h"

#include "eval.h"

McParams g_mc_params = {.topk = 4, .temp = 0, .maxply = 120, .def_scale = 52};

static inline uint64_t rnd(uint64_t *s) {
    uint64_t x = *s;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return *s = x;
}

static inline int restricted(const Board *b, int c) { return c == BLACK && rule_has_forbidden(&b->rule); }

// color のパターンが p4 の空点を 1 つ探す (legal_only なら禁じ手を除く)。なければ -1
static int find_p4(Board *b, int color, int p4, int legal_only) {
    int x0, x1, y0, y1;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    for (int y = y0; y <= y1; y++) {
        int q0 = to_pos(0, y);
        for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {
            int q = q0 + __builtin_ctz(row);
            if (b->pat4[color][q] != p4) continue;
            if (legal_only && restricted(b, color) && board_is_forbidden(b, q)) continue;
            return q;
        }
    }
    return -1;
}

// 相手 (op) の活三への受けか: 相手がそこに打つとその線で四以上になる点 (search.c の blocks_threat と同じ)
static inline int is_block(const Board *b, int op, int q) {
    int p4 = b->pat4[op][q];
    if (p4 < P4_BLOCK4) return 0;
    if (p4 != P4_FIVE) return 1;
    const uint8_t *pt = b->pat[op][q];
    for (int d = 0; d < 4; d++)
        if (pt[d] >= P_B4 && pt[d] <= P_D4) return 1;
    return 0;
}

#define MC_MAXK 16

int mc_playout(Board *b, uint64_t *rng) {
    const McParams *P = &g_mc_params;
    int start = b->nmoves, winner = 0;
    int K = P->topk < 1 ? 1 : P->topk > MC_MAXK ? MC_MAXK : P->topk;
    for (int ply = 0; ply < P->maxply && b->nmoves < b->size * b->size; ply++) {
        int me = board_side(b), op = opp_color(me), q = -1;
        if (b->p4cnt[me][P4_FIVE]) { winner = me; break; }
        int opfive = b->p4cnt[op][P4_FIVE];
        if (opfive) {
            q = find_p4(b, op, P4_FIVE, 0);
            if (opfive > 1 || q < 0 || (restricted(b, me) && board_is_forbidden(b, q))) { winner = op; break; }
        } else if (b->p4cnt[me][P4_FLEX4] && find_p4(b, me, P4_FLEX4, 1) >= 0) {
            winner = me;   // 達四 (止められない)
            break;
        } else {
            int opthreat = b->p4cnt[op][P4_FLEX4] > 0 && find_p4(b, op, P4_FLEX4, 1) >= 0;
            const int16_t *vme = g_cell_value[me], *vop = g_cell_value[op];
            int kp[MC_MAXK], ks[MC_MAXK], n = 0;
            int x0, x1, y0, y1;
            board_area(b, 2, &x0, &x1, &y0, &y1);
            for (int y = y0; y <= y1; y++) {
                int q0 = to_pos(0, y);
                for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {
                    int c = q0 + __builtin_ctz(row);
                    if (opthreat && b->pat4[me][c] < P4_BLOCK4 && !is_block(b, op, c)) continue;
                    int s = vme[board_pidx(b, me, c)] + vop[board_pidx(b, op, c)] * P->def_scale / 64;
                    s = s * 64 + (int)(rnd(rng) & 63);   // 同点はでたらめに
                    if (n == K && s <= ks[K - 1]) continue;
                    int j = n < K ? n++ : K - 1;
                    while (j > 0 && ks[j - 1] < s) { kp[j] = kp[j - 1]; ks[j] = ks[j - 1]; j--; }
                    kp[j] = c, ks[j] = s;
                }
            }
            while (n > 0) {
                int i = 0;
                if (P->temp > 0) {
                    // 最上位との点の差 temp ごとに重みを半分
                    uint32_t w[MC_MAXK], tot = 0;
                    for (int t = 0; t < n; t++) {
                        int dd = (ks[0] - ks[t]) / 64 / P->temp;
                        w[t] = dd >= 16 ? 0 : 65536u >> dd;
                        tot += w[t];
                    }
                    uint32_t r = (uint32_t)(rnd(rng) % tot);
                    while (r >= w[i]) r -= w[i++];
                } else {
                    uint64_t r = rnd(rng);
                    while (i < n - 1 && (r & 1)) i++, r >>= 1;
                }
                q = kp[i];
                if (!restricted(b, me) || !board_is_forbidden(b, q)) break;
                for (int t = i; t < n - 1; t++) kp[t] = kp[t + 1], ks[t] = ks[t + 1];
                n--;
                q = -1;
            }
            if (q < 0) { winner = op; break; }
        }
        board_move(b, q);
    }
    while (b->nmoves > start) board_undo(b);
    return winner;
}

double mc_value(Board *b, int n, uint64_t seed) {
    uint64_t rng = seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull;
    if (!rng) rng = 1;
    int me = board_side(b);
    double s = 0;
    for (int i = 0; i < n; i++) {
        int w = mc_playout(b, &rng);
        s += w == me ? 1 : w == 0 ? 0.5 : 0;
    }
    return n > 0 ? s / n : 0.5;
}
