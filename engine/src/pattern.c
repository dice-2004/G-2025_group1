#include "pattern.h"

#include "eval.h"

#include <stdlib.h>
#include <string.h>

uint8_t g_pattern_table[3][KEY_COUNT];
uint8_t g_pattern2[KEY_COUNT];
uint32_t g_pclsL[1024];
uint16_t g_pclsR[1024];
uint8_t g_pat2c[KEY_COUNT];
uint8_t g_p4_table[PIDX_COUNT];
uint8_t (*g_pattern_sub)[KEY_COUNT];

static const Rule *cur_rule;
static int cur_color;
static uint8_t *memo;  // g_pattern_table[cur_color] を兼ねる (0xFF = 未計算)

static inline int cell_at(uint32_t key, int offset) {
    return (key >> (2 * key_slot(offset))) & 3;
}

// 中心 (自石を置いた) を通る連の長さ
static int run_through_center(uint32_t key, int color) {
    int n = 1;
    for (int j = -1; j >= -5 && cell_at(key, j) == color; j--) n++;
    for (int j = 1; j <= 5 && cell_at(key, j) == color; j++) n++;
    return n;
}

static int classify(uint32_t key);

// 子 (空点 e に自石を足した並び) のパターンから親のパターン候補を作る
static int derive_from_child(int child) {
    switch (child) {
    case P_F4: return P_F3;
    case P_D4: return P_F3;   // 連珠の黒以外では D4 も止められない四
    case P_B4: return P_B3;
    case P_F3: return P_F2;
    case P_B3: return P_B2;
    case P_F2: return P_F1;
    case P_B2: return P_B1;
    default: return P_DEAD;
    }
}

static int classify(uint32_t key) {
    if (memo[key] != 0xFF) return memo[key];
    const int color = cur_color;
    const int exact = (color == BLACK) ? cur_rule->black_exact_five : cur_rule->white_exact_five;
    const int restricted = (color == BLACK) && cur_rule->forbid_overline;
    int result;

    int n = run_through_center(key, color);
    if (exact ? n == 5 : n >= 5) {
        result = P_F5;
    } else if (n >= 6 && restricted) {
        result = P_OL;
    } else {
        int five_points[10], nfp = 0;
        int best = P_DEAD;
        for (int j = -5; j <= 5; j++) {
            if (j == 0 || cell_at(key, j) != EMPTY) continue;
            uint32_t child = key | ((uint32_t)color << (2 * key_slot(j)));
            int c = classify(child);
            if (c == P_F5) {
                five_points[nfp++] = j;
            } else {
                // 連珠の黒は、達四にする手が一直線の四四や長連になるなら活三ではない
                if (restricted && c == P_D4) continue;
                int d = derive_from_child(c);
                if (d > best) best = d;
            }
        }
        if (nfp >= 2) {
            int straight = 0;
            for (int a = 0; a < nfp; a++)
                for (int b = a + 1; b < nfp; b++)
                    if (five_points[b] - five_points[a] == 5) straight = 1;
            result = straight ? P_F4 : P_D4;
        } else if (nfp == 1) {
            result = P_B4;
        } else {
            result = best;
        }
    }
    memo[key] = (uint8_t)result;
    return result;
}

// g_pattern2 を左右の半分の同値類で畳む (pattern.h の g_pat2c)。並びの指紋 (64 ビット) で類を分け、最後に全部のキーで確かめる。
// 指紋がたまたま重なって確かめに落ちたときだけ、並びを 1 つずつ比べて分け直す (exact = 1)
static int pattern2_fold_try(int exact) {
    static uint64_t hl[1024], hr[1024], hrep[1024];
    static uint16_t rep[1024], repl[1024];
    const uint64_t P = 0x100000001B3ull;
    memset(hl, 0, sizeof hl);
    memset(hr, 0, sizeof hr);
    for (uint32_t r = 0; r < 1024; r++)
        for (uint32_t l = 0; l < 1024; l++) {
            uint64_t v = g_pattern2[l | r << 10] + 1u;
            hl[l] = hl[l] * P + v;
            hr[r] = hr[r] * P + v;
        }
    int ncls[2];
    for (int side = 0; side < 2; side++) {
        const uint64_t *h = side ? hr : hl;
        int n = 0;
        for (uint32_t x = 0; x < 1024; x++) {
            int c;
            for (c = 0; c < n; c++) {
                if (hrep[c] != h[x]) continue;
                if (!exact) break;
                uint32_t y = rep[c], o;
                for (o = 0; o < 1024; o++) {
                    uint32_t k1 = side ? (o | x << 10) : (x | o << 10), k2 = side ? (o | y << 10) : (y | o << 10);
                    if (g_pattern2[k1] != g_pattern2[k2]) break;
                }
                if (o == 1024) break;
            }
            if (c == n) rep[n] = (uint16_t)x, hrep[n] = h[x], n++;
            if (side) g_pclsR[x] = (uint16_t)c;
            else g_pclsL[x] = (uint32_t)c;
        }
        ncls[side] = n;
        if (!side) memcpy(repl, rep, sizeof rep);
    }
    for (int a = 0; a < ncls[0]; a++)
        for (int c = 0; c < ncls[1]; c++) g_pat2c[a * ncls[1] + c] = g_pattern2[repl[a] | (uint32_t)rep[c] << 10];
    for (uint32_t x = 0; x < 1024; x++) g_pclsL[x] *= (uint32_t)ncls[1];
    for (uint32_t key = 0; key < KEY_COUNT; key++)   // 全部のキーで確かめる (畳み方の誤りは探索を黙って変えるため)
        if (g_pat2c[g_pclsL[key & 0x3FF] + g_pclsR[key >> 10]] != g_pattern2[key]) return 0;
    return 1;
}
static void pattern2_fold(void) {
    if (!pattern2_fold_try(0) && !pattern2_fold_try(1)) abort();   // (exact = 1 は必ず通る)
}

