// 試し打ち (playout): 戦術 (五・四・活三) だけは正しく扱う速い方策で終局まで打ち、勝率を数える。
// αβ + 評価とは別の情報源として、静かな手の良し悪しを比べる試み (2026-12、既定では使わない)
#ifndef G2_MC_H
#define G2_MC_H

#include <stdint.h>

#include "board.h"

typedef struct {
    int topk;        // 静かな局面で上位何手から選ぶか
    int temp;        // 上位の中の選び方: 点の差 temp ごとに確率が半分 (0 = 順位で 1/2 ずつ)
    int maxply;      // 何手で打ち切るか (引き分け扱い)
    int def_scale;   // 相手の点の重み /64
} McParams;

extern McParams g_mc_params;

// 局面 b (手番側) から 1 回打ち切りまで打つ。戻り値 勝者の色 (0 = 引き分け)。盤は元に戻す
int mc_playout(Board *b, uint64_t *rng);

// n 回打って手番側の勝率 (引き分け 0.5) を返す
double mc_value(Board *b, int n, uint64_t seed);

#endif
