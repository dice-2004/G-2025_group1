// 線パターン表
//
// あるマスに石を置いたとき、1 方向の直線上でどんな形になるかを、
// 中心から ±5 マス (計 10 マス) の並びから表引きで求める。
// 並びは 1 マス 2 ビット (0=空 1=黒 2=白 3=盤外) で 20 ビットのキーにする。
#ifndef G2_PATTERN_H
#define G2_PATTERN_H

#include "types.h"

// 1 方向のパターン (弱い順)。その色が中心に打った場合の形
enum Pattern {
    P_DEAD = 0, // 五になる見込みなし
    P_OL,       // 打つと長連 (黒の長連が禁じ手のときだけ)
    P_B1,       // 止め一
    P_F1,       // 活一
    P_B2,       // 止め二 (止め三にできる)
    P_F2,       // 活二 (活三にできる)
    P_B3,       // 止め三 (四にできる)
    P_F3,       // 活三 (達四にできる)
    P_B4,       // 四 (五にする点が 1 つ)
    P_F4,       // 達四 (_XXXX_、止められない)
    P_D4,       // 一直線上の四四 (X.XXX.X など、五にする点が 2 つあるが達四ではない)
    P_F5,       // 五
    P_COUNT
};

// 4 方向を合わせたマスの評価 (Rapfi 等と同様の分類、強い順)
enum Pattern4 {
    P4_NONE = 0,
    P4_FLEX2,           // 活二
    P4_BLOCK3,          // 止め三
    P4_FLEX2_2X,        // 活二が 2 つ
    P4_BLOCK3_PLUS,     // 止め三 + 活二以上
    P4_FLEX3,           // 活三
    P4_FLEX3_PLUS,      // 活三 + 止め三/活二
    P4_FLEX3_2X,        // 三三
    P4_BLOCK4,          // 四
    P4_BLOCK4_PLUS,     // 四 + 止め三/活二
    P4_BLOCK4_FLEX3,    // 四三
    P4_FLEX4,           // 達四 または 四四 (止められない)
    P4_FIVE,            // 五
    P4_COUNT
};

#define KEY_BITS 20
#define KEY_COUNT (1u << KEY_BITS)

// 表を作る (ルールが変わったら作り直す)。0.数秒かかる
void pattern_init(const Rule *rule);

// key: 中心以外の 10 マスの並び。color の石を中心に置いたときのパターン
extern uint8_t g_pattern_table[3][KEY_COUNT];   // [color][key]、color は 1,2 のみ有効
static inline int pattern_of(int color, uint32_t key) { return g_pattern_table[color][key]; }
extern uint8_t g_pattern2[KEY_COUNT];   // [key] 黒のパターン | 白のパターン << 4 (差分更新で 1 回の表引きで済ませる)

// g_pattern2 を左右の半分 (中心の左 5 マス L・右 5 マス R、各 10 ビット) の同値類で畳んだ表 (速さ、THINKING_LOG 17 章)。
// L の類 = R を全部動かしたときの g_pattern2 の並びが同じもの (R も同様)。連珠で左右とも 62 類なので、表は 62 x 62 = 3.8KB で
// 1 次キャッシュに入る (1MB の g_pattern2 を引くと、着手のたびに表引きがキャッシュから外れ、ほかの表も追い出していた)。
// g_pattern2[L | R << 10] == g_pat2c[g_pclsL[L] + g_pclsR[R]] が全部のキーで成り立つ (pattern_init で作り、確かめる)
extern uint32_t g_pclsL[1024];          // [L] L の類 * 右の類の数
extern uint16_t g_pclsR[1024];          // [R] R の類
extern uint8_t g_pat2c[KEY_COUNT];      // 使うのは先頭の (左の類の数) x (右の類の数) だけ
// t = 直線の並びを (中心の位置 - 5) マス分ずらしたもの (下位 22 ビットが中心の ±5)。g_pattern2[line_key(w, pos)] と同じ値
static inline uint8_t pattern2_at(uint64_t t) { return g_pat2c[g_pclsL[t & 0x3FF] + g_pclsR[t >> 12 & 0x3FF]]; }

// 線パターンの細かい種類: その形を 1 つ上の形 (活一→活二、活二→活三、活三→達四、止め一→止め二 …) に
// する空点の数 (上限 7)。同じ活二でも「つながった二 (活三の点 4 つ)」「跳び二 (3 つ)」「大跳び二 (2 つ)」、
// 活三でも「達四の点が 2 つの三 (_XXX_ の両側が空く)」と「1 つの三 (跳び三など)」を分ける
// (分析用。pattern_sub_init で作る)
extern uint8_t (*g_pattern_sub)[KEY_COUNT];
void pattern_sub_init(const Rule *rule);
static inline int pattern_upgrade(int p) {
    switch (p) {
    case P_B1: return P_B2;
    case P_F1: return P_F2;
    case P_B2: return P_B3;
    case P_F2: return P_F3;
    case P_B3: return P_B4;
    case P_F3: return P_F4;
    default: return -1;
    }
}

// 中心から offset (-5..-1, 1..5) のマスのキー内ビット位置
static inline int key_slot(int offset) { return offset < 0 ? offset + 5 : offset + 4; }

int combine_pattern4(const uint8_t pats[4]);

// 4 方向のパターンの組 → 表の添字 (12^4 = 20736 通り)
#define PIDX_COUNT (P_COUNT * P_COUNT * P_COUNT * P_COUNT)
static inline int pattern_index(const uint8_t pats[4]) {
    return ((pats[0] * P_COUNT + pats[1]) * P_COUNT + pats[2]) * P_COUNT + pats[3];
}
extern uint8_t g_p4_table[PIDX_COUNT];   // pattern_index → combine_pattern4 の結果
const char *pattern_name(int p);
const char *pattern4_name(int p4);

#endif