void pattern_init(const Rule *rule) {
    cur_rule = rule;
    for (int color = BLACK; color <= WHITE; color++) {
        cur_color = color;
        memo = g_pattern_table[color];
        memset(memo, 0xFF, KEY_COUNT);
        for (uint32_t key = 0; key < KEY_COUNT; key++) classify(key);
    }
    for (uint32_t key = 0; key < KEY_COUNT; key++)
        g_pattern2[key] = (uint8_t)(g_pattern_table[BLACK][key] | g_pattern_table[WHITE][key] << 4);
    pattern2_fold();
    for (int i = 0; i < PIDX_COUNT; i++) {
        uint8_t pats[4] = {(uint8_t)(i / (P_COUNT * P_COUNT * P_COUNT)), (uint8_t)(i / (P_COUNT * P_COUNT) % P_COUNT),
                           (uint8_t)(i / P_COUNT % P_COUNT), (uint8_t)(i % P_COUNT)};
        g_p4_table[i] = (uint8_t)combine_pattern4(pats);
    }
    eval_init(rule);   // 評価の表もルールごとに作り直す
}

// 細かい種類の表を作る (分析用。pattern_init の後に呼ぶ。エンジン本体は使わないので普段は作らない)
void pattern_sub_init(const Rule *rule) {
    if (!g_pattern_sub) g_pattern_sub = calloc(3, KEY_COUNT);
    for (int color = BLACK; color <= WHITE; color++) {
        const int restricted = (color == BLACK) && rule->forbid_overline;
        const uint8_t *t = g_pattern_table[color];
        for (uint32_t key = 0; key < KEY_COUNT; key++) {
            int up = pattern_upgrade(t[key]), n = 0;
            if (up >= 0)
                for (int j = -5; j <= 5; j++) {
                    if (j == 0 || cell_at(key, j) != EMPTY) continue;
                    int c = t[key | ((uint32_t)color << (2 * key_slot(j)))];
                    n += c == up || (up == P_F4 && c == P_D4 && !restricted);
                }
            g_pattern_sub[color][key] = (uint8_t)(n > 7 ? 7 : n);
        }
    }
}

int combine_pattern4(const uint8_t pats[4]) {
    int cnt[P_COUNT] = {0};
    for (int i = 0; i < 4; i++) cnt[pats[i]]++;
    if (cnt[P_F5]) return P4_FIVE;
    int fours = cnt[P_B4];
    if (cnt[P_F4] || cnt[P_D4] || fours >= 2) return P4_FLEX4;
    int threes_or_twos = cnt[P_B3] + cnt[P_F2];
    if (fours) {
        if (cnt[P_F3]) return P4_BLOCK4_FLEX3;
        if (threes_or_twos) return P4_BLOCK4_PLUS;
        return P4_BLOCK4;
    }
    if (cnt[P_F3] >= 2) return P4_FLEX3_2X;
    if (cnt[P_F3]) return threes_or_twos ? P4_FLEX3_PLUS : P4_FLEX3;
    if (cnt[P_B3] && (cnt[P_B3] + cnt[P_F2]) >= 2) return P4_BLOCK3_PLUS;
    if (cnt[P_F2] >= 2) return P4_FLEX2_2X;
    if (cnt[P_B3]) return P4_BLOCK3;
    if (cnt[P_F2]) return P4_FLEX2;
    return P4_NONE;
}

const char *pattern_name(int p) {
    static const char *names[P_COUNT] = {"DEAD", "OL", "B1", "F1", "B2", "F2", "B3", "F3", "B4", "F4", "D4", "F5"};
    return (p >= 0 && p < P_COUNT) ? names[p] : "?";
}

const char *pattern4_name(int p4) {
    static const char *names[P4_COUNT] = {
        "NONE", "FLEX2", "BLOCK3", "FLEX2_2X", "BLOCK3_PLUS", "FLEX3", "FLEX3_PLUS",
        "FLEX3_2X", "BLOCK4", "BLOCK4_PLUS", "BLOCK4_FLEX3", "FLEX4", "FIVE"};
    return (p4 >= 0 && p4 < P4_COUNT) ? names[p4] : "?";
}
