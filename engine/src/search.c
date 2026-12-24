// 本探索
//
// - 反復深化 + PVS (null window で調べて、良ければ全幅で再探索)
// - 置換表 (Zobrist ハッシュ、2 エントリのバケット、深さ優先 + 世代で置き換え)
// - 強制手: 相手に五の点があれば止める手だけ (深さを減らさない = 四への延長)。
//   相手に達四の点 (活三など) があれば、防ぎ手と自分の四だけ
// - 手の並べ替え: 置換表の手 → パターン点 (攻め + 守り) + killer + history
// - 遅い手の深さ削減 (LMR) と浅い所での手数打ち切り (戦術的でない手のみ)
#define _DEFAULT_SOURCE   // madvise (置換表を大きなページに置く)
#include "search.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <time.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif

#include "eval.h"
#include "dfpn.h"
#include "l3.h"
#include "rz.h"
#include "ts.h"
#include "tp.h"
#include "fvcf.h"
#include "policy_data.h"
#include "tz.h"
#include "vcf.h"

#define PH_CLASSES 1365   // 12 種の線パターン 4 つの重複組合せ

// ---------------------------------------------------------------- 置換表

// 複数スレッドで共有する。ロックは使わず、key には「局面のハッシュ ^ data」を入れて、
// 書き込みが混ざったエントリは key が合わなくなって捨てられるようにする
typedef struct {
    uint64_t key;
    uint64_t data;  // value 16 | move 16 | depth 8 | flag 8 | gen 8
} TTEntry;

typedef struct {
    int value, move, depth, flag, wid, stab, flip;   // flip: 案 LX (前の読みで置換表の手と違う手が alpha を超えた節点 = 1、ビット 43)   // stab: 案 HR (前の 2 回の読みで値と種類が変わらなかった節点 = 1)   // wid: 案 HM (all 節点で「惜しかった手」が何手目までか + 1、0 = 不明。data の上位 8 ビット)
} TTData;

enum { TT_NONE = 0, TT_UPPER = 1, TT_LOWER = 2, TT_EXACT = 3 };

static TTEntry *tt;
static size_t tt_mask;      // バケット数 - 1 (1 バケット = 2 エントリ)
static uint8_t tt_gen;
static int tt_mb = 32;
static int tt_used;         // 確保してから探索に使ったか
static int tt_warm;         // 確保してから全ページに触れたか (search_warmup)

void search_set_tt_size(int mb) {
    if (mb < 1) mb = 1;
    if (tt && mb == tt_mb) return;
    tt_mb = mb;
    free(tt);
    tt = NULL;
    tt_used = 0;
}

static void tt_alloc(void) {
    if (tt) return;
    size_t n = 1;
    while (n * 2 * sizeof(TTEntry) * 2 <= (size_t)tt_mb << 20) n *= 2;
    // 2MB の境界に置く (速さ、木は同じ。THINKING_LOG 17.10): バケット (32 バイト) が 64 バイトの行をまたがなくなり、
    // Linux では大きなページ (2MB) を頼んで、置換表を引くたびのページ表の引き直しを減らす
    size_t bytes = n * 2 * sizeof(TTEntry);
    void *p = NULL;
    if (posix_memalign(&p, (size_t)1 << 21, bytes)) p = NULL;
    if (p) {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
        madvise(p, bytes, MADV_HUGEPAGE);
#endif
        memset(p, 0, bytes);
    } else {
        p = calloc(n * 2, sizeof(TTEntry));
    }
    tt = p;
    tt_warm = 0;
    tt_mask = n - 1;
}

static int value_to_tt(int v, int ply) {
    if (v > SCORE_WIN_MIN) return v + ply;
    if (v < -SCORE_WIN_MIN) return v - ply;
    return v;
}

static int value_from_tt(int v, int ply) {
    if (v > SCORE_WIN_MIN) return v - ply;
    if (v < -SCORE_WIN_MIN) return v + ply;
    return v;
}

static inline int d_value(uint64_t d) { return (int16_t)(d & 0xFFFF); }
static inline int d_move(uint64_t d) { return (int16_t)(d >> 16 & 0xFFFF); }
static inline int d_depth(uint64_t d) { return (int8_t)(d >> 32 & 0xFF); }
static inline int d_flag(uint64_t d) { return (int)(d >> 40 & 0x3); }   // ビット 42: 案 HR の安定の印
static inline int d_gen(uint64_t d) { return (int)(d >> 48 & 0xFF); }

static inline uint64_t ld(const uint64_t *p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }
static inline void st(uint64_t *p, uint64_t v) { __atomic_store_n(p, v, __ATOMIC_RELAXED); }

static int tt_probe(uint64_t key, TTData *out) {
    TTEntry *e = &tt[(key & tt_mask) * 2];
    for (int i = 0; i < 2; i++) {
        uint64_t d = ld(&e[i].data);
        if ((ld(&e[i].key) ^ d) == key && d_flag(d)) {
            out->value = d_value(d);
            out->move = d_move(d);
            out->depth = d_depth(d);
            out->flag = d_flag(d);
            out->wid = (int)(d >> 56);
            out->stab = (int)(d >> 42 & 1);
            out->flip = (int)(d >> 43 & 1);
            return 1;
        }
    }
    return 0;
}

// 子の局面の置換表の行を先に読み始める (速さ、木は同じ。THINKING_LOG 17.10)。子が置換表を引くまでの盤の更新の間に、
// 主記憶からの読み込みを済ませておく
static inline void tt_prefetch(uint64_t key) { __builtin_prefetch(&tt[(key & tt_mask) * 2]); }

static int tt_stat;              // 1 = 置換表の書き込みを数える (G2_VERBOSE の原因調べ用、木は同じ)
static long tt_nst, tt_nev;       // 書き込みの数、生きているエントリ (今の世代・別の局面) を追い出した数
static double tt_fill(void) {     // 先頭 2^16 バケットを数えて、今の世代のエントリの割合を出す
    size_t n = tt_mask + 1 < 65536 ? tt_mask + 1 : 65536, live = 0;
    for (size_t i = 0; i < n * 2; i++) {
        uint64_t d = ld(&tt[i].data);
        if (d_flag(d) && d_gen(d) == tt_gen) live++;
    }
    return 100.0 * live / (n * 2);
}
static _Thread_local int tl_nostore;   // 1 = このスレッドは置換表に書かない (smp_tt = 0 の補助スレッド。原因調べ用)
static void tt_store_w(uint64_t key, int value, int move, int depth, int flag, int ply, int wid);
static void tt_store(uint64_t key, int value, int move, int depth, int flag, int ply) { tt_store_w(key, value, move, depth, flag, ply, 0); }
static void tt_store_w(uint64_t key, int value, int move, int depth, int flag, int ply, int wid) {
    if (tl_nostore) return;
    TTEntry *e = &tt[(key & tt_mask) * 2];
    uint64_t d0 = ld(&e[0].data), d1 = ld(&e[1].data);
    int m0 = (ld(&e[0].key) ^ d0) == key, m1 = (ld(&e[1].key) ^ d1) == key;
    int slot;
    uint64_t old;
    if (m0) slot = 0, old = d0;
    else if (m1) slot = 1, old = d1;
    else {
        // 古い世代か浅いほうを置き換える
        int s0 = d_depth(d0) - (d_gen(d0) != tt_gen) * 64;
        int s1 = d_depth(d1) - (d_gen(d1) != tt_gen) * 64;
        slot = (s0 <= s1) ? 0 : 1;
        old = 0;
        if (tt_stat) {
            uint64_t dv = slot ? d1 : d0;
            if (d_flag(dv) && d_gen(dv) == tt_gen) tt_nev++;
        }
    }
    if (tt_stat) tt_nst++;
    int same = m0 || m1;
    if (same && move < 0) move = d_move(old);   // 手の情報は残す
    if (same && d_gen(old) == tt_gen && depth < d_depth(old) - 2 && flag != TT_EXACT) return;
    if (depth < -100) depth = -100;
    if (depth > 100) depth = 100;
    uint64_t d = (uint64_t)(uint16_t)value_to_tt(value, ply) | (uint64_t)(uint16_t)move << 16 |
                 (uint64_t)(uint8_t)depth << 32 | (uint64_t)(uint8_t)flag << 40 | (uint64_t)tt_gen << 48 | (uint64_t)(uint8_t)((wid & 0xFF) > 255 ? 255 : (wid & 0xFF)) << 56 | (uint64_t)(wid >> 8 & 1) << 42 | (uint64_t)(wid >> 9 & 1) << 43;   // wid のビット 8 = 案 HR の安定の印、ビット 9 = 案 LX の入れ替わりの印
    st(&e[slot].key, key ^ d);
    st(&e[slot].data, d);
}

// ---------------------------------------------------------------- 共通

#define MAX_THREADS 16

typedef struct {
    Board *b;
    long nodes;
    long max_nodes;
    int stop;
    int dgated;     // 劣勢 (1) / 優勢 (2) の局面で本探索を早めに止め、残りを詰みの確かめ・自分の VCT の続きに回した (dgate)
    int own_unknown;   // ルートの自分の VCT (df-pn) を打ち切りで決められなかった
    int id;             // 0 = 主スレッド (時間を見る・手を決める)
    double t0;
    int hard_ms;
    int seldepth;
    int root_depth;
    int killer[MAX_PLY][2];
    int rk[MAX_PLY];        // 案 BT: ずれの killer (切った静かな手 − 直前の相手の手、0 = なし)
    int pv[MAX_PLY][MAX_PLY];
    int pvlen[MAX_PLY];
    int ph[3][2][PH_CLASSES];   // パターン履歴: [手番の色][0 = 自分の形、1 = 相手の形][4 方向の線パターンの組 (並べ替えて同じものは 1 つ)]
    int history[3][NCELL];  // 前の手の情報を少し残す (search_root で 1/4 に)
    uint32_t tzmark[NCELL]; // 脅威圏の点の印 (== tzgen なら圏内)。gen_moves の間だけ使う
    uint32_t tzgen;
    int seval[MAX_PLY];     // 節点の静的評価 (手の数の枝刈り・futility の「評価が良くなっているか」用)
    int excl[MAX_PLY + 1];  // singular 延長の確かめで読まない手 (その手数の節点、-1 = なし)
    uint8_t mvty[MAX_PLY];  // rs: その手数で打った手の種類 (案 BL)
    uint8_t natt[MAX_PLY];  // ns: その手数で打った手が自分の三・四を作ったか (続けての攻めの判定)
    uint8_t xhalf[MAX_PLY]; // ext_three == 2 の半手の延長の繰り越し (その手数の節点に渡る)
    int keep_off;       // gen_moves: keep4 を使わない (ルートで相手に VCF/VCT があるとき。四が受けの手段になる)
    int drop4;          // gen_moves: 相手の活三を受ける節点で、受けにならない自分のただの四を除く
    uint32_t vid[MAX_PLY + 1];   // 案 HT: その手数の節点に入った回数 (祖父母の節点の見分け)
    uint32_t sib_gp[MAX_PLY + 1]; // 案 HT: sib_cw を書いたときの祖父母の vid
    int16_t sib_cw[MAX_PLY + 1];  // 案 HT: 同じ祖父母の下で最後に終わった all 節点の惜しかった手の順位
    int16_t pred[MAX_PLY + 3];     // 案 JC: 親がこの節点への手を削った量 (RSU 単位、削らずに読んだら 0)
    int16_t cutcnt[MAX_PLY + 3];   // 案 IH: その手数で beta を超えた節点の数 (2 手上の節点に入るたびに 0 に戻す)
    int16_t cbest[MAX_PLY + 2];   // 案 IA: その手数の節点が返した最善手 (子の反駁の手、-1 = 不明)
    int16_t sq[MAX_PLY + 2][8];   // 案 MY (16.128): その節点で前に読んだ兄弟の手を反駁した読み筋 (相手の反駁 + 自分の最善の受け + ...)
    uint8_t sqn[MAX_PLY + 2];
    int16_t rl[MAX_PLY + 2][8];   // 案 LP: その手数の節点の最善の読み筋 (PV でない節点も、先頭 8 手まで)
    uint8_t rll[MAX_PLY + 2];
    int ralpha;   // 案 ME: 根の alpha (根の手を読む直前の値)
} Ctx;

static Ctx ctxs[MAX_THREADS];
static Board boards[MAX_THREADS];   // 補助スレッド用の盤のコピー
// 詰み専用スレッド (smp_solver) と αβ のスレッドの間で共有するもの
static volatile uint8_t g_lost[NCELL];   // 1 = その根の手を打つと相手に VCT がある (証明済み)
static volatile int g_cur_best = -1;      // 主スレッドの今の最善手
static volatile int g_solver_win = -1;    // 詰み専用スレッドが見つけた自分の勝ちの手
static int n_threads = 1;
static int g_abort;                 // 1 = 先読み (ポンダー) を止める
static int g_stop;                  // 主スレッドが探索を終えたら 1 (補助スレッドを止める)

void search_set_threads(int n) {
    n_threads = n < 1 ? 1 : n > MAX_THREADS ? MAX_THREADS : n;
}

// 新しい対局: 置換表は局面のハッシュで引くので前の対局の内容も正しいまま使える (消さない)。
// 全体を消すと 128MB の確保直後は数百 ms かかる (ページの割り当て) ので、ルールや評価が変わった時だけ消す
static void rs_sv_clear(void);   // 案 SV (rs.inc)
void search_new_game(void) {
    tt_alloc();
    for (int i = 0; i < MAX_THREADS; i++) memset(ctxs[i].history, 0, sizeof ctxs[i].history), memset(ctxs[i].ph, 0, sizeof ctxs[i].ph);
    rs_sv_clear();   // 案 SV の数は対局ごとに消す (前の対局で数えた値を持ち越さない)
}

// 対局の前 (START の応答の前、持ち時間の外) に呼ぶ: 置換表と各スレッドの詰み探索の表を確保して全ページに触れておく。
// 触れていないページは最初に使う時に OS が割り当てる (1 ページごとに割り込み)。対局ごとに新しいプロセスで始めると
// 最初の 2〜3 手がこれで遅くなり、複数スレッドでは割り当てが競合してさらに遅くなる (2 スレッドで最初の手が 1 段浅くなっていた)
void search_warmup(void) {
    tt_alloc();
    if (tt && !tt_warm) {
        if (!tt_used) memset(tt, 0, (tt_mask + 1) * 2 * sizeof(TTEntry));
        tt_warm = 1;
    }
    for (int t = 0; t < n_threads; t++) fvcf_warm(t), tss_warm(t), tz_warm(t);
    dfpn_warm();
    ts_warm();
}

static void cs_tt_clear(void);
void search_clear_tt(void) {
    cs_tt_clear();
    if (tt && tt_used) memset(tt, 0, (tt_mask + 1) * 2 * sizeof(TTEntry));   // 確保したばかりなら 0 のまま
    tt_used = 0;
    tt_gen = 0;
    tz_clear();
    tp_clear();
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec * 1e-6;
}

static inline int restricted(const Board *b, int color) {
    return color == BLACK && rule_has_forbidden(&b->rule);
}

static inline int legal(Board *b, int color, int q) {
    return !restricted(b, color) || !board_is_forbidden(b, q);
}

// 盤上の空点で color のパターンが p4 の点を 1 つ探す (なければ -1)。形のある点は石から 5 マス以内にしかない
// (五・四の点は 2 マス以内に石があるので、候補の空点 board_cand_row だけを見ればよい。p4 は P4_BLOCK4 以上のこと)
static int find_cell(const Board *b, int color, int p4) {
    int x0, x1, y0, y1;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    for (int y = y0; y <= y1; y++) {
        int q0 = to_pos(0, y);
        for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {
            int q = q0 + __builtin_ctz(row);
            if (b->pat4[color][q] == p4) return q;
        }
    }
    return -1;
}

// color が (禁じ手でなく) 打てる達四・四四の点があるか。あればその点、なければ -1
static int legal_flex4(Board *b, int color) {
    if (!b->p4cnt[color][P4_FLEX4]) return -1;
    int x0, x1, y0, y1;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    for (int y = y0; y <= y1; y++) {
        int q0 = to_pos(0, y);
        for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {
            int q = q0 + __builtin_ctz(row);
            if (b->pat4[color][q] == P4_FLEX4 && legal(b, color, q)) return q;
        }
    }
    return -1;
}

// 着手 m を通る 4 本の直線の上 (±5) で color のパターンが p4 の空点を 1 つ探す (なければ -1)。legal = 1 なら禁じ手を除く
static int find_on_lines(Board *b, int m, int color, int p4, int legal_only) {
    for (int d = 0; d < 4; d++) {
        int off = DIR_OFFSET[d];
        for (int k = -5; k <= 5; k++) {
            int q = m + k * off;
            if (k && b->cell[q] == EMPTY && b->pat4[color][q] == p4 && (!legal_only || legal(b, color, q))) return q;
        }
    }
    return -1;
}

// 唯一の p4 の点 (数が 1 のとき) を、直前の 2 手を通る線から先に探す (多くは直前の手が作る。見つからなければ全体を探す)
static int find_unique_cell(Board *b, int color, int p4) {
    for (int i = 1; i <= 2 && i <= b->nmoves; i++) {
        int q = find_on_lines(b, b->moves[b->nmoves - i], color, p4, 0);
        if (q >= 0) return q;
    }
    return find_cell(b, color, p4);
}

// legal_flex4 の有無だけ (禁じ手のない側は数だけで決まる。禁じ手のある側は直前の 2 手を通る線から先に探す)
static inline int has_flex4(Board *b, int color) {
    if (!b->p4cnt[color][P4_FLEX4]) return 0;
    if (!restricted(b, color)) return 1;
    for (int i = 1; i <= 2 && i <= b->nmoves; i++)
        if (find_on_lines(b, b->moves[b->nmoves - i], color, P4_FLEX4, 1) >= 0) return 1;
    return legal_flex4(b, color) >= 0;
}

// 案 MA (16.100): 「一手で消せない四の線」の数を空点の集計だけで近く求める。四にできる点 (止め四の点 n4 個、四四・達四の点 n44 個) から、
// 線の数 ≒ (n4 + 2 n44) / 2、一手で消せる線の数の最大 ≒ (n44 があれば 2、なければ 1)。盤の窓を数えた値と 324 局面の 95% で一致する
static inline int threat_rest(const int16_t *cnt) {
    int n4 = cnt[P4_BLOCK4] + cnt[P4_BLOCK4_PLUS] + cnt[P4_BLOCK4_FLEX3], n44 = cnt[P4_FLEX4];
    int r = (n4 + 2 * n44) / 2 - (n44 ? 2 : n4 ? 1 : 0);
    return r > 0 ? r : 0;
}

// 手番 me、空点の集計 vsum / p4cnt の局面の評価 (bmv_me / bmv_op は盤 b を見る)
static inline int evaluate_sums_raw(const Board *b, int me, const int32_t *vsum, const int16_t (*p4cnt)[P4_COUNT]) {
    int op = opp_color(me);
    const EvalParams *w = &g_eval_params;
    int osc = w->opp_scale;
    if (w->opp_early && b->nmoves < w->early_n)   // 案 BO: 序盤の相手側の割合 (opp_smooth = 1 なら石の数に沿ってなめらかに戻す)
        osc = w->opp_smooth ? w->opp_early + (w->opp_scale - w->opp_early) * b->nmoves / w->early_n : w->opp_early;
    if (w->opp_late && b->nmoves >= w->late_n) {
        // 案 DE: 終盤 (石が late_n 個以上) は相手側の割合を、20 石かけて opp_late へ寄せる
        int t = b->nmoves - w->late_n;
        osc = w->opp_scale + (w->opp_late - w->opp_scale) * (t < 20 ? t : 20) / 20;
    }
    long va = vsum[me], vo = (long)vsum[op] * osc / 64, v = va - vo;
    if (w->tens) {
        long f = (va + vo - w->tens_s0) * w->tens / w->tens_s0;   // /64
        if (f < -32) f = -32;
        if (f > 64) f = 64;
        v += v * f / 64;
    }
    v += w->tempo;
    if (w->bmv_me | w->bmv_op) {
        int x0 = b->size, x1 = -1, y0 = b->size, y1 = -1;
        for (int i = 0; i < b->nmoves; i++) {
            int x = pos_x(b->moves[i]), y = pos_y(b->moves[i]);
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        x0 = x0 > 2 ? x0 - 2 : 0, y0 = y0 > 2 ? y0 - 2 : 0;
        x1 = x1 + 2 < b->size ? x1 + 2 : b->size - 1, y1 = y1 + 2 < b->size ? y1 + 2 : b->size - 1;
        const int16_t *vme = g_cell_value[me], *vop = g_cell_value[op];
        int mm = 0, mo = 0;
        for (int y = y0; y <= y1; y++) {
            int q = to_pos(x0, y);
            for (int x = x0; x <= x1; x++, q++) {
                if (b->cell[q] != EMPTY || !b->near[q]) continue;
                int a = vme[board_pidx(b, me, q)], o = vop[board_pidx(b, op, q)];
                if (a > mm) mm = a;
                if (o > mo) mo = o;
            }
        }
        v += (long)mm * w->bmv_me / 64 - (long)mo * w->bmv_op / 64;
    }
    if (w->cont) {
        // 案 DJ: 取り合いの点。自分も相手も「二つの線の形が重なる点」(pat4 が cont_th 以上) は、先に打った方が両方の得をする。
        // 手番側はその点を先に取れるので、点の数 × cont を足す (盤を見るので、葉の近道 (盤を動かさない評価) は使わない)
        int cnt = 0, th4 = w->cont_th ? w->cont_th : P4_FLEX2_2X;
        int x0, x1, y0, y1;
        board_area(b, 2, &x0, &x1, &y0, &y1);
        for (int y = y0; y <= y1; y++) {
            int q = to_pos(x0, y);
            for (int x = x0; x <= x1; x++, q++)
                if (b->cell[q] == EMPTY && b->pat4[me][q] >= th4 && b->pat4[op][q] >= th4) cnt++;
        }
        v += cnt * w->cont;
    }
    const int (*th)[THREAT_COUNT] = w->threat[me == BLACK ? 0 : 1];
    int bm = eval_threat_bits(p4cnt[me]), bo = eval_threat_bits(p4cnt[op]);
    for (int k = 0; k < THREAT_COUNT; k++) {
        if (bm >> k & 1) v += th[0][k];
        if (bo >> k & 1) v += th[1][k];
    }
    if (w->cnt_f3_me | w->cnt_f3_op | w->cnt_b4_me | w->cnt_b4_op) {
        const int16_t *cm = p4cnt[me], *co = p4cnt[op];
        int f3m = cm[P4_FLEX3] + cm[P4_FLEX3_PLUS] + cm[P4_FLEX3_2X], f3o = co[P4_FLEX3] + co[P4_FLEX3_PLUS] + co[P4_FLEX3_2X];
        int b4m = cm[P4_BLOCK4] + cm[P4_BLOCK4_PLUS] + cm[P4_BLOCK4_FLEX3], b4o = co[P4_BLOCK4] + co[P4_BLOCK4_PLUS] + co[P4_BLOCK4_FLEX3];
        if (f3m > 8) f3m = 8;
        if (f3o > 8) f3o = 8;
        if (b4m > 8) b4m = 8;
        if (b4o > 8) b4o = 8;
        v += f3m * w->cnt_f3_me - f3o * w->cnt_f3_op + b4m * w->cnt_b4_me - b4o * w->cnt_b4_op;
    }
    if (w->thd_w | w->o4_w) {
        // 案 LZ (16.99): 脅威の多い側を有利に見すぎる偏り (THINKING_LOG 15.40: 古典 Rapfi の値とのずれが脅威の差に比例する) を、差を切った足し算で戻す
        const int16_t *cm = p4cnt[me], *co = p4cnt[op];
        int f3m = cm[P4_FLEX3] + cm[P4_FLEX3_PLUS] + cm[P4_FLEX3_2X], f3o = co[P4_FLEX3] + co[P4_FLEX3_PLUS] + co[P4_FLEX3_2X];
        int b4m = cm[P4_BLOCK4] + cm[P4_BLOCK4_PLUS] + cm[P4_BLOCK4_FLEX3], b4o = co[P4_BLOCK4] + co[P4_BLOCK4_PLUS] + co[P4_BLOCK4_FLEX3];
        int d = (f3m + b4m) - (f3o + b4o);
        if (d > w->thd_c) d = w->thd_c;
        if (d < -w->thd_c) d = -w->thd_c;
        v += d * w->thd_w;
        if (b4o > w->o4_t) v += (b4o - w->o4_t) * w->o4_w;
    }
    if (w->or_w | w->mr_w) {
        // 案 MA (16.100): 古典 Rapfi の値とのずれ (15.40 の 324 局面) は、相手の「一手で消せない四の線」1 本ごとに −66 (±14、Rapfi の単位)。
        // G2 は相手の散らばった止め三を重く見すぎる
        int ro = threat_rest(p4cnt[op]), rm = threat_rest(p4cnt[me]);
        if (ro > w->or_c) ro = w->or_c;
        if (rm > w->or_c) rm = w->or_c;
        v += ro * w->or_w - rm * w->mr_w;
    }
    if (w->race) {   // 脅威の速さの比べ (eval.h、既定は無効)
        int m = eval_threat_level(p4cnt[me]), o = eval_threat_level(p4cnt[op]);
        v += o >= m ? w->race_own[m] : -w->race_opp[o];
    }
    if (v > 20000) v = 20000;
    if (v < -20000) v = -20000;
    return (int)v;
}

// 案 MU (16.125): G2 は自分の攻め (三) を好み、相手の伸びる点を先に取らない (16.124)。G2 の評価式を入れた Rapfi も三を好むので評価の形から来る (16.125)。
// 手番側の和と相手側の和の扱いの差 (opp_scale 49/64・手番別の脅威の加点) を、色を入れ替えた評価との差の半分で消し、手番の点は定数 symt で残す。sym % だけ混ぜる
// 案 PV (15.85): 突き合わせ検査で見つけた葉の評価の違い。診断用の古典 Rapfi (sw1) の葉は「今の局面の値 × 137/256 + 1 手前の局面の値 (今の手番から見て) × 122/256」
// (白は 138/125) で、相手側の割合・手番の点・脅威の加点がない (自分と相手の空点の値の差だけ)。G2 の葉は今の局面だけを見て、相手側 49/64・手番の点・脅威の加点を使う。
// ev_bl = 1: sw1 と同じ形 (空点の値の差を 2 つの局面で混ぜる)、2: G2 の評価を 2 つの局面で混ぜる、3: 空点の値の差だけ (混ぜない)。既定 0 (今のまま)
static int g_evbl;
static inline int evaluate_sums(const Board *b, int me, const int32_t *vsum, const int16_t (*p4cnt)[P4_COUNT]) {
    if (g_evbl) {
        int op = opp_color(me), wc = me == BLACK ? 137 : 138, wp = me == BLACK ? 122 : 125;
        const int32_t *pv;
        const int16_t (*pc)[P4_COUNT];
        if (vsum != b->vsum) pv = b->vsum, pc = (const int16_t (*)[P4_COUNT])b->p4cnt;   // 盤を動かさない葉: 1 手前 = 今の盤
        else if (b->nmoves > 0) pv = b->sums_before[b->nmoves - 1].vsum, pc = (const int16_t (*)[P4_COUNT])b->sums_before[b->nmoves - 1].p4cnt;
        else pv = vsum, pc = p4cnt;
        if (g_evbl == 1) return (int)(((long)wc * (vsum[me] - vsum[op]) + (long)wp * (pv[me] - pv[op])) / 256);
        if (g_evbl == 3) return vsum[me] - vsum[op];
        int vc = evaluate_sums_raw(b, me, vsum, p4cnt), vp = -evaluate_sums_raw(b, op, pv, pc);
        if (vc <= -15000 || vc >= 15000) return vc;
        return (wc * vc + wp * vp) / 256;
    }
    int v = evaluate_sums_raw(b, me, vsum, p4cnt);
    const EvalParams *w = &g_eval_params;
    if (w->sym && v > -15000 && v < 15000) {
        int vo = evaluate_sums_raw(b, opp_color(me), vsum, p4cnt);
        int s = (v - vo) / 2 + w->symt;
        v = (v * (100 - w->sym) + s * w->sym) / 100;
    }
    return v;
}

int evaluate(const Board *b) {
    return evaluate_sums(b, board_side(b), b->vsum, (const int16_t (*)[P4_COUNT])b->p4cnt);
}

// 調整できる探索の値 (INFO p_<名前> <値> で変えられる。search_set_param)
static struct {
    int qdepth;     // 静止探索の深さの限度 (四と防ぎの手数)
    int q_min_p4;   // 静止探索で読む自分の四の最低の形 (P4_BLOCK4 / P4_BLOCK4_PLUS / P4_BLOCK4_FLEX3)
    int soft_pct;   // 上限時間の何 % を過ぎたら次の反復を始めないか (think.c が使う)
    int vct_pct;    // ルートの VCT に使う時間 (上限時間の %)。0 = 使わない
    int vct_depth;  // ルートの VCT の深さ (攻めの手数)
    int def_restrict;   // 1 = 相手に VCF があればルートの候補を vcf_defenses の手 (受けの上位集合) に絞る
    int lmp_mul;        // 浅い所の手数打ち切りの手数の倍率 (%)
    int lmr_moves;      // 何手目から深さを削るか
    int cand_min;       // ルート以外で、点 (攻め+守り) がこれ未満の戦術的でない手は 2 手目以降読まない
    int ext_three;      // 1 = 活三 (相手に受けを強いる手) は深さを減らさない (延長)。延長はルートの深さの 2 倍まで。2 = 半手だけ延長 (2 手で 1 手分)
    int vctdef_pct;     // 相手の VCT への受け (vct_defenses) に使う時間 (上限時間の %)。0 = 使わない
    int unstable_pct;   // 直前の反復で最善手が変わったら、次の反復を始めない目安を何 % に延ばすか
    int no_leaf_probe;  // 1 = 葉の手前で盤を変えずに評価する近道を使わない (確かめ用)
    int leaf_vcf;       // 末端 (深さ 0) で手番側に四があれば VCF を調べるノード数の上限。0 = 調べない
    int leaf_vcf_depth; // 末端の VCF の深さ (攻めの手数)
    int tz;             // 1 = 脅威圏探索: 深さ tz_depth 以上の節点で、パスしたら相手に VCF があれば手を圏 (tz.c) に絞る
    int tz_depth;
    int tz_nodes;       // 脅威圏の VCF 探索のノード数の上限
    int tz_ext;         // 1 = 圏に絞った節点では深さを減らさない (延長。ルートの深さの 2 倍まで)
    int nmp;            // 1 = 脅威を確かめた null move 枝刈り: パスしても相手に VCF がなく、パスして浅く読んでも beta 以上なら打ち切る
    int nmp_depth;      // null move を試す最低の深さ
    int nmp_r;          // null move の深さの削減 (基本値。深さ 6 ごとに +1)
    int own_vcf;        // 深さ own_vcf 以上の節点で手番側の VCF を調べ、あれば勝ち (0 = 調べない)
    int ext_four;       // 1 = 四を作る手 (相手は止めるしかない) も深さを減らさない (延長。ルートの深さの 2 倍まで)
    int ext_limit;      // 延長の上限: ply + depth < ext_limit * ルートの深さ / 2
    int lmr_log;        // 0 = 従来の LMR。正なら削減 = ln(深さ) * ln(手の順番) * 100 / lmr_log (深い所ほど遅い手を大きく削る)
    int lmr_log_min;    // lmr_log を使う残り深さの下限 (それより浅い節点は従来の LMR)。短い持ち時間で悪化させないため
    int lmr_pv;         // lmr_log のとき PV の節点での削減を何 % にするか
    int tact_own;       // 自分のこの形 (Pattern4) 以上を作る手を「戦術的」(LMP・LMR をしない) とする
    int tact_def;       // 相手のこの形以上の点をふさぐ手を「戦術的」とする
    int bfm, bfm_d, bfm_k, bfm_margin, bfm_pct, bfm_share, bfm_veto;   // 最良優先の木 (bfm = 1): ルートから最善の筋をたどって葉を広げ、葉は深さ bfm_d の探索で点を付ける (既定 0)
    int ch, ch_depth;         // 補正の履歴: 深く読んだ値と静的評価のずれを脅威の数の組ごとに対局中に覚え、葉の評価に足す (ch = 重み /64、0 = 使わない)
    int keep4, keep4_def;     // 脅威の温存: 受けにならない自分のただの四 (相手の pat4 < keep4_def) を候補から外す。1 = ルートだけ、2 = 木の全体 (既定 0)
    int defer4, defer4_def;   // 受けにならない自分のただの四を残り深さ defer4 以下で後回し (読まない)。四は後でも打てる (既定 0)
    int def_own4;       // 0 = 相手の活三を受ける節点で、自分に VCF がなければ受けにならない自分のただの四を読まない
    int def_vcf_nodes, def_vcf_depth, def_vcf_min, def_own4_depth;   // その VCF の確かめのノード数・深さ
    int lmr_pol, lmr_pol_max;   // policy のとき、点が最大の手より lmr_pol 低いごとに LMR を 1 手増やす (最大 lmr_pol_max)。0 = しない
    int policy;         // 1 = 手の並べ方に policy_data.c の重みを使う、2 = 四を作る手は今の点のまま
    int def_line;       // 1 = 相手の活三への受けを、達四の点を通る線の上の点 (と自分の四) に絞る
    int vct_dfpn;       // 1 = ルートの VCT (vct_pct) を証明数探索 (dfpn.c) で調べる (既定。0 = vct_solve)
    int smp_idle;   // 1 = 補助スレッドは作るだけで何もしない (原因調べ用)
    int asym_own, asym_opp, asym_lmr;   // 案 Z: 非対称の幅。根の手番側の節点 / 相手の節点で、手の数の枝刈りの手数を % で変える (既定 100 / 100)
    int smp_tt, smp_skip;   // 補助スレッド: 置換表に書く (既定 1)、深さを飛ばす (既定 1)
    int smp_pick;       // 1 = 補助スレッドの結果 (勝ちの読み切り・より深い反復) も使う
    int smp_par;        // 1 = 複数スレッドのとき、ルートの詰み探索 (df-pn・ts) の間も補助スレッドに αβ を読ませる
    // 探索の組み直し (rs.inc、THINKING_LOG 14 章)
    int rs, rs_ql, rs_c5, rs_lmr, rs_rpv, rs_rcut, rs_r4, rs_r3, rs_rh, rs_mcp, rs_ma, rs_mb, rs_triv, rs_fut, rs_raz, rs_hist, rs_iir, rs_aimp, rs_ttext, rs_root, rs_ext3, rs_ext4, rs_tact, rs_nm, rs_nmd, rs_fu, rs_rpol, rs_rcm, rs_rhc, rs_rfu, rs_rf3, rs_rf4, rs_hp, rs_hpd, rs_rshare, rs_rage, rs_rctx, rs_rfold, rs_tred, rs_tredm, rs_rcol, rs_rkill, rs_lz, rs_lzr, rs_lzq, rs_rvit, rs_e3s, rs_e3m, rs_only, rs_onlyt, rs_hlmr, rs_hrcm, rs_warm, rs_qlp, rs_qlq, rs_seed, rs_seedd, rs_seedr, rs_seedm, rs_seedx, rs_seedt, rs_loc, rs_locd, rs_tdef, rs_vol, rs_volpv, rs_asym, rs_l2, rs_l2d, rs_l2n, rs_l2c, rs_l2m, rs_l2x, rs_l2p, rs_razd, rs_se, rs_sete, rs_sem, rs_sed, rs_sedm, rs_sex, rs_sex2, rs_semc, rs_seneg, rc, rc_ql, rc_lmr, rc_rt, rc_rd, rc_rh, rc_ma, rc_mb, rc_fut, rc_raz, rc_razd, rc_se, rc_sem, rc_dx, rs_tz, rs_tzd, rs_tzn, rs_tzx, rs_tzr, rs_tzv, rs_tzvd, rs_tzvn, ws_pct, ws_ver, ws_tact, ws_ext3, ws_dmax, rs_tactd, rs_tactr, soft_early, early_ply;
    int rs_fast;        // 1 = rs の手の生成・並べ方の点・最初の手の選び出しを 1 回の繰り返しで (速さだけ。同じ木。0 = 前の作り、確かめ用)
    int rs_po, rs_pod;  // 案 GC: 1 手先の評価で上位 rs_po 手を並べ直す (残り 2〜rs_pod 手の、置換表の手がない節点。0 = 使わない)
    int rs_f4d, rs_f4dd;  // 案 GD: 置換表の手がない残り 2〜rs_f4dd 手の節点で、ただの四の並べ方の点を rs_f4d 下げる (0 = 使わない)
    int rs_gap, rs_gapd;  // 案 GE: 残り rs_gapd 手未満の PV でない節点で、形の点が候補の最大より rs_gap 以上低い四でない手を読まない (0 = 使わない)
    int rs_tc, rs_tcm;  // 案 GF/GI: 残り rs_tc 手未満の PV でない節点で、1 手目の後は脅威の手 (四・三・ふさぐ手) だけ読む。1 手目が alpha − rs_tcm 未満の時だけ (0 = 使わない)
    int rs_lf, rs_lfa;  // 案 GH: 残り rs_lf 手未満の節点で、削る静かな手は葉まで削る (rs_lfa = 1 なら削りのない残り 2 手の節点でも 2 手目以降を葉で見る)
    int rs_mcpf, rs_mcs, rs_mcpt, rs_mcdk, rs_mcpk, rs_qr, rs_qrt, rs_wm, rs_ws, rs_wd, rs_wk, rs_wr, rs_tq, rs_tqr, rs_sv, rs_sr, rs_su, rs_wl, rs_pp, rs_pm, rs_ht;   // rs_ht: 案 HT (置換表に順位がない all 節点で、残り rs_ht 手以下なら、同じ祖父母の下のいとこ節点の順位を使う)
    int rs_htx, rs_htl, rs_htt, rs_wq, rs_wx, rs_wy, rs_wym, rs_e4d, rs_py, rs_pyd, rs_pyp, rs_pym, rs_lmrd, rs_lmrdd, rs_ia, rs_xd, rs_xdm, rs_xsm, rs_ic, rs_icd, rs_pc, rs_pcd, rs_pcr, rs_pcn, rs_pcm, rs_lb, rs_lbm, rs_cc, rs_cct, rs_idd, rs_idr, rs_idm, rs_kc, rs_xe, rs_ts, rs_tsm, rs_nr, rs_nrr, rs_cv, rs_cvr, rs_cvd, rs_cvm, rs_aw, rs_awm, rs_xa, rs_xu, rs_xdr, rs_mpv, rs_mpvw, rs_mpvm, rs_mr, rs_mrd, rs_mrn, rs_sd, rs_sdp, rs_sdx, rs_r4x, rs_r4xp, rs_e4p, rs_e4pm, rs_rxd, rs_xd2, rs_hd, rs_hdu, rs_hdd, rs_hdm, rs_lvt, rs_lvk, rs_lvr, rs_p1, rs_p1d, rs_dom, rs_domd, rs_domk, rs_domr, rs_le, rs_lem, rs_lp, rs_lpn, rs_fx, rs_fxd, rs_fxm, rs_pvx, rs_bk, rs_bkt, rs_bkn, rs_bkm, rs_b43, rs_b43d, rs_dz, rs_dzl, rs_dzm, rs_rl, rs_rlm, rs_mcx, ws_me, rs_mep, rs_mepm, rs_mepc, rs_mepw, rs_mepk, rs_meps, rs_mepg, rs_dfr, rs_dft, rs_dfp, rs_dfm, rs_mepd, rs_tf, rs_mvt, rs_mva, rs_mvd, rs_trp, rs_sq, rs_sqk, rs_sqm, rs_ans, rs_anst, rs_dfx, rs_razm, rs_razq, rs_lnf, rs_lnfd, rs_xq, rs_xqw, rs_xqm, rs_etc, rs_etcd, rs_etcm;   // rs_etc..: 案 NF (子の局面の置換表で先に切る ETC、ビット 1 数えるだけ・2 切る、残り rs_etcd 手以上、16.133)   // rs_xq..: 案 XQ (葉の値を、熱い点を rs_xq 手交換した後の評価と rs_xqw % 混ぜる。|葉の値 − 窓| が rs_xqm 点以内の葉だけ (0 = すべて)、15.64)   // rs_lnf/rs_lnfd: 案 NE (孤立した四を読まない、ビット 1 非 PV・2 PV、相手の形 rs_lnfd 未満の点だけ、16.132)   // rs_tf: 案 TF (速さ、残り rs_tf 手以下の節点で置換表の手を先に読み、切れたら手を生成しない。木は同じ、0 = 使わない、17.14)   // rs_mv*: 案 MW (MG の P を根の側の形勢で選ぶ、16.126、差なし)   // rs_mepd: 案 MS (MG の細い節点で相手の形が rs_mepd 以上の点の受けを手数の枝刈りから外す、16.123)   // rs_df*: 案 MR (根が押されているとき根に近い相手の節点の静かな手の削りを減らす、16.122)   // rs_mepg: 案 MN (根が白のとき MG の細い節点で、相手の三・四の点 1 個ごとに手数を rs_mepg/10 手足す = HG の幅を白番だけ、16.116)   // rs_mepk/rs_meps: 案 MM (根の反復の深さが rs_mepk を超えた rs_meps 段ごとに MG の P を 1 手遅らせる、16.114)   // rs_mep/rs_mepm: 案 MG (根から rs_mep 手目より深い節点だけ細い形、ビット 1: PV は広いまま、16.110)   // ws_me: 案 MF (勝ちを読む探索 ws を ME の形に、16.109)   // rs_rl/rs_rlm: 案 ME (Rapfi 型の削りの式、ビット 1: HN も残す、16.108)  rs_mcx: 案 ME の手数の枝刈りで四も刈る   // rs_dz/rs_dzl/rs_dzm: 案 MD (手番側の静的評価の大きさが rs_dz 以上の節点だけ、手数の枝刈りを HA に (ビット 1)・削りを rs_dzl % に (ビット 2)、16.107)   // rs_b43/rs_b43d: 案 MC (相手に四三の点があり活三がない節点は受けと自分の四だけ生成、残り rs_b43d 手以上、16.105)   // rs_bk..: 案 MB (相手の形が rs_bkt 以上の点をふさぐ手の削った読みが alpha − rs_bk 点以内で落ちたら読み直す。相手の三・四の点が rs_bkn 以上の節点だけ。rs_bkm ビット 1: 元の深さで、0: 削りを 1 段減らして、16.103)   // rs_fx..: 案 LX (前の読みで置換表の手と違う手が alpha を超えた節点を、次に深く読むとき rs_fx/4 段延ばす。残り rs_fxd 手以上、rs_fxm ビット 1: PV の節点も) rs_pvx: 案 LY (PV の節点を rs_pvx/4 段延ばす)、16.98   // rs_lp/rs_lpn: 案 LP (1 手目が alpha を超えなかった節点で、反駁の読み筋の先頭 rs_lpn 手のどれとも生きた窓を共有しない静かな手を rs_lp/4 段多く削る、16.97)   // rs_le/rs_lem: 案 LE (1 手目が alpha を超えなかった節点で、反駁の手と同じ関係する窓に入らない静かな手を rs_le/4 段多く削る。rs_lem ビット 2: 相手の直前の手の窓に入る手も残す、16.96)   // rs_dom..: 案 LD (支配された点: 関係する窓がすべて 1 本の線にあり、その窓をすべて含みもっと多くの窓を持つ空点が同じ線にある手。ビット 1 読まない・2 rs_domr/4 段削る・4 関係する窓のない点も、残り rs_domd 手以上、窓は石 rs_domk 個以上、16.95)   // rs_p1/rs_p1d: 案 LB (根から rs_p1d 手目までの刈り込みを止める、ビット 1 手数・2 削り・4 節点、16.91)   // rs_lvt/rs_lvk: 案 KA (三以上を作れる点が rs_lvt 点以上の葉の評価を rs_lvk % 0 に寄せる、16.89)   // rs_hd..: 案 JC (親の削りが rs_hdu 以上で親の手が悪くなっていなければ 1 段深く、rs_hdd 以上で評価の和が rs_hdm より上なら 1 段浅く、16.87)   // rs_xd2: 案 JB (IB で最善 + rs_xd2 より上の手は 2 段深く読み直す、16.86)   // rs_rxd: 案 IZ (根で削った手が alpha を rs_xdm 点以上超えたら 1 段深く読み直す、rs_root と組、16.85)   // rs_r4x/rs_r4xp: 案 IW (根から rs_r4xp 手目までの四を rs_r4x/4 段延長、16.84)   // rs_sd..: 案 IV (PV の 1 手目の値が前の反復の値より rs_sd 点以上落ちたら rs_sdx/4 段深く読み直す、根から rs_sdp 手目まで、16.83)   // rs_mr..: 案 IU (手数で切る手でも打った後の静的評価が alpha + rs_mr より上なら rs_mrn 手まで残す、残り rs_mrd 手以上、16.82)   // rs_mpv..: 案 IT (根の 2 番目の手を alpha − rs_mpvw の窓で正確に読み、2 反復の平均が rs_mpvm 点以上高ければその手を打つ、16.81)   // rs_xdr: 案 IS (IB の深く読み直す基準を alpha にする、16.80)   // rs_xu: 案 IR (削っていない 2 手目以降が alpha を最善 + rs_xdm 以上超えたら 1 段深く確かめる、ビット 1 非 PV・2 PV、16.79)   // rs_xa: 案 IQ (削りが 1 段の手がわずかに alpha を超えたら読み直さない、16.78)   // rs_aw/rs_awm: 案 IP (根の窓を外れたら rs_aw 点から倍々に広げ、rs_awm 点を超えたら全幅、16.77)   // rs_cv..: 案 IO (子の置換表の値で手ごとに削りを ±rs_cvr/4 段、16.76)   // rs_nr/rs_nrr: 案 IN (削りが rs_nrr/4 段以上の手が alpha − rs_nr 点以内で落ちたら、削りを 1 段減らして読み直す、16.75)   // rs_ts/rs_tsm: 案 IM (置換表の深さが 1 段足りなくても、beta より rs_ts 点上の下限 (ビット 1) / alpha より rs_ts 点下の上限 (ビット 2) なら返す、16.74)   // rs_xe: 案 IL (延長する三の削った読みは延長なしの深さから削り、alpha を超えたら延長した深さで読み直す、16.73)   // rs_kc: 案 IK (削りが rs_kc/4 段以上の手が alpha を超えたら、先に削りを半分にして読み直す、16.72)   // rs_idd/idr/idm: 案 IJ (置換表の手のない残り rs_idd 手以上の節点で rs_idr 手浅く先に読んで最初の手を決める、16.71)   // rs_cc/rs_cct: 案 IH (同じ祖父母の下で孫の手数の節点が rs_cct 回より多く beta を超えていたら、四でない手を rs_cc/4 段多く削る、16.70)   // rs_lb/rs_lbm: 案 IG (削った読みが alpha を超えた手の履歴を読み直しの結果で上げ下げ、強さ %、16.69)   // rs_pc..: 案 IF (rs の ProbCut: 残り rs_pcd 手以上の非 PV 節点で、上位 rs_pcn 手を rs_pcr 手浅く beta + rs_pc の窓で読み、超えたら切る。rs_pcm ビット 1: 三・四の手だけ、16.67)   // rs_ic/rs_icd: 案 IC (cut 節点で置換表の手がなく、残り rs_icd 手以上なら rs_ic/4 段浅く読む、16.66)   // rs_xd..: 案 IB (削った読みが alpha を超えて読み直すとき、最善より rs_xdm 点以上良ければ 1 段深く、rs_xsm 点未満の上回りなら 1 段浅く読み直す、16.65)   // rs_ia: 案 IA (1 手目が alpha を超えなかった節点で、その反駁の手と同じ線の 4 マス以内に入らない静かな手を rs_ia/4 段多く削る、16.64)   // rs_lmrd/rs_lmrdd: 案 HZ (残りの深さが rs_lmrdd 手を超える節点で、超えた 1 手ごとに四でない手を rs_lmrd % 手多く削る、16.63)   // rs_py..: 案 HY (反復ごとに先に rs_py 段深い細い読み (HA の手数の枝刈り rs_pym) をして根の手を並べ替える。置換表には rs_pyp/4 段浅く残す。rs_pyd 段目から、16.62)   // rs_e4d: 案 HX (相手に活三があるときの四 = 受けの四を rs_e4d/4 段延長、16.61)   // rs_pp/rs_pm: 案 HP (HN の後ろの手を rs_pp 段で先に確かめ、alpha - rs_pm を超えなければ済ませる)   // rs_sv/sr/su: 案 HR (前の読みとの値の差が rs_sv 点未満で種類も同じなら安定。安定なら rs_sr/4 段多く、不安定なら rs_su/4 段少なく削る)   // rs_tq/rs_tqr: 案 HQ (浅い読みの上限が alpha より rs_tq 点下なら rs_tqr/4 段多く削る)   // rs_wm/ws/wd/wr: 案 HM/HN (既定 HN: rs_wm=200, rs_wr=4。16.56。rs_wr = 0 なら HM で打ち切る。幅の記憶: 惜しいの幅 rs_wm 点、余裕 rs_ws 手、前の読みが rs_wd/4 手浅いまで使う)   // rs_qr/rs_qrt: 案 HK (静かな節点で 2 手目以降を rs_qr/4 手多く削る)   // rs_mcpk: 案 HG (相手の三・四の点 1 個ごとに HA の手数を rs_mcpk/10 手足す)   // rs_mcdk: 案 HF (手数を超えても、相手の形が rs_mcdk 以上の点をふさぐ手は四と同じく残す、0 = 残さない)   // rs_mcpt: 案 HD (相手の三・四の点がこの数以上の節点は HA を使わない、0 = いつも)   // 案 HA: 手数の枝刈りの式 (0 = 今の 2 乗、1 = 深さの 1.3 乗で半分) と倍率 (%)
    int rs_tr;   // rs_tr: 案 TR (16.140、削りの「何手目」を 2 つの並べ方の良い方の順位にする。1 = 今の順と静的な点の順、2 = 静的な点の順と表の点の順。0 = 使わない)
    int rs_svk, rs_sva, rs_svm, rs_svp;   // rs_sv*: 案 SV (削った読みが alpha 以下の手を rs_svk 手に 1 手、元の深さで確かめ、文脈ごとの外れの割合で削りを ±rs_sva/4 段まで動かす。rs_svm ビット 1: 増やす・2: 減らす、rs_svp: 文脈の割合を全体へ寄せる強さ (外れの回数)。その対局の探索の中で数えた値だけを使う、16.138)
    int f3_opw, f3_opb;   // 案 CW (16.54): 根の手番が白/黒の時だけ評価の cnt_f3_op (相手の活三の点の数の減点) をこの値にする (-1 = 変えない)
    int rs_rdef, rs_rdefp;   // 案 RD: 根 (から rs_rdefp 手) で相手の形が rs_rdef 以上の点の受けを削らない (0 = 使わない)
    int rs_qn, rs_qnd, rs_qnm, rs_qnr, rs_qnx, rs_qna;   // 案 QN: 相手のパス後 2 手目の脅威 (null の読み) が出た節点を延長 (THINKING_LOG 16.54)
    int rs_dd;          // 案 GJ: 残り rs_dd 手未満の PV でない節点で、読んで切れなかった三・四と同じ線の同じ種類の脅威を読まない (0 = 使わない)
    int rs_kb;          // rs の速い生成で killer に足す点 (既定 4096 = 1 << 12。案 GC の確かめ)
    int rs_ovs;         // 案 OV (15.82): 速い生成の並べ方の静的な点の倍率 (既定 16。小さくすると履歴が相対的に強くなる)
    int rs_ord, rs_ordd;   // 案 OH (15.81): 速い生成の並べ方の静的な点を、手設計の点 (g_ord_value) × rs_ord × (自分 + 相手 × rs_ordd/100) に替える (0 = 使わない、既定)
    int smp_solver;     // 1 = 複数スレッドのとき、最後のスレッドを詰み専用にする (自分の VCT を長く調べ、主スレッドの最善手の後の相手の VCT を確かめ続ける)
    int solver_own;     // 詰み専用スレッドが自分の VCT に使う時間 (上限時間の %)
    int solver_ms;      // 最善手の確かめの最初の時間 (ms)。確かめられなければ倍にする
    int dfdef_pct;      // 相手の VCT への受けを df-pn で調べる時間 (上限時間の %)。0 = 使わない
    int trap, trap_k, trap_n, trap_margin, trap_min, trap_ms;   // 案 Y: 罠の多い手を選ぶ (trap = 1 で使う)
    int dfver_pct;      // 探索で選んだ手を打った後に相手の VCT がないか df-pn で確かめる時間 (上限時間の %)。0 = 使わない
    int rz, rz_depth, rz_after, rz_len, rz_rad, rz_lines, rz_red;   // 反証の圏 (rz.h)。rz: 0 = 使わない、1 = 圏の外の静かな手を rz_red 縮める、2 = 読まない
    int tvct, tvct_depth, tvct_min, tvct_pv, tvct_mode, tvct_plies;   // tvct_mode 1 = tss_solve の VCT (攻め tvct_plies 手まで) を使う   // 木の中の VCT: 残り深さ tvct_depth 以上で手番側に三・四の材料が tvct_min 以上あれば、df-pn (tvct ノード) で自分の VCT を調べ、あれば勝ちを返す
    int ohist, okill;   // 敵の急所は我が急所: 相手の history (相手がそこに打って beta cut した実績) を自分の手の点に足す重み (/64)、相手の killer (1 手先の手数の killer) の点に足す値
    int bdd, bdd_depth, bdd_after, bdd_r, bdd_maxd;   // 受けの束ね読み: 相手の活三への受け (自分の三・四にならない止める手) を全部同時に置いて読み、alpha 以下なら受けは全部だめ。bdd = 束の最大の石の数
    int bd, bd_depth, bd_after, bd_r, bd_retry;   // 束ね読み: 非 PV の節点で bd_after 手読んだ後、残りの静かな手を bd 個まとめて同時に置き、(深さ − 1 − bd_r) で読んで alpha 以下なら全部捨てる (石が増えて損をしない性質)。失敗は bd_retry 回まで
    int sing, sing_depth, sing_margin, sing_mc;   // singular 延長: 置換表の手を除いて浅く読み、他の手が全部 (置換表の点 − sing_margin × 深さ / 8) に届かなければその手を 1 手延長。sing_mc = 1 なら届く手があり beta 以上のとき打ち切り (multi-cut)
    int iid;   // 置換表の手がない残り深さ iid 以上の節点で、先に浅く読んで最初に読む手を決める (0 = しない)
    int ph, ph_malus;   // パターン履歴 (探索中に覚える、形ごとの beta cut の成績) を手の並べ方に足す重み (/64、0 = 使わない)。ph_malus = 1 で cut した手より前に読んだ手を減点
    int l3x, l3x_depth, l3x_min, l3x_top, l3x_ext, l3x_w;   // 準備手: 静かな手のうち材料の増え上位 l3x_top 手を打って、相手がパスしたら VCT (dfpn l3x 節点) があるか調べる。あれば戦術的な手にし、l3x_ext なら延長
    int qfit, qfit_depth, qkeep, qkeep_min;   // 案 W: 静かな手を形の数の増減の重み (Rapfi に合わせた 20 個) で並べる (qfit = 倍率 /64、0 = 使わない)
    int qpot, qpot_depth, qpot_w, qpot_tact;   // 静かな手の脅威の材料 (打った後の自分の三・四の点の増え + 相手の三・四の点の減り) で並べ替える。qpot_tact 以上なら戦術的な手に
    int probcut, pc_depth, pc_margin, pc_red, pc_moves;   // ProbCut: 静かな節点で上位 pc_moves 手を pc_red 浅く beta+pc_margin の窓で読み、超えたら切る
    int def_scale;  // 手の並べ方の守り (相手の点) の重み /64
    int lmr_tact;   // >0: 戦術的な手 (四・三三・相手の活三への受けを除く) も searched >= lmr_tact なら 1 手浅く読む (切れなければ読み直す)
    int ttfirst;    // 1 = 置換表の手を手の生成の前に読み、切れなければ生成する (段階的な手の生成。速さだけ)
    int tfut, tfut_margin;   // 残り深さ 1 の節点で評価が alpha - tfut_margin 以下なら、四でない手 (1 = 自分のただの三も、2 = 相手の三の点の受けも) を読まない
    int vz, vz_depth, vz_nodes, vz_keep, vz_pv, vz_root, vz_root_nodes, vz_tact;   // 相手の VCT の証明の圏 (dfpn_vct_zone) の外の手を読まない。vz_keep 以上の自分の形を作る手 (反撃) は残す
    int mcp, mcp_mul, mcp_tact, mcp_pv;   // 全部の深さの手の数の枝刈り (Rapfi 風): 3 + 深さ^1.3 手 (評価が良くなっていなければ半分) を超えたら読まない。倍率 %、戦術的な手・PV にも掛けるか
    int fut, fut_margin, fut_depth;      // futility: 評価 − margin × (深さ − 1 − 改善) ≥ beta なら評価を返す (PV・相手の活三があるときは除く)
    int razor, razor_margin, razor_depth; // razoring: 評価 + margin × 深さ < alpha なら静止探索の値を返す
    int ts_tree_root;   // >0: 根の手番側の前の反復の点がこれ以下に負けているときだけ本探索の中の ts を使う
    int ts_tree_pv;   // 1 = PV の局面だけ
    int ts_tree_fail;   // 1 = 勝てなかった局面を覚えて呼び直さない
    int ts_tree_side;   // 1 = 根の相手の勝ちだけ調べる (奇数手目の局面)
    int ts_tree_tt;   // 本探索の中の ts で証明した勝ちを置換表に残すか
    int ts_tree, ts_tree_depth, ts_tree_plies, ts_tree_eval;   // 本探索の中の ts: ノード上限 (0 = 使わない)、残りの深さの下限、攻めの手数、静的評価の下限
    int tpo, tpo_depth, tpo_own, tpo_opp;   // 脅威の潜在力で手を並べる (1 = 加点、2 = 加点して戦術手扱い)、残りの深さの下限、加点
    int tpv_lazy;   // tpv == 2 で静的な値による見切りをするか
    int tpv;   // 1 = 静止探索の葉の評価に VCF の有無の補正 (tp.c の tp_vcf_term) を足す、2 = 残り深さ 1 の局面で 1 回だけ足す
    int tp, tp_min_depth;   // 脅威の潜在力 (tp.c) を根から tp 手目の局面の値に足す (0 = 使わない)、その局面の残りの深さの下限
    int ts_pct;         // ルートで自分の勝ちを αβ の脅威探索 (ts.c) で調べる時間 (上限時間の %)。0 = 使わない
    int dfver_ts;       // 選んだ手の確かめ (dfver_pct): 1 = df-pn と ts に半分ずつ、2 = ts だけ
    int dfver_l3;       // 1 = その確かめを λ3 (l3.c: 静かな脅威を含む勝ち) で行う (重い。長い持ち時間向け)
    int long_ms;        // 長い持ち時間の削り (案 AC): 1 手の上限がこの ms 以上なら ProbCut・見切り (tfut)・対数の LMR を有効にする (0 = しない)
    int duel, duel_k, duel_min, duel_margin, duel_pred, duel_h;
    int rb, rb_s, rb_m, rb_min, rb_c;   // rb_c: 案 JD (15.38、本の反復は既定のまま、最後の rb_c 反復のどれかで最善手が替わった局面だけ、余った時間で JC をする)   // 案 JC (15.37): 根だけ最善優先。本の反復は上限の rb_s % で止め、上位 rb 手の後の局面をそれぞれ rs で反復深化する (浅い候補から、最善より rb_m 点以上低い候補は外す)。残りが上限の rb_min % 未満ならしない
   // duel_h: 案 JB (15.36、決闘の候補を反復ごとの最善手の履歴 (深さ duel_h 以上、新しい順) から選ぶ。rs では rs_pvs で読む)
   // 根の決闘: 本探索が soft で止まった後、残り時間で上位 1 + duel_k 手だけを 1 段深く読み直す (0 = しない)
    int lts;            // 余った時間の詰み探索 (本探索が soft で止まった後から hard まで。本探索の時間は削らない)。
                        // 1 = ルートの自分の VCT (df-pn) が打ち切りなら続きから調べる、2 = 選んだ手を打った後の相手の VCT を確かめる (verify_move)
    int lts_margin;     // その終わりを hard の何 ms 前にするか
    int lts_own_pct;    // 1 と 2 の両方のとき、残り時間のうち自分の VCT の続きに使う %
    int dgate_own;      // 優勢 (点が dgate_own 以上) でルートの自分の VCT が打ち切りなら、同じく早めに止めて df-pn を続きから調べる (0 = 使わない)
    int dgate_depth;    // その打ち切りは深さ dgate_depth 以上の反復を終えてから
    int dgate, dgate_soft;   // 劣勢の局面の詰みの確かめ: 点が -dgate 以下なら上限の dgate_soft % で本探索を止め、残りで verify_move (0 = 使わない)
    int ns, ns_c3, ns_c4, ns_lk, ns_lmin, ns_r4, ns_r3, ns_rpv, ns_rimp, ns_rh, ns_ma, ns_mb, ns_mimp, ns_m4, ns_mpv, ns_fd, ns_fm, ns_vcf, ns_vcfd, ns_rcut, ns_rmax, ns_rfloor, ns_rca, ns_rneg, b4f3, b4f3_depth, b4f3_rad, ns_vgate, ns_qd, qs4, ns_ql, ns_qlfull, ns_mt, ns_mtk, ns_root;   // b4f3: 案 AF (相手の四三の点への受けに絞る)   // 新しい探索 (ns.inc)。ns = 1 で使う
    int vct_vsvcf;      // 1 = 相手に VCF (パスしたら) があってもルートで自分の VCT (df-pn・ts) を調べる。受けを兼ねた三・四で勝てる局面を拾う
} sp = {
    .ts_tree = 0, .ts_tree_tt = 1, .ts_tree_side = 0, .ts_tree_fail = 1, .ts_tree_pv = 0, .ts_tree_root = 0, .mcp = 0, .mcp_mul = 100, .mcp_tact = 0, .mcp_pv = 0, .fut = 0, .fut_margin = 250, .fut_depth = 99, .razor = 0, .razor_margin = 100, .razor_depth = 2, .ts_tree_depth = 3, .ts_tree_plies = 6, .ts_tree_eval = 300, .ts_pct = 20, .tpv = 0, .tpv_lazy = 1, .tp = 0, .tp_min_depth = 1, .tpo = 0, .tpo_depth = 3, .tpo_own = 1 << 20, .tpo_opp = 1 << 19, .dfver_ts = 0, .rz = 0, .rz_depth = 3, .rz_after = 2, .rz_len = 6, .rz_rad = 1, .rz_lines = 1, .rz_red = 2,
    .tvct = 0, .tvct_depth = 2, .tvct_min = 2, .tvct_pv = 1, .tvct_mode = 0, .tvct_plies = 6,
    .ohist = 0, .okill = 0,
    .bdd = 0, .bdd_depth = 1, .bdd_after = 1, .bdd_r = 0, .bdd_maxd = 99,
    .bd = 0, .bd_depth = 3, .bd_after = 3, .bd_r = 0, .bd_retry = 1,
    .sing = 0, .sing_depth = 5, .sing_margin = 16, .sing_mc = 0, .iid = 0,
    .ph = 0, .ph_malus = 1,
    .l3x = 0, .l3x_depth = 3, .l3x_min = 1, .l3x_top = 4, .l3x_ext = 1, .l3x_w = 1 << 20,
    .qfit = 0, .qfit_depth = 3, .qkeep = 0, .qkeep_min = 0, .qpot = 0, .qpot_depth = 3, .qpot_w = 1000, .qpot_tact = 99, .probcut = 0, .pc_depth = 5, .pc_margin = 300, .pc_red = 3, .pc_moves = 3, .def_scale = 52, .lmr_tact = 0, .ttfirst = 1, .tfut = 0, .tfut_margin = 600,
    .vz = 0, .vz_depth = 4, .vz_nodes = 2000, .vz_keep = P4_BLOCK3, .vz_pv = 1, .vz_root = 0, .vz_root_nodes = 20000, .vz_tact = 0,
    .rs = 1, .rs_ql = 0, .rs_c5 = 0, .rs_lmr = 100, .rs_rpv = 100, .rs_rcut = 100, .rs_r4 = 8, .rs_r3 = 4, .rs_rh = 4096, .rs_mcp = 1, .rs_ma = 6, .rs_mb = 10, .rs_triv = 0, .rs_fut = 500, .rs_raz = 0, .rs_hist = 4096, .rs_iir = 0, .rs_aimp = 0, .rs_ttext = 0, .rs_root = 0, .rs_ext3 = 4, .rs_ext4 = 0, .rs_tact = 0, .rs_nm = 0, .rs_nmd = 3, .rs_fu = 0, .rs_rpol = 0, .rs_rcm = 4096, .rs_rhc = 0, .rs_rfu = 4096, .rs_rf3 = 0, .rs_rf4 = 0, .rs_hp = 0, .rs_hpd = 3, .rs_rshare = 0, .rs_rage = 0, .rs_rctx = 0, .rs_rfold = 0, .rs_tred = 0, .rs_tredm = 3, .rs_rcol = 0, .rs_rkill = 0, .rs_lz = 0, .rs_lzr = 2, .rs_lzq = 0, .rs_rvit = 0, .rs_e3s = -1, .rs_e3m = -1, .rs_only = 0, .rs_onlyt = 1000, .rs_hlmr = 0, .rs_hrcm = 0, .rs_warm = 0, .rs_qlp = 0, .rs_qlq = 4, .rs_seed = 0, .rs_seedd = 2, .rs_seedr = 0, .rs_seedm = 0, .rs_seedx = 0, .rs_seedt = 3, .rs_loc = 0, .rs_locd = 3, .rs_tdef = 5, .rs_vol = 0, .rs_volpv = 1, .rs_asym = 0, .rs_l2 = 0, .rs_l2d = 2, .rs_l2n = 300, .rs_l2c = 100, .rs_l2m = 3, .rs_l2x = 0, .rs_l2p = 2, .rs_razd = 0, .rs_se = 0, .rs_sete = 8, .rs_sem = 1, .rs_sed = 45, .rs_sedm = 25, .rs_sex = 4, .rs_sex2 = 8, .rs_semc = 1, .rs_seneg = 4, .rc = 0, .rc_ql = 0, .rc_lmr = 100, .rc_rt = 4, .rc_rd = 2, .rc_rh = 4096, .rc_ma = 6, .rc_mb = 10, .rc_fut = 500, .rc_raz = 10, .rc_razd = 11, .rc_se = 7, .rc_sem = 1, .rc_dx = 0, .rs_tz = 0, .rs_tzd = 2, .rs_tzn = 300, .rs_tzx = 4, .rs_tzr = 1, .rs_tzv = 0, .rs_tzvd = 6, .rs_tzvn = 2000, .ws_pct = 0, .ws_ver = 0, .ws_tact = 0, .ws_ext3 = 0, .ws_dmax = 60, .rs_tactd = 0, .rs_tactr = 0, .soft_early = 0, .early_ply = 30, .rs_fast = 1, .rs_kb = 4096, .rs_ovs = 16, .rs_ord = 0, .rs_ordd = 50, .rs_po = 0, .rs_pod = 3, .rs_f4d = 0, .rs_f4dd = 3, .rs_gap = 0, .rs_gapd = 3, .rs_tc = 0, .rs_tcm = -100000, .rs_lf = 0, .rs_lfa = 0, .rs_dd = 0, .rs_mcpf = 0, .rs_mcs = 100, .rs_mcpt = 0, .rs_mcdk = 0, .rs_mcpk = 0, .rs_qr = 0, .rs_qrt = 4, .rs_wm = 200, .rs_ws = 2, .rs_wd = 8, .rs_wk = 0, .rs_wr = 4, .rs_tq = 0, .rs_tqr = 4, .rs_sv = 0, .rs_sr = 2, .rs_su = 0, .rs_wl = 0, .rs_pp = 0, .rs_pm = 100, .rs_ht = 0, .rs_htx = 0, .rs_htl = 0, .rs_htt = 0, .rs_wq = 0, .rs_wx = 0, .rs_wy = 0, .rs_wym = 0, .rs_e4d = 0, .rs_py = 0, .rs_pyd = 6, .rs_pyp = 8, .rs_pym = 1, .rs_lmrd = 0, .rs_lmrdd = 6, .rs_ia = 0, .rs_xd = 3, .rs_xdm = 300, .rs_xsm = 50, .rs_ic = 0, .rs_icd = 6, .rs_pc = 0, .rs_pcd = 5, .rs_pcr = 3, .rs_pcn = 3, .rs_pcm = 0, .rs_lb = 0, .rs_lbm = 3, .rs_cc = 0, .rs_cct = 2, .rs_idd = 0, .rs_idr = 2, .rs_idm = 1, .rs_kc = 0, .rs_xe = 0, .rs_ts = 0, .rs_tsm = 3, .rs_nr = 0, .rs_nrr = 8, .rs_cv = 0, .rs_cvr = 4, .rs_cvd = 2, .rs_cvm = 1, .rs_aw = 0, .rs_awm = 2000, .rs_xa = 0, .rs_xu = 0, .rs_xdr = 0, .rs_mpv = 0, .rs_mpvw = 300, .rs_mpvm = 0, .rs_mr = 0, .rs_mrd = 2, .rs_mrn = 2, .rs_sd = 0, .rs_sdp = 99, .rs_sdx = 4, .rs_r4x = 0, .rs_r4xp = 0, .rs_e4p = 0, .rs_e4pm = 1, .rs_rxd = 0, .rs_xd2 = 0, .rs_hd = 0, .rs_hdu = 12, .rs_hdd = 8, .rs_hdm = 200, .rs_lvt = 0, .rs_lvk = 30, .rs_lvr = 0, .rs_p1 = 0, .rs_p1d = 1, .rs_dom = 0, .rs_domd = 1, .rs_domk = 1, .rs_domr = 4, .rs_le = 0, .rs_lem = 0, .rs_lp = 0, .rs_lpn = 4, .rs_fx = 0, .rs_fxd = 3, .rs_fxm = 0, .rs_pvx = 0, .rs_bk = 0, .rs_bkt = P4_FLEX3, .rs_bkn = 0, .rs_bkm = 1, .rs_b43 = 0, .rs_b43d = 1, .rs_dz = 0, .rs_dzl = 200, .rs_dzm = 3, .rs_rl = 0, .rs_rlm = 0, .rs_mcx = 0, .ws_me = 0, .rs_mep = 3, .rs_mepm = 0, .rs_mepc = 0, .rs_mepw = 5, .rs_mepk = 0, .rs_meps = 1, .rs_mepg = 0, .rs_dfr = 0, .rs_dft = 400, .rs_dfp = 3, .rs_dfm = 1, .rs_mepd = 0, .rs_tf = 8, .rs_mvt = 0, .rs_mva = 0, .rs_mvd = 0, .rs_trp = 0, .rs_sq = 0, .rs_sqk = 3, .rs_sqm = 3, .rs_ans = 0, .rs_anst = 2, .rs_dfx = 0, .rs_razm = 0, .rs_razq = -1, .rs_lnf = 0, .rs_lnfd = P4_FLEX2, .rs_xq = 0, .rs_xqw = 50, .rs_xqm = 0, .rs_etc = 0, .rs_etcd = 3, .rs_etcm = 0, .rs_svk = 0, .rs_sva = 4, .rs_svm = 3, .rs_svp = 4, .rs_tr = 0, .f3_opw = -1, .f3_opb = -1, .rs_rdef = 0, .rs_rdefp = 0, .rs_qn = 0, .rs_qnd = 4, .rs_qnm = 300, .rs_qnr = 12, .rs_qnx = 4, .rs_qna = 0,
    .smp_pick = 1, .smp_solver = 0, .solver_own = 40, .solver_ms = 20, .trap = 0, .trap_k = 3, .trap_n = 8, .trap_margin = 60, .trap_min = 15, .trap_ms = 4, .asym_own = 100, .asym_opp = 100, .asym_lmr = 0, .smp_tt = 1, .smp_skip = 1, .dfdef_pct = 0, .dfver_pct = 0, .lts = 0, .long_ms = 2000, .duel = 0, .duel_k = 1, .duel_min = 15, .duel_margin = 0, .duel_pred = 30, .duel_h = 0, .rb = 0, .rb_s = 30, .rb_m = 300, .rb_min = 20, .rb_c = 0, .vct_vsvcf = 0, .dgate = 0, .dgate_soft = 30, .dgate_own = 0, .dgate_depth = 5, .lts_margin = 3, .lts_own_pct = 50,
    .ns = 0, .ns_c3 = 4, .ns_c4 = 4, .ns_lk = 120, .ns_lmin = 2, .ns_r4 = 4, .ns_r3 = 4, .ns_rpv = 4, .ns_rimp = 2, .ns_rh = 0,
    .ns_ma = 4, .ns_mb = 10, .ns_mimp = 50, .ns_m4 = 0, .ns_mpv = 0, .ns_fd = 0, .ns_fm = 200, .ns_vcf = 0, .ns_vcfd = 12, .ns_rcut = 0, .ns_rmax = 0, .ns_rfloor = 0, .ns_rca = 0, .ns_rneg = 0, .b4f3 = 0, .b4f3_depth = 1, .b4f3_rad = 5, .ns_vgate = 0, .ns_qd = 0, .qs4 = 0, .ns_ql = 0, .ns_qlfull = 1, .ns_mt = 0, .ns_mtk = 100, .ns_root = 0,
    .qdepth = 0, .q_min_p4 = P4_BLOCK4_PLUS, .soft_pct = 60, .vct_pct = 20,
    .vct_depth = 10, .def_restrict = 1, .lmp_mul = 100, .lmr_moves = 3,
    .cand_min = 0, .ext_three = 1, .vctdef_pct = 0, .unstable_pct = 100,
    .leaf_vcf = 0, .leaf_vcf_depth = 12, .tz = 0, .tz_depth = 2,
    .tz_nodes = 300, .tz_ext = 0, .nmp = 0, .nmp_depth = 3,
    .nmp_r = 2, .own_vcf = 0, .ext_four = 0, .ext_limit = 4,
    .lmr_log = 0, .lmr_pv = 66, .tact_own = P4_FLEX3, .tact_def = P4_FLEX3,
    .vct_dfpn = 1, .def_line = 0, .policy = 0, .lmr_pol = 0, .lmr_pol_max = 2, .def_own4 = 0, .defer4 = 0, .defer4_def = 2, .keep4 = 0, .keep4_def = 2, .ch = 0, .ch_depth = 2, .bfm = 0, .bfm_d = 4, .bfm_k = 5, .bfm_margin = 400, .bfm_pct = 115, .bfm_share = 40, .bfm_veto = 150, .def_vcf_nodes = 300, .def_vcf_depth = 16, .def_vcf_min = 99, .def_own4_depth = 2,
};

int search_soft_pct(void) { return sp.soft_pct; }
// 序盤 (石の数が early_ply 未満) は soft_early % まで次の反復を始める (0 = soft_pct のまま)
int search_soft_pct_at(int nmoves) { return sp.soft_early && nmoves < sp.early_ply ? sp.soft_early : sp.soft_pct; }

// 対数の LMR の表 [深さ][何手目]
static uint8_t lmr_table[64][64];
// 自然対数 (libm を使わない): x = 2^k * y (1 <= y < 2)、ln y = 2 atanh((y-1)/(y+1))
static double ln_(double x) {
    int k = 0;
    while (x >= 2) { x /= 2; k++; }
    double t = (x - 1) / (x + 1), t2 = t * t, s = 0, p = t;
    for (int i = 1; i < 30; i += 2) { s += p / i; p *= t2; }
    return k * 0.6931471805599453 + 2 * s;
}
// 手の数の枝刈りの表 [深さ] = (3 + 深さ^1.3) × mcp_mul / 100 (深さ^1.3 = exp(1.3 ln d))
static int mcp_table[64];
static double exp_(double x) {
    int k = 0;
    while (x > 0.5) { x /= 2; k++; }
    double s = 1, t = 1;
    for (int i = 1; i < 20; i++) { t *= x / i; s += t; }
    while (k-- > 0) s *= s;
    return s;
}
static void mcp_init(void) {
    for (int d = 0; d < 64; d++) mcp_table[d] = (int)((3 + (d ? exp_(1.3 * ln_(d)) : 0)) * sp.mcp_mul / 100);
}
static int lmr_table_ok;
static void lmr_init(void) {
    for (int d = 0; d < 64; d++)
        for (int m = 0; m < 64; m++) {
            double r = (d && m && sp.lmr_log > 0) ? ln_(d) * ln_(m) * 100.0 / sp.lmr_log : 0;
            lmr_table[d][m] = (uint8_t)(r + 0.5 > 30 ? 30 : r + 0.5);
        }
    lmr_table_ok = 1;
}

static int cs_set_param(const char *name, long v);   // 新しい探索の芯 cs (cs.inc、p_cs)
int search_set_param(const char *name, long v) {
    if (!strncmp(name, "cs", 2) && cs_set_param(name, v)) return 1;
    if (!strcmp(name, "qdepth")) sp.qdepth = (int)v;
    else if (!strcmp(name, "q_min_p4")) sp.q_min_p4 = (int)v;
    else if (!strcmp(name, "soft_pct")) sp.soft_pct = (int)v;
    else if (!strcmp(name, "vct_pct")) sp.vct_pct = (int)v;
    else if (!strcmp(name, "vct_depth")) sp.vct_depth = (int)v;
    else if (!strcmp(name, "def_restrict")) sp.def_restrict = (int)v;
    else if (!strcmp(name, "lmp_mul")) sp.lmp_mul = (int)v;
    else if (!strcmp(name, "lmr_moves")) sp.lmr_moves = (int)v;
    else if (!strcmp(name, "cand_min")) sp.cand_min = (int)v;
    else if (!strcmp(name, "ext_three")) sp.ext_three = (int)v;
    else if (!strcmp(name, "vctdef_pct")) sp.vctdef_pct = (int)v;
    else if (!strcmp(name, "unstable_pct")) sp.unstable_pct = (int)v;
    else if (!strcmp(name, "threads")) search_set_threads((int)v);
    else if (!strcmp(name, "smp_pick")) sp.smp_pick = (int)v;
    else if (!strcmp(name, "smp_par")) sp.smp_par = (int)v;
    else if (!strcmp(name, "rs")) sp.rs = (int)v;
    else if (!strcmp(name, "rs_fast")) sp.rs_fast = (int)v;
    else if (!strcmp(name, "rs_ql")) sp.rs_ql = (int)v;
    else if (!strcmp(name, "rs_c5")) sp.rs_c5 = (int)v;
    else if (!strcmp(name, "rs_lmr")) sp.rs_lmr = (int)v;
    else if (!strcmp(name, "rs_rpv")) sp.rs_rpv = (int)v;
    else if (!strcmp(name, "rs_rcut")) sp.rs_rcut = (int)v;
    else if (!strcmp(name, "rs_r4")) sp.rs_r4 = (int)v;
    else if (!strcmp(name, "rs_r3")) sp.rs_r3 = (int)v;
    else if (!strcmp(name, "rs_rh")) sp.rs_rh = (int)v;
    else if (!strcmp(name, "rs_mcp")) sp.rs_mcp = (int)v;
    else if (!strcmp(name, "rs_ma")) sp.rs_ma = (int)v;
    else if (!strcmp(name, "rs_mb")) sp.rs_mb = (int)v;
    else if (!strcmp(name, "rs_triv")) sp.rs_triv = (int)v;
    else if (!strcmp(name, "rs_fut")) sp.rs_fut = (int)v;
    else if (!strcmp(name, "rs_raz")) sp.rs_raz = (int)v;
    else if (!strcmp(name, "rs_hist")) sp.rs_hist = (int)v;
    else if (!strcmp(name, "rs_iir")) sp.rs_iir = (int)v;
    else if (!strcmp(name, "rs_aimp")) sp.rs_aimp = (int)v;
    else if (!strcmp(name, "rs_ttext")) sp.rs_ttext = (int)v;
    else if (!strcmp(name, "rs_root")) sp.rs_root = (int)v;
    else if (!strcmp(name, "rs_ext3")) sp.rs_ext3 = (int)v;
    else if (!strcmp(name, "rs_ext4")) sp.rs_ext4 = (int)v;
    else if (!strcmp(name, "rs_tact")) sp.rs_tact = (int)v;
    else if (!strcmp(name, "rs_nm")) sp.rs_nm = (int)v;
    else if (!strcmp(name, "rs_nmd")) sp.rs_nmd = (int)v;
    else if (!strcmp(name, "rs_fu")) sp.rs_fu = (int)v;
    else if (!strcmp(name, "rs_rpol")) sp.rs_rpol = (int)v;
    else if (!strcmp(name, "rs_rcm")) sp.rs_rcm = (int)v;
    else if (!strcmp(name, "rs_rhc")) sp.rs_rhc = (int)v;
    else if (!strcmp(name, "rs_rfu")) sp.rs_rfu = (int)v;
    else if (!strcmp(name, "rs_rf3")) sp.rs_rf3 = (int)v;
    else if (!strcmp(name, "rs_rf4")) sp.rs_rf4 = (int)v;
    else if (!strcmp(name, "rs_hp")) sp.rs_hp = (int)v;
    else if (!strcmp(name, "rs_hpd")) sp.rs_hpd = (int)v;
    else if (!strcmp(name, "rs_rshare")) sp.rs_rshare = (int)v;
    else if (!strcmp(name, "rs_rage")) sp.rs_rage = (int)v;
    else if (!strcmp(name, "rs_rctx")) sp.rs_rctx = (int)v;
    else if (!strcmp(name, "rs_rfold")) sp.rs_rfold = (int)v;
    else if (!strcmp(name, "rs_tred")) sp.rs_tred = (int)v;
    else if (!strcmp(name, "rs_tredm")) sp.rs_tredm = (int)v;
    else if (!strcmp(name, "rs_rcol")) sp.rs_rcol = (int)v;
    else if (!strcmp(name, "rs_rkill")) sp.rs_rkill = (int)v;
    else if (!strcmp(name, "rs_lz")) sp.rs_lz = (int)v;
    else if (!strcmp(name, "rs_lzr")) sp.rs_lzr = (int)v;
    else if (!strcmp(name, "rs_lzq")) sp.rs_lzq = (int)v;
    else if (!strcmp(name, "rs_rvit")) sp.rs_rvit = (int)v;
    else if (!strcmp(name, "rs_e3s")) sp.rs_e3s = (int)v;
    else if (!strcmp(name, "rs_e3m")) sp.rs_e3m = (int)v;
    else if (!strcmp(name, "rs_only")) sp.rs_only = (int)v;
    else if (!strcmp(name, "rs_onlyt")) sp.rs_onlyt = (int)v;
    else if (!strcmp(name, "rs_hlmr")) sp.rs_hlmr = (int)v;
    else if (!strcmp(name, "rs_hrcm")) sp.rs_hrcm = (int)v;
    else if (!strcmp(name, "rs_warm")) sp.rs_warm = (int)v;
    else if (!strcmp(name, "rs_qlp")) sp.rs_qlp = (int)v;
    else if (!strcmp(name, "rs_seed")) sp.rs_seed = (int)v;
    else if (!strcmp(name, "rs_seedd")) sp.rs_seedd = (int)v;
    else if (!strcmp(name, "rs_seedr")) sp.rs_seedr = (int)v;
    else if (!strcmp(name, "rs_seedm")) sp.rs_seedm = (int)v;
    else if (!strcmp(name, "rs_seedx")) sp.rs_seedx = (int)v;
    else if (!strcmp(name, "rs_seedt")) sp.rs_seedt = (int)v;
    else if (!strcmp(name, "rs_loc")) sp.rs_loc = (int)v;
    else if (!strcmp(name, "rs_locd")) sp.rs_locd = (int)v;
    else if (!strcmp(name, "rs_tdef")) sp.rs_tdef = (int)v;
    else if (!strcmp(name, "rs_vol")) sp.rs_vol = (int)v;
    else if (!strcmp(name, "rs_volpv")) sp.rs_volpv = (int)v;
    else if (!strcmp(name, "rs_asym")) sp.rs_asym = (int)v;
    else if (!strcmp(name, "rs_l2")) sp.rs_l2 = (int)v;
    else if (!strcmp(name, "rs_l2d")) sp.rs_l2d = (int)v;
    else if (!strcmp(name, "rs_l2n")) sp.rs_l2n = (int)v;
    else if (!strcmp(name, "rs_l2c")) sp.rs_l2c = (int)v;
    else if (!strcmp(name, "rs_l2m")) sp.rs_l2m = (int)v;
    else if (!strcmp(name, "rs_l2x")) sp.rs_l2x = (int)v;
    else if (!strcmp(name, "rs_l2p")) sp.rs_l2p = (int)v;
    else if (!strcmp(name, "rs_razd")) sp.rs_razd = (int)v;
    else if (!strcmp(name, "rs_se")) sp.rs_se = (int)v;
    else if (!strcmp(name, "rs_sete")) sp.rs_sete = (int)v;
    else if (!strcmp(name, "rs_sem")) sp.rs_sem = (int)v;
    else if (!strcmp(name, "rs_sed")) sp.rs_sed = (int)v;
    else if (!strcmp(name, "rs_sedm")) sp.rs_sedm = (int)v;
    else if (!strcmp(name, "rs_sex")) sp.rs_sex = (int)v;
    else if (!strcmp(name, "rs_sex2")) sp.rs_sex2 = (int)v;
    else if (!strcmp(name, "rs_semc")) sp.rs_semc = (int)v;
    else if (!strcmp(name, "rs_seneg")) sp.rs_seneg = (int)v;
    else if (!strcmp(name, "rs_kb")) sp.rs_kb = (int)v;
    else if (!strcmp(name, "rs_ovs")) sp.rs_ovs = (int)v;
    else if (!strcmp(name, "ev_bl")) g_evbl = (int)v;
    else if (!strcmp(name, "rs_ord")) sp.rs_ord = (int)v;
    else if (!strcmp(name, "rs_ordd")) sp.rs_ordd = (int)v;
    else if (!strcmp(name, "rs_po")) sp.rs_po = (int)v;
    else if (!strcmp(name, "rs_pod")) sp.rs_pod = (int)v;
    else if (!strcmp(name, "rs_f4d")) sp.rs_f4d = (int)v;
    else if (!strcmp(name, "rs_f4dd")) sp.rs_f4dd = (int)v;
    else if (!strcmp(name, "rs_gap")) sp.rs_gap = (int)v;
    else if (!strcmp(name, "rs_gapd")) sp.rs_gapd = (int)v;
    else if (!strcmp(name, "rs_tc")) sp.rs_tc = (int)v;
    else if (!strcmp(name, "rs_tcm")) sp.rs_tcm = (int)v;
    else if (!strcmp(name, "rs_lf")) sp.rs_lf = (int)v;
    else if (!strcmp(name, "rs_lfa")) sp.rs_lfa = (int)v;
    else if (!strcmp(name, "rs_dd")) sp.rs_dd = (int)v;
    else if (!strcmp(name, "rs_mcpf")) sp.rs_mcpf = (int)v;
    else if (!strcmp(name, "rs_mcs")) sp.rs_mcs = (int)v;
    else if (!strcmp(name, "rs_mcpt")) sp.rs_mcpt = (int)v;
    else if (!strcmp(name, "rs_mcdk")) sp.rs_mcdk = (int)v;
    else if (!strcmp(name, "rs_mcpk")) sp.rs_mcpk = (int)v;
    else if (!strcmp(name, "rs_qr")) sp.rs_qr = (int)v;
    else if (!strcmp(name, "rs_qrt")) sp.rs_qrt = (int)v;
    else if (!strcmp(name, "rs_wm")) sp.rs_wm = (int)v;
    else if (!strcmp(name, "rs_ws")) sp.rs_ws = (int)v;
    else if (!strcmp(name, "rs_wd")) sp.rs_wd = (int)v;
    else if (!strcmp(name, "rs_wk")) sp.rs_wk = (int)v;
    else if (!strcmp(name, "rs_wr")) sp.rs_wr = (int)v;
    else if (!strcmp(name, "rs_tq")) sp.rs_tq = (int)v;
    else if (!strcmp(name, "rs_tqr")) sp.rs_tqr = (int)v;
    else if (!strcmp(name, "rs_sv")) sp.rs_sv = (int)v;
    else if (!strcmp(name, "rs_sr")) sp.rs_sr = (int)v;
    else if (!strcmp(name, "rs_su")) sp.rs_su = (int)v;
    else if (!strcmp(name, "rs_wl")) sp.rs_wl = (int)v;
    else if (!strcmp(name, "rs_pp")) sp.rs_pp = (int)v;
    else if (!strcmp(name, "rs_pm")) sp.rs_pm = (int)v;
    else if (!strcmp(name, "rs_ht")) sp.rs_ht = (int)v;
    else if (!strcmp(name, "rs_htx")) sp.rs_htx = (int)v;
    else if (!strcmp(name, "rs_htl")) sp.rs_htl = (int)v;
    else if (!strcmp(name, "rs_htt")) sp.rs_htt = (int)v;
    else if (!strcmp(name, "rs_wq")) sp.rs_wq = (int)v;
    else if (!strcmp(name, "rs_wx")) sp.rs_wx = (int)v;
    else if (!strcmp(name, "rs_wy")) sp.rs_wy = (int)v;
    else if (!strcmp(name, "rs_wym")) sp.rs_wym = (int)v;
    else if (!strcmp(name, "rs_e4d")) sp.rs_e4d = (int)v;
    else if (!strcmp(name, "rs_e4p")) sp.rs_e4p = (int)v;
    else if (!strcmp(name, "rs_e4pm")) sp.rs_e4pm = (int)v;
    else if (!strcmp(name, "rs_py")) sp.rs_py = (int)v;
    else if (!strcmp(name, "rs_pyd")) sp.rs_pyd = (int)v;
    else if (!strcmp(name, "rs_pyp")) sp.rs_pyp = (int)v;
    else if (!strcmp(name, "rs_pym")) sp.rs_pym = (int)v;
    else if (!strcmp(name, "rs_lmrd")) sp.rs_lmrd = (int)v;
    else if (!strcmp(name, "rs_lmrdd")) sp.rs_lmrdd = (int)v;
    else if (!strcmp(name, "rs_ia")) sp.rs_ia = (int)v;
    else if (!strcmp(name, "rs_xd")) sp.rs_xd = (int)v;
    else if (!strcmp(name, "rs_xdm")) sp.rs_xdm = (int)v;
    else if (!strcmp(name, "rs_xsm")) sp.rs_xsm = (int)v;
    else if (!strcmp(name, "rs_ic")) sp.rs_ic = (int)v;
    else if (!strcmp(name, "rs_icd")) sp.rs_icd = (int)v;
    else if (!strcmp(name, "rs_pc")) sp.rs_pc = (int)v;
    else if (!strcmp(name, "rs_pcd")) sp.rs_pcd = (int)v;
    else if (!strcmp(name, "rs_pcr")) sp.rs_pcr = (int)v;
    else if (!strcmp(name, "rs_pcn")) sp.rs_pcn = (int)v;
    else if (!strcmp(name, "rs_pcm")) sp.rs_pcm = (int)v;
    else if (!strcmp(name, "rs_lb")) sp.rs_lb = (int)v;
    else if (!strcmp(name, "rs_lbm")) sp.rs_lbm = (int)v;
    else if (!strcmp(name, "rs_cc")) sp.rs_cc = (int)v;
    else if (!strcmp(name, "rs_cct")) sp.rs_cct = (int)v;
    else if (!strcmp(name, "rs_idd")) sp.rs_idd = (int)v;
    else if (!strcmp(name, "rs_idr")) sp.rs_idr = (int)v;
    else if (!strcmp(name, "rs_idm")) sp.rs_idm = (int)v;
    else if (!strcmp(name, "rs_kc")) sp.rs_kc = (int)v;
    else if (!strcmp(name, "rs_xe")) sp.rs_xe = (int)v;
    else if (!strcmp(name, "rs_ts")) sp.rs_ts = (int)v;
    else if (!strcmp(name, "rs_tsm")) sp.rs_tsm = (int)v;
    else if (!strcmp(name, "rs_nr")) sp.rs_nr = (int)v;
    else if (!strcmp(name, "rs_nrr")) sp.rs_nrr = (int)v;
    else if (!strcmp(name, "rs_cv")) sp.rs_cv = (int)v;
    else if (!strcmp(name, "rs_cvr")) sp.rs_cvr = (int)v;
    else if (!strcmp(name, "rs_cvd")) sp.rs_cvd = (int)v;
    else if (!strcmp(name, "rs_cvm")) sp.rs_cvm = (int)v;
    else if (!strcmp(name, "rs_aw")) sp.rs_aw = (int)v;
    else if (!strcmp(name, "rs_awm")) sp.rs_awm = (int)v;
    else if (!strcmp(name, "rs_xa")) sp.rs_xa = (int)v;
    else if (!strcmp(name, "rs_xu")) sp.rs_xu = (int)v;
    else if (!strcmp(name, "rs_xdr")) sp.rs_xdr = (int)v;
    else if (!strcmp(name, "rs_mpv")) sp.rs_mpv = (int)v;
    else if (!strcmp(name, "rs_mpvw")) sp.rs_mpvw = (int)v;
    else if (!strcmp(name, "rs_mpvm")) sp.rs_mpvm = (int)v;
    else if (!strcmp(name, "rs_mr")) sp.rs_mr = (int)v;
    else if (!strcmp(name, "rs_mrd")) sp.rs_mrd = (int)v;
    else if (!strcmp(name, "rs_mrn")) sp.rs_mrn = (int)v;
    else if (!strcmp(name, "rs_sd")) sp.rs_sd = (int)v;
    else if (!strcmp(name, "rs_sdp")) sp.rs_sdp = (int)v;
    else if (!strcmp(name, "rs_sdx")) sp.rs_sdx = (int)v;
    else if (!strcmp(name, "rs_r4x")) sp.rs_r4x = (int)v;
    else if (!strcmp(name, "rs_r4xp")) sp.rs_r4xp = (int)v;
    else if (!strcmp(name, "rs_rxd")) sp.rs_rxd = (int)v;
    else if (!strcmp(name, "rs_xd2")) sp.rs_xd2 = (int)v;
    else if (!strcmp(name, "rs_hd")) sp.rs_hd = (int)v;
    else if (!strcmp(name, "rs_hdu")) sp.rs_hdu = (int)v;
    else if (!strcmp(name, "rs_hdd")) sp.rs_hdd = (int)v;
    else if (!strcmp(name, "rs_hdm")) sp.rs_hdm = (int)v;
    else if (!strcmp(name, "rs_lvt")) sp.rs_lvt = (int)v;
    else if (!strcmp(name, "rs_lvk")) sp.rs_lvk = (int)v;
    else if (!strcmp(name, "rs_lvr")) sp.rs_lvr = (int)v;
    else if (!strcmp(name, "rs_p1")) sp.rs_p1 = (int)v;
    else if (!strcmp(name, "rs_p1d")) sp.rs_p1d = (int)v;
    else if (!strcmp(name, "rs_dom")) sp.rs_dom = (int)v;
    else if (!strcmp(name, "rs_domd")) sp.rs_domd = (int)v;
    else if (!strcmp(name, "rs_domk")) sp.rs_domk = (int)v;
    else if (!strcmp(name, "rs_domr")) sp.rs_domr = (int)v;
    else if (!strcmp(name, "rs_le")) sp.rs_le = (int)v;
    else if (!strcmp(name, "rs_lem")) sp.rs_lem = (int)v;
    else if (!strcmp(name, "rs_lp")) sp.rs_lp = (int)v;
    else if (!strcmp(name, "rs_lpn")) sp.rs_lpn = (int)v;
    else if (!strcmp(name, "rs_fx")) sp.rs_fx = (int)v;
    else if (!strcmp(name, "rs_fxd")) sp.rs_fxd = (int)v;
    else if (!strcmp(name, "rs_fxm")) sp.rs_fxm = (int)v;
    else if (!strcmp(name, "rs_pvx")) sp.rs_pvx = (int)v;
    else if (!strcmp(name, "rs_bk")) sp.rs_bk = (int)v;
    else if (!strcmp(name, "rs_bkt")) sp.rs_bkt = (int)v;
    else if (!strcmp(name, "rs_bkn")) sp.rs_bkn = (int)v;
    else if (!strcmp(name, "rs_bkm")) sp.rs_bkm = (int)v;
    else if (!strcmp(name, "rs_b43")) sp.rs_b43 = (int)v;
    else if (!strcmp(name, "rs_b43d")) sp.rs_b43d = (int)v;
    else if (!strcmp(name, "rs_dz")) sp.rs_dz = (int)v;
    else if (!strcmp(name, "rs_dzl")) sp.rs_dzl = (int)v;
    else if (!strcmp(name, "rs_dzm")) sp.rs_dzm = (int)v;
    else if (!strcmp(name, "rs_rl")) sp.rs_rl = (int)v;
    else if (!strcmp(name, "rs_rlm")) sp.rs_rlm = (int)v;
    else if (!strcmp(name, "rs_mcx")) sp.rs_mcx = (int)v;
    else if (!strcmp(name, "rs_mep")) sp.rs_mep = (int)v;
    else if (!strcmp(name, "rs_mepm")) sp.rs_mepm = (int)v;
    else if (!strcmp(name, "rs_mepc")) sp.rs_mepc = (int)v;
    else if (!strcmp(name, "rs_mepw")) sp.rs_mepw = (int)v;
    else if (!strcmp(name, "rs_mepk")) sp.rs_mepk = (int)v;
    else if (!strcmp(name, "rs_mepg")) sp.rs_mepg = (int)v;
    else if (!strcmp(name, "rs_dfr")) sp.rs_dfr = (int)v;
    else if (!strcmp(name, "rs_dft")) sp.rs_dft = (int)v;
    else if (!strcmp(name, "rs_dfp")) sp.rs_dfp = (int)v;
    else if (!strcmp(name, "rs_dfm")) sp.rs_dfm = (int)v;
    else if (!strcmp(name, "rs_mepd")) sp.rs_mepd = (int)v;
    else if (!strcmp(name, "rs_mvt")) sp.rs_mvt = (int)v;
    else if (!strcmp(name, "rs_mva")) sp.rs_mva = (int)v;
    else if (!strcmp(name, "rs_mvd")) sp.rs_mvd = (int)v;
    else if (!strcmp(name, "rs_trp")) sp.rs_trp = (int)v;
    else if (!strcmp(name, "rs_sq")) sp.rs_sq = (int)v;   // 案 MY (16.128)
    else if (!strcmp(name, "rs_sqk")) sp.rs_sqk = (int)v;
    else if (!strcmp(name, "rs_sqm")) sp.rs_sqm = (int)v;
    else if (!strcmp(name, "rs_ans")) sp.rs_ans = (int)v;   // 案 NA (16.130)
    else if (!strcmp(name, "rs_anst")) sp.rs_anst = (int)v;
    else if (!strcmp(name, "rs_dfx")) sp.rs_dfx = (int)v;   // 案 NB (16.131)
    else if (!strcmp(name, "rs_lnf")) sp.rs_lnf = (int)v;   // 案 NE (16.132)
    else if (!strcmp(name, "rs_lnfd")) sp.rs_lnfd = (int)v;
    else if (!strcmp(name, "rs_razm")) sp.rs_razm = (int)v;   // 案 NC (16.131)
    else if (!strcmp(name, "rs_razq")) sp.rs_razq = (int)v;   // 案 MX (16.127)
    else if (!strcmp(name, "rs_xq")) sp.rs_xq = (int)v;   // 案 XQ (15.64)
    else if (!strcmp(name, "rs_xqw")) sp.rs_xqw = (int)v;
    else if (!strcmp(name, "rs_xqm")) sp.rs_xqm = (int)v;
    else if (!strcmp(name, "rs_etc")) sp.rs_etc = (int)v;
    else if (!strcmp(name, "rs_etcd")) sp.rs_etcd = (int)v;
    else if (!strcmp(name, "rs_etcm")) sp.rs_etcm = (int)v;
    else if (!strcmp(name, "rs_tr")) sp.rs_tr = (int)v;
    else if (!strcmp(name, "rs_svk")) sp.rs_svk = (int)v;
    else if (!strcmp(name, "rs_sva")) sp.rs_sva = (int)v;
    else if (!strcmp(name, "rs_svm")) sp.rs_svm = (int)v;
    else if (!strcmp(name, "rs_svp")) sp.rs_svp = (int)v;
    else if (!strcmp(name, "rs_tf")) sp.rs_tf = (int)v;
    else if (!strcmp(name, "rs_meps")) sp.rs_meps = (int)v < 1 ? 1 : (int)v;
    else if (!strcmp(name, "ws_me")) sp.ws_me = (int)v;
    else if (!strcmp(name, "f3_opw")) sp.f3_opw = (int)v;
    else if (!strcmp(name, "f3_opb")) sp.f3_opb = (int)v;
    else if (!strcmp(name, "rs_rdef")) sp.rs_rdef = (int)v;
    else if (!strcmp(name, "rs_rdefp")) sp.rs_rdefp = (int)v;
    else if (!strcmp(name, "rs_qn")) sp.rs_qn = (int)v;
    else if (!strcmp(name, "rs_qnd")) sp.rs_qnd = (int)v;
    else if (!strcmp(name, "rs_qnm")) sp.rs_qnm = (int)v;
    else if (!strcmp(name, "rs_qnr")) sp.rs_qnr = (int)v;
    else if (!strcmp(name, "rs_qnx")) sp.rs_qnx = (int)v;
    else if (!strcmp(name, "rs_qna")) sp.rs_qna = (int)v;
    else if (!strcmp(name, "rc")) sp.rc = (int)v;
    else if (!strcmp(name, "rc_ql")) sp.rc_ql = (int)v;
    else if (!strcmp(name, "rc_lmr")) sp.rc_lmr = (int)v;
    else if (!strcmp(name, "rc_rt")) sp.rc_rt = (int)v;
    else if (!strcmp(name, "rc_rd")) sp.rc_rd = (int)v;
    else if (!strcmp(name, "rc_rh")) sp.rc_rh = (int)v;
    else if (!strcmp(name, "rc_ma")) sp.rc_ma = (int)v;
    else if (!strcmp(name, "rc_mb")) sp.rc_mb = (int)v;
    else if (!strcmp(name, "rc_fut")) sp.rc_fut = (int)v;
    else if (!strcmp(name, "rc_raz")) sp.rc_raz = (int)v;
    else if (!strcmp(name, "rc_razd")) sp.rc_razd = (int)v;
    else if (!strcmp(name, "rc_se")) sp.rc_se = (int)v;
    else if (!strcmp(name, "rc_sem")) sp.rc_sem = (int)v;
    else if (!strcmp(name, "rc_dx")) sp.rc_dx = (int)v;
    else if (!strcmp(name, "rs_tz")) sp.rs_tz = (int)v;
    else if (!strcmp(name, "rs_tzd")) sp.rs_tzd = (int)v;
    else if (!strcmp(name, "rs_tzn")) sp.rs_tzn = (int)v;
    else if (!strcmp(name, "rs_tzx")) sp.rs_tzx = (int)v;
    else if (!strcmp(name, "rs_tzr")) sp.rs_tzr = (int)v;
    else if (!strcmp(name, "rs_tzv")) sp.rs_tzv = (int)v;
    else if (!strcmp(name, "rs_tzvd")) sp.rs_tzvd = (int)v;
    else if (!strcmp(name, "rs_tzvn")) sp.rs_tzvn = (int)v;
    else if (!strcmp(name, "ws_pct")) sp.ws_pct = (int)v;
    else if (!strcmp(name, "ws_ver")) sp.ws_ver = (int)v;
    else if (!strcmp(name, "ws_tact")) sp.ws_tact = (int)v;
    else if (!strcmp(name, "ws_ext3")) sp.ws_ext3 = (int)v;
    else if (!strcmp(name, "ws_dmax")) sp.ws_dmax = (int)v;
    else if (!strcmp(name, "rs_tactd")) sp.rs_tactd = (int)v;
    else if (!strcmp(name, "rs_tactr")) sp.rs_tactr = (int)v;
    else if (!strcmp(name, "rs_qlq")) sp.rs_qlq = (int)v;
    else if (!strcmp(name, "dfpn_hinit")) g_dfpn_hinit = (int)v;
    else if (!strcmp(name, "soft_early")) sp.soft_early = (int)v;
    else if (!strcmp(name, "early_ply")) sp.early_ply = (int)v;
    else if (!strcmp(name, "smp_solver")) sp.smp_solver = (int)v;
    else if (!strcmp(name, "solver_own")) sp.solver_own = (int)v;
    else if (!strcmp(name, "solver_ms")) sp.solver_ms = (int)v;
    else if (!strcmp(name, "trap")) sp.trap = (int)v;
    else if (!strcmp(name, "trap_k")) sp.trap_k = (int)v;
    else if (!strcmp(name, "trap_n")) sp.trap_n = (int)v;
    else if (!strcmp(name, "trap_margin")) sp.trap_margin = (int)v;
    else if (!strcmp(name, "trap_min")) sp.trap_min = (int)v;
    else if (!strcmp(name, "trap_ms")) sp.trap_ms = (int)v;
    else if (!strcmp(name, "smp_tt")) sp.smp_tt = (int)v;
    else if (!strcmp(name, "asym_own")) sp.asym_own = (int)v;
    else if (!strcmp(name, "asym_opp")) sp.asym_opp = (int)v;
    else if (!strcmp(name, "asym_lmr")) sp.asym_lmr = (int)v;
    else if (!strcmp(name, "smp_idle")) sp.smp_idle = (int)v;
    else if (!strcmp(name, "smp_skip")) sp.smp_skip = (int)v;
    else if (!strcmp(name, "dfdef_pct")) sp.dfdef_pct = (int)v;
    else if (!strcmp(name, "dfver_pct")) sp.dfver_pct = (int)v;
    else if (!strcmp(name, "dfver_l3")) sp.dfver_l3 = (int)v;
    else if (!strcmp(name, "lts")) sp.lts = (int)v;
    else if (!strcmp(name, "long_ms")) sp.long_ms = (int)v;
    else if (!strcmp(name, "duel")) sp.duel = (int)v;
    else if (!strcmp(name, "duel_k")) sp.duel_k = (int)v;
    else if (!strcmp(name, "duel_min")) sp.duel_min = (int)v;
    else if (!strcmp(name, "duel_margin")) sp.duel_margin = (int)v;
    else if (!strcmp(name, "duel_pred")) sp.duel_pred = (int)v;
    else if (!strcmp(name, "duel_h")) sp.duel_h = (int)v;
    else if (!strcmp(name, "rb")) sp.rb = (int)v;
    else if (!strcmp(name, "rb_s")) sp.rb_s = (int)v;
    else if (!strcmp(name, "rb_m")) sp.rb_m = (int)v;
    else if (!strcmp(name, "rb_min")) sp.rb_min = (int)v;
    else if (!strcmp(name, "rb_c")) sp.rb_c = (int)v;
    else if (!strcmp(name, "vct_vsvcf")) sp.vct_vsvcf = (int)v;
    else if (!strcmp(name, "ns")) sp.ns = (int)v;
    else if (!strcmp(name, "ns_c3")) sp.ns_c3 = (int)v;
    else if (!strcmp(name, "ns_c4")) sp.ns_c4 = (int)v;
    else if (!strcmp(name, "ns_lk")) sp.ns_lk = (int)v;
    else if (!strcmp(name, "ns_lmin")) sp.ns_lmin = (int)v;
    else if (!strcmp(name, "ns_r4")) sp.ns_r4 = (int)v;
    else if (!strcmp(name, "ns_r3")) sp.ns_r3 = (int)v;
    else if (!strcmp(name, "ns_rpv")) sp.ns_rpv = (int)v;
    else if (!strcmp(name, "ns_rimp")) sp.ns_rimp = (int)v;
    else if (!strcmp(name, "ns_rh")) sp.ns_rh = (int)v;
    else if (!strcmp(name, "ns_ma")) sp.ns_ma = (int)v;
    else if (!strcmp(name, "ns_mb")) sp.ns_mb = (int)v;
    else if (!strcmp(name, "ns_mimp")) sp.ns_mimp = (int)v;
    else if (!strcmp(name, "ns_m4")) sp.ns_m4 = (int)v;
    else if (!strcmp(name, "ns_mpv")) sp.ns_mpv = (int)v;
    else if (!strcmp(name, "ns_fd")) sp.ns_fd = (int)v;
    else if (!strcmp(name, "ns_fm")) sp.ns_fm = (int)v;
    else if (!strcmp(name, "ns_vcf")) sp.ns_vcf = (int)v;
    else if (!strcmp(name, "ns_vcfd")) sp.ns_vcfd = (int)v;
    else if (!strcmp(name, "ns_rcut")) sp.ns_rcut = (int)v;
    else if (!strcmp(name, "ns_rmax")) sp.ns_rmax = (int)v;
    else if (!strcmp(name, "ns_rfloor")) sp.ns_rfloor = (int)v;
    else if (!strcmp(name, "ns_rca")) sp.ns_rca = (int)v;
    else if (!strcmp(name, "ns_rneg")) sp.ns_rneg = (int)v;
    else if (!strcmp(name, "b4f3")) sp.b4f3 = (int)v;
    else if (!strcmp(name, "b4f3_depth")) sp.b4f3_depth = (int)v;
    else if (!strcmp(name, "b4f3_rad")) sp.b4f3_rad = (int)v;
    else if (!strcmp(name, "ns_vgate")) sp.ns_vgate = (int)v;
    else if (!strcmp(name, "ns_qd")) sp.ns_qd = (int)v;
    else if (!strcmp(name, "ns_ql")) sp.ns_ql = (int)v;
    else if (!strcmp(name, "ns_qlfull")) sp.ns_qlfull = (int)v;
    else if (!strcmp(name, "ns_mt")) sp.ns_mt = (int)v;
    else if (!strcmp(name, "ns_mtk")) sp.ns_mtk = (int)v;
    else if (!strcmp(name, "ns_root")) sp.ns_root = (int)v;
    else if (!strcmp(name, "qs4")) sp.qs4 = (int)v;
    else if (!strcmp(name, "dgate")) sp.dgate = (int)v;
    else if (!strcmp(name, "dgate_soft")) sp.dgate_soft = (int)v;
    else if (!strcmp(name, "dgate_own")) sp.dgate_own = (int)v;
    else if (!strcmp(name, "dgate_depth")) sp.dgate_depth = (int)v;
    else if (!strcmp(name, "lts_margin")) sp.lts_margin = (int)v;
    else if (!strcmp(name, "lts_own_pct")) sp.lts_own_pct = (int)v;
    else if (!strcmp(name, "rz")) sp.rz = (int)v;
    else if (!strcmp(name, "ts_pct")) sp.ts_pct = (int)v;
    else if (!strcmp(name, "tp")) sp.tp = (int)v;
    else if (!strcmp(name, "tpv")) sp.tpv = (int)v;
    else if (!strcmp(name, "tpv_lazy")) sp.tpv_lazy = (int)v;
    else if (!strcmp(name, "tpv_own")) g_tpv_own = (int)v;
    else if (!strcmp(name, "tpv_opp")) g_tpv_opp = (int)v;
    else if (!strcmp(name, "tpv_nodes")) g_tpv_nodes = v;
    else if (!strcmp(name, "tpo")) sp.tpo = (int)v;
    else if (!strcmp(name, "tpo_depth")) sp.tpo_depth = (int)v;
    else if (!strcmp(name, "tpo_own")) sp.tpo_own = (int)v;
    else if (!strcmp(name, "tpo_opp")) sp.tpo_opp = (int)v;
    else if (!strcmp(name, "tp_min_depth")) sp.tp_min_depth = (int)v;
    else if (!strcmp(name, "tp_own")) g_tp_own = (int)v;
    else if (!strcmp(name, "tp_opp")) g_tp_opp = (int)v;
    else if (!strcmp(name, "tp_lo")) g_tp_lo = (int)v;
    else if (!strcmp(name, "tp_cap")) g_tp_cap = (int)v;
    else if (!strcmp(name, "tp_nodes")) g_tp_nodes = v;
    else if (!strcmp(name, "ts_tree")) sp.ts_tree = (int)v;
    else if (!strcmp(name, "ts_tree_tt")) sp.ts_tree_tt = (int)v;
    else if (!strcmp(name, "ts_tree_side")) sp.ts_tree_side = (int)v;
    else if (!strcmp(name, "ts_tree_fail")) sp.ts_tree_fail = (int)v;
    else if (!strcmp(name, "ts_tree_pv")) sp.ts_tree_pv = (int)v;
    else if (!strcmp(name, "ts_tree_root")) sp.ts_tree_root = (int)v;
    else if (!strcmp(name, "mcp")) sp.mcp = (int)v, mcp_init();
    else if (!strcmp(name, "mcp_mul")) sp.mcp_mul = (int)v, mcp_init();
    else if (!strcmp(name, "mcp_tact")) sp.mcp_tact = (int)v;
    else if (!strcmp(name, "mcp_pv")) sp.mcp_pv = (int)v;
    else if (!strcmp(name, "fut")) sp.fut = (int)v;
    else if (!strcmp(name, "fut_margin")) sp.fut_margin = (int)v;
    else if (!strcmp(name, "fut_depth")) sp.fut_depth = (int)v;
    else if (!strcmp(name, "razor")) sp.razor = (int)v;
    else if (!strcmp(name, "razor_margin")) sp.razor_margin = (int)v;
    else if (!strcmp(name, "razor_depth")) sp.razor_depth = (int)v;
    else if (!strcmp(name, "ts_tree_depth")) sp.ts_tree_depth = (int)v;
    else if (!strcmp(name, "ts_tree_plies")) sp.ts_tree_plies = (int)v;
    else if (!strcmp(name, "ts_tree_eval")) sp.ts_tree_eval = (int)v;
    else if (!strcmp(name, "dfver_ts")) sp.dfver_ts = (int)v;
    else if (!strcmp(name, "rz_depth")) sp.rz_depth = (int)v;
    else if (!strcmp(name, "rz_after")) sp.rz_after = (int)v;
    else if (!strcmp(name, "rz_len")) sp.rz_len = (int)v;
    else if (!strcmp(name, "rz_rad")) sp.rz_rad = (int)v;
    else if (!strcmp(name, "rz_lines")) sp.rz_lines = (int)v;
    else if (!strcmp(name, "rz_red")) sp.rz_red = (int)v;
    else if (!strcmp(name, "leaf_vcf")) sp.leaf_vcf = (int)v;
    else if (!strcmp(name, "no_leaf_probe")) sp.no_leaf_probe = (int)v;
    else if (!strcmp(name, "leaf_vcf_depth")) sp.leaf_vcf_depth = (int)v;
    else if (!strcmp(name, "tz")) sp.tz = (int)v;
    else if (!strcmp(name, "vz")) sp.vz = (int)v;
    else if (!strcmp(name, "tfut")) sp.tfut = (int)v;
    else if (!strcmp(name, "ttfirst")) sp.ttfirst = (int)v;
    else if (!strcmp(name, "lmr_tact")) sp.lmr_tact = (int)v;
    else if (!strcmp(name, "def_scale")) sp.def_scale = (int)v;
    else if (!strcmp(name, "probcut")) sp.probcut = (int)v;
    else if (!strcmp(name, "tvct")) sp.tvct = (int)v;
    else if (!strcmp(name, "tvct_depth")) sp.tvct_depth = (int)v;
    else if (!strcmp(name, "tvct_min")) sp.tvct_min = (int)v;
    else if (!strcmp(name, "tvct_pv")) sp.tvct_pv = (int)v;
    else if (!strcmp(name, "tvct_mode")) sp.tvct_mode = (int)v;
    else if (!strcmp(name, "tvct_plies")) sp.tvct_plies = (int)v;
    else if (!strcmp(name, "ohist")) sp.ohist = (int)v;
    else if (!strcmp(name, "okill")) sp.okill = (int)v;
    else if (!strcmp(name, "bdd")) sp.bdd = (int)v;
    else if (!strcmp(name, "bdd_depth")) sp.bdd_depth = (int)v;
    else if (!strcmp(name, "bdd_after")) sp.bdd_after = (int)v;
    else if (!strcmp(name, "bdd_r")) sp.bdd_r = (int)v;
    else if (!strcmp(name, "bdd_maxd")) sp.bdd_maxd = (int)v;
    else if (!strcmp(name, "bd")) sp.bd = (int)v;
    else if (!strcmp(name, "bd_depth")) sp.bd_depth = (int)v;
    else if (!strcmp(name, "bd_after")) sp.bd_after = (int)v;
    else if (!strcmp(name, "bd_r")) sp.bd_r = (int)v;
    else if (!strcmp(name, "bd_retry")) sp.bd_retry = (int)v;
    else if (!strcmp(name, "sing")) sp.sing = (int)v;
    else if (!strcmp(name, "sing_depth")) sp.sing_depth = (int)v;
    else if (!strcmp(name, "sing_margin")) sp.sing_margin = (int)v;
    else if (!strcmp(name, "sing_mc")) sp.sing_mc = (int)v;
    else if (!strcmp(name, "iid")) sp.iid = (int)v;
    else if (!strcmp(name, "ph")) sp.ph = (int)v;
    else if (!strcmp(name, "ph_malus")) sp.ph_malus = (int)v;
    else if (!strcmp(name, "l3x")) sp.l3x = (int)v;
    else if (!strcmp(name, "l3x_depth")) sp.l3x_depth = (int)v;
    else if (!strcmp(name, "l3x_min")) sp.l3x_min = (int)v;
    else if (!strcmp(name, "l3x_top")) sp.l3x_top = (int)v;
    else if (!strcmp(name, "l3x_ext")) sp.l3x_ext = (int)v;
    else if (!strcmp(name, "l3x_w")) sp.l3x_w = (int)v;
    else if (!strcmp(name, "qpot")) sp.qpot = (int)v;
    else if (!strcmp(name, "qfit")) sp.qfit = (int)v;
    else if (!strcmp(name, "qkeep")) sp.qkeep = (int)v;
    else if (!strcmp(name, "qkeep_min")) sp.qkeep_min = (int)v;
    else if (!strcmp(name, "qfit_depth")) sp.qfit_depth = (int)v;
    else if (!strcmp(name, "qpot_depth")) sp.qpot_depth = (int)v;
    else if (!strcmp(name, "qpot_w")) sp.qpot_w = (int)v;
    else if (!strcmp(name, "qpot_tact")) sp.qpot_tact = (int)v;
    else if (!strcmp(name, "pc_depth")) sp.pc_depth = (int)v;
    else if (!strcmp(name, "pc_margin")) sp.pc_margin = (int)v;
    else if (!strcmp(name, "pc_red")) sp.pc_red = (int)v;
    else if (!strcmp(name, "pc_moves")) sp.pc_moves = (int)v;
    else if (!strcmp(name, "tfut_margin")) sp.tfut_margin = (int)v;
    else if (!strcmp(name, "vz_depth")) sp.vz_depth = (int)v;
    else if (!strcmp(name, "vz_nodes")) sp.vz_nodes = (int)v;
    else if (!strcmp(name, "vz_keep")) sp.vz_keep = (int)v;
    else if (!strcmp(name, "vz_pv")) sp.vz_pv = (int)v;
    else if (!strcmp(name, "vz_tact")) sp.vz_tact = (int)v;   // 1 = 圏の中の手を戦術的な手として枝刈り・LMR から守る
    else if (!strcmp(name, "vz_root")) sp.vz_root = (int)v;
    else if (!strcmp(name, "vz_root_nodes")) sp.vz_root_nodes = (int)v;
    else if (!strcmp(name, "tz_depth")) sp.tz_depth = (int)v;
    else if (!strcmp(name, "tz_nodes")) sp.tz_nodes = (int)v;
    else if (!strcmp(name, "tz_ext")) sp.tz_ext = (int)v;
    else if (!strcmp(name, "nmp")) sp.nmp = (int)v;
    else if (!strcmp(name, "nmp_depth")) sp.nmp_depth = (int)v;
    else if (!strcmp(name, "nmp_r")) sp.nmp_r = (int)v;
    else if (!strcmp(name, "own_vcf")) sp.own_vcf = (int)v;
    else if (!strcmp(name, "ext_four")) sp.ext_four = (int)v;
    else if (!strcmp(name, "ext_limit")) sp.ext_limit = (int)v;
    else if (!strcmp(name, "lmr_log")) { sp.lmr_log = (int)v; lmr_table_ok = 0; }
    else if (!strcmp(name, "lmr_log_min")) sp.lmr_log_min = (int)v;
    else if (!strcmp(name, "lmr_pv")) sp.lmr_pv = (int)v;
    else if (!strcmp(name, "tact_own")) sp.tact_own = (int)v;
    else if (!strcmp(name, "tact_def")) sp.tact_def = (int)v;
    else if (!strcmp(name, "vct_dfpn")) sp.vct_dfpn = (int)v;
    else if (!strcmp(name, "def_line")) sp.def_line = (int)v;
    else if (!strcmp(name, "policy")) sp.policy = (int)v;
    else if (!strcmp(name, "lmr_pol")) sp.lmr_pol = (int)v;
    else if (!strcmp(name, "lmr_pol_max")) sp.lmr_pol_max = (int)v;
    else if (!strcmp(name, "def_own4")) sp.def_own4 = (int)v;
    else if (!strcmp(name, "bfm")) sp.bfm = (int)v;
    else if (!strcmp(name, "bfm_d")) sp.bfm_d = (int)v;
    else if (!strcmp(name, "bfm_k")) sp.bfm_k = (int)v;
    else if (!strcmp(name, "bfm_margin")) sp.bfm_margin = (int)v;
    else if (!strcmp(name, "bfm_pct")) sp.bfm_pct = (int)v;
    else if (!strcmp(name, "bfm_share")) sp.bfm_share = (int)v;
    else if (!strcmp(name, "bfm_veto")) sp.bfm_veto = (int)v;
    else if (!strcmp(name, "ch")) sp.ch = (int)v;
    else if (!strcmp(name, "ch_depth")) sp.ch_depth = (int)v;
    else if (!strcmp(name, "keep4")) sp.keep4 = (int)v;
    else if (!strcmp(name, "keep4_def")) sp.keep4_def = (int)v;
    else if (!strcmp(name, "defer4")) sp.defer4 = (int)v;
    else if (!strcmp(name, "defer4_def")) sp.defer4_def = (int)v;
    else if (!strcmp(name, "def_vcf_nodes")) sp.def_vcf_nodes = (int)v;
    else if (!strcmp(name, "def_vcf_depth")) sp.def_vcf_depth = (int)v;
    else if (!strcmp(name, "def_vcf_min")) sp.def_vcf_min = (int)v;
    else if (!strcmp(name, "def_own4_depth")) sp.def_own4_depth = (int)v;
    else if (!strcmp(name, "dfpn_vcf")) g_dfpn_vcf_nodes = v;
    else if (!strcmp(name, "dfpn_zt")) g_dfpn_zt = (int)v;
    else if (!strcmp(name, "fvcf")) g_fvcf = (int)v;
    else if (!strcmp(name, "ts_light")) g_ts_light = (int)v;
    else if (!strcmp(name, "opp_scale")) g_eval_params.opp_scale = (int)v;
    else if (!strcmp(name, "opp_early")) g_eval_params.opp_early = (int)v;
    else if (!strcmp(name, "early_n")) g_eval_params.early_n = (int)v;
    else if (!strcmp(name, "opp_smooth")) g_eval_params.opp_smooth = (int)v;
    else if (!strcmp(name, "opp_late")) g_eval_params.opp_late = (int)v;
    else if (!strcmp(name, "late_n")) g_eval_params.late_n = (int)v;
    else if (!strcmp(name, "tens")) g_eval_params.tens = (int)v;
    else if (!strcmp(name, "tens_s0")) g_eval_params.tens_s0 = (int)v;
    else if (!strcmp(name, "bmv_me")) g_eval_params.bmv_me = (int)v;
    else if (!strcmp(name, "cont")) g_eval_params.cont = (int)v;
    else if (!strcmp(name, "cont_th")) g_eval_params.cont_th = (int)v;
    else if (!strcmp(name, "bmv_op")) g_eval_params.bmv_op = (int)v;
    else if (!strcmp(name, "cross")) g_eval_params.cross = (int)v;
    else if (!strcmp(name, "tempo")) g_eval_params.tempo = (int)v;
    else if (!strcmp(name, "sym")) g_eval_params.sym = (int)v;
    else if (!strcmp(name, "symt")) g_eval_params.symt = (int)v;
    else if (!strcmp(name, "table")) g_eval_params.use_table = (int)v;
    else if (!strcmp(name, "race")) g_eval_params.race = (int)v;
    else if (!strcmp(name, "cnt_f3_me")) g_eval_params.cnt_f3_me = (int)v;
    else if (!strcmp(name, "cnt_f3_op")) g_eval_params.cnt_f3_op = (int)v;
    else if (!strcmp(name, "cnt_b4_me")) g_eval_params.cnt_b4_me = (int)v;
    else if (!strcmp(name, "cnt_b4_op")) g_eval_params.cnt_b4_op = (int)v;
    else if (!strcmp(name, "thd_w")) g_eval_params.thd_w = (int)v;
    else if (!strcmp(name, "thd_c")) g_eval_params.thd_c = (int)v;
    else if (!strcmp(name, "o4_w")) g_eval_params.o4_w = (int)v;
    else if (!strcmp(name, "o4_t")) g_eval_params.o4_t = (int)v;
    else if (!strcmp(name, "or_w")) g_eval_params.or_w = (int)v;
    else if (!strcmp(name, "or_c")) g_eval_params.or_c = (int)v;
    else if (!strcmp(name, "mr_w")) g_eval_params.mr_w = (int)v;
    else if (!strncmp(name, "race_own", 8) && name[8] >= '0' && name[8] < '0' + EVAL_RACE_LEVELS) g_eval_params.race_own[name[8] - '0'] = (int)v;
    else if (!strncmp(name, "race_opp", 8) && name[8] >= '0' && name[8] < '0' + EVAL_RACE_LEVELS) g_eval_params.race_opp[name[8] - '0'] = (int)v;
    else if (!strncmp(name, "threat", 6) && strlen(name) == 9) {
        // threat<手番 0=黒 1=白><0=手番側 1=相手側><種類>  例: threat010
        int a = name[6] - '0', s2 = name[7] - '0', k = name[8] - '0';
        if (a < 0 || a > 1 || s2 < 0 || s2 > 1 || k < 0 || k >= THREAT_COUNT) return 0;
        g_eval_params.threat[a][s2][k] = (int)v;
    }
    else if (!strncmp(name, "line", 4) && atoi(name + 4) >= 0 && atoi(name + 4) < P_COUNT) g_eval_params.line[atoi(name + 4)] = (int)v;
    else if (!strncmp(name, "combo", 5) && atoi(name + 5) >= 0 && atoi(name + 5) < P4_COUNT) g_eval_params.combo[atoi(name + 5)] = (int)v;
    else return 0;
    return 1;
}

// ---------------------------------------------------------------- 手生成

typedef struct {
    int pos;
    int score;
    int value;      // パターン点 (攻め + 守り)。history などを含まない
    int tactical;   // 三・四を作る、または相手の三・四の点をふさぐ
    int seed;       // 案 EA: 打った後の「両取りの種」(F2x2 以上の点) の数の増減 (自分の増 − 相手の増)。rs_seed の時だけ
} Move;

#define DEF_SCALE sp.def_scale    // 守り (相手の点) の重み /64 (既定 52、INFO p_def_scale)

// 手の並べ方の重み (policy_data.c、Rapfi の最善手に合わせた線パターン・Pattern4 の点) を pattern_index で引ける形に広げたもの。
// [手番の色][0 = 自分のパターン、1 = 相手のパターン][pattern_index]。g_p4_table はルールで変わるので search_root で作り直す
// パターン履歴の組の番号: 4 方向の線パターンを並べ替えて同じになる組に同じ番号 (1365 通り)
static uint16_t ph_class[PIDX_COUNT];
static int ph_ok;
static void ph_init(void) {
    static int16_t id[PIDX_COUNT];
    int n = 0;
    memset(id, -1, sizeof id);
    for (int i = 0; i < PIDX_COUNT; i++) {
        uint8_t p[4] = {(uint8_t)(i / (P_COUNT * P_COUNT * P_COUNT)), (uint8_t)(i / (P_COUNT * P_COUNT) % P_COUNT), (uint8_t)(i / P_COUNT % P_COUNT), (uint8_t)(i % P_COUNT)};
        for (int a = 0; a < 4; a++)
            for (int k = a + 1; k < 4; k++)
                if (p[k] < p[a]) { uint8_t t = p[a]; p[a] = p[k]; p[k] = t; }
        int key = pattern_index(p);
        if (id[key] < 0) id[key] = (int16_t)n++;
        ph_class[i] = (uint16_t)id[key];
    }
    ph_ok = 1;
}
static inline void ph_add(int *h, int bonus) { *h += bonus - *h * (bonus < 0 ? -bonus : bonus) / 16384; }
static int16_t pol_tab[3][2][PIDX_COUNT];
static int pol_ok, pol_rule;
static void policy_init(void) {
    for (int i = 0; i < PIDX_COUNT; i++) {
        int p[4] = {i / (P_COUNT * P_COUNT * P_COUNT), i / (P_COUNT * P_COUNT) % P_COUNT, i / P_COUNT % P_COUNT, i % P_COUNT};
        for (int c = 1; c <= 2; c++) {
            int me = g_policy_p4_me[c - 1][g_p4_table[i]], op = g_policy_p4_op[c - 1][g_p4_table[i]];
            for (int d = 0; d < 4; d++) {
                me += g_policy_line_me[c - 1][p[d]];
                op += g_policy_line_op[c - 1][p[d]];
            }
            pol_tab[c][0][i] = (int16_t)me;
            pol_tab[c][1][i] = (int16_t)op;
        }
    }
    pol_ok = 1;
}

static inline int cheb_dist(int a, int b) {
    int dx = pos_x(a) - pos_x(b), dy = pos_y(a) - pos_y(b);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int d = dx > dy ? dx : dy;
    return d > 6 ? 6 : d;
}

// 相手の四・活三への防ぎ手か: 相手がそこに打つとその線で四以上になる点
static inline int blocks_threat(const Board *b, int op, int q) {
    // 4 方向のどれかが四 (止め四・達四・一直線の四四) なら合成は BLOCK4 以上、どれも四でなければ BLOCK4 未満 (五を除く)
    int p4 = b->pat4[op][q];
    if (p4 < P4_BLOCK4) return 0;
    if (p4 != P4_FIVE) return 1;
    const uint8_t *pt = b->pat[op][q];
    for (int d = 0; d < 4; d++)
        if (pt[d] >= P_B4 && pt[d] <= P_D4) return 1;
    return 0;
}

// mode: 0 = 通常 (近くの空点すべて。op_threat なら防ぎ手と自分の四だけ)、1 = 静止探索 (自分の四だけ)
// tzon: 脅威圏 (c->tzmark == c->tzgen の点) と自分の四だけ
static int gen_moves(Ctx *c, Move *out, int me, int op, int op_threat, int ttmove, int ply, int mode, int tzon) {
    Board *b = c->b;
    int n = 0;
    if (b->nmoves == 0) {
        out[0].pos = to_pos(b->size / 2, b->size / 2);
        out[0].score = 0;
        out[0].tactical = 0;
        out[0].value = 0;
        return 1;
    }
    const int *k = ply < MAX_PLY ? c->killer[ply] : NULL;
    // 石のある範囲 ±2 だけを見る
    int x0, x1, y0, y1;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    const int16_t *vme = g_cell_value[me], *vop = g_cell_value[op];
    const int *hist = c->history[me];
    const int *ok2 = ply + 1 < MAX_PLY ? c->killer[ply + 1] : NULL;
    int phon = sp.ph && mode != 1;
    const int (*ph)[PH_CLASSES] = c->ph[me];
    if (phon && !ph_ok) ph_init();
    int polon = sp.policy && b->nmoves >= 2;
    int lastm = polon ? b->moves[b->nmoves - 1] : 0, mylast = polon ? b->moves[b->nmoves - 2] : 0;
    int defl = op_threat && sp.def_line;
    if (defl) {
        // 相手の活三 (達四・四四の点) への受けは、その点を通る四の線の上で相手が四を作れる点だけ (他の点では線は変わらない)
        c->tzgen++;
        for (int y = y0; y <= y1; y++) {
            int q = to_pos(x0, y);
            for (int x = x0; x <= x1; x++, q++) {
                if (b->cell[q] != EMPTY || b->pat4[op][q] != P4_FLEX4 || !legal(b, op, q)) continue;
                c->tzmark[q] = c->tzgen;
                for (int d = 0; d < 4; d++) {
                    if (b->pat[op][q][d] < P_B4 || b->pat[op][q][d] > P_D4) continue;
                    for (int k = -4; k <= 4; k++) {
                        int r = q + k * DIR_OFFSET[d];
                        if (r < 0 || r >= NCELL || b->cell[r] != EMPTY) continue;
                        if (b->pat[op][r][d] >= P_B4 && b->pat[op][r][d] <= P_D4) c->tzmark[r] = c->tzgen;
                    }
                }
            }
        }
    }
    // 繰り返しの中で変わらない値 (out への書き込みと別名になり得る大域変数を毎回読み直さないよう、先に読む)
    const int q_min_p4 = sp.q_min_p4, drop4 = c->drop4, tact_own = sp.tact_own, tact_def = sp.tact_def;
    const int keep4 = sp.keep4 && !op_threat && !tzon && !c->keep_off && mode != 1 && (sp.keep4 >= 2 || ply == 0), keep4_def = sp.keep4_def;
    const int policy1 = sp.policy == 1, ohist = sp.ohist, okill = ok2 ? sp.okill : 0, phw = sp.ph;
    const unsigned tzgen = c->tzgen;
    const int k0 = k ? k[0] : -2, k1 = k ? k[1] : -2;
    for (int y = y0; y <= y1; y++) {
        const int q0 = to_pos(0, y);
        for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {   // 空いていて 2 マス以内に石のあるマス (左から順)
            const int q = q0 + __builtin_ctz(row);
            int a = b->pat4[me][q], d = b->pat4[op][q];
            if (mode == 1 && (a < q_min_p4 || a > P4_BLOCK4_FLEX3)) continue;
            if (op_threat && a < P4_BLOCK4 && !blocks_threat(b, op, q)) continue;
            if (defl && a < P4_BLOCK4 && c->tzmark[q] != tzgen) continue;
            if (drop4 && (a == P4_BLOCK4 || a == P4_BLOCK4_PLUS) && !blocks_threat(b, op, q)) continue;
            if (keep4 && a == P4_BLOCK4 && d < keep4_def) continue;
            if (tzon && a < P4_BLOCK4 && c->tzmark[q] != tzgen) continue;
            int s = vme[board_pidx(b, me, q)] + vop[board_pidx(b, op, q)] * DEF_SCALE / 64;
            if (polon && (policy1 || a < P4_BLOCK4)) {
                // 表の点 (1 logit = 256) を今の点の尺度 (100 ≒ 1 logit) に直す
                int pv = s * g_policy_base_scale / 100 + pol_tab[me][0][board_pidx(b, me, q)] +
                         pol_tab[me][1][board_pidx(b, op, q)] + g_policy_dist_last[cheb_dist(q, lastm)] +
                         g_policy_dist_mine[cheb_dist(q, mylast)];
                s = pv * 100 / 256;
            }
            out[n].value = s;
            s = s * 16 + hist[q] / 64;
            if (ohist) s += c->history[op][q] / 64 * ohist / 64;
            if (okill && (q == ok2[0] || q == ok2[1])) s += okill;
            if (phon) s += (ph[0][ph_class[board_pidx(b, me, q)]] + ph[1][ph_class[board_pidx(b, op, q)]]) * phw / 64;
            if (q == ttmove) s += 1 << 28;
            else if (q == k0 || q == k1) s += 1 << 12;
            out[n].pos = q;
            out[n].score = s;
            out[n].tactical = a >= tact_own || d >= tact_def;
            n++;
        }
    }
    return n;
}

// 挿入ソート (降順)。ルート用
static void sort_moves(Move *m, int n) {
    for (int i = 1; i < n; i++) {
        Move t = m[i];
        int j = i - 1;
        while (j >= 0 && m[j].score < t.score) { m[j + 1] = m[j]; j--; }
        m[j + 1] = t;
    }
}

// 置換表の手が gen_moves の出す手か (ttfirst 用。gen_moves の絞り込みと同じ条件)
static int gen_ok(Ctx *c, int q, int me, int op, int op_threat, int mode) {
    Board *b = c->b;
    if (q < 0 || q >= NCELL || b->nmoves == 0 || b->cell[q] != EMPTY || !b->near[q]) return 0;
    int a = b->pat4[me][q];
    if (mode == 1 && (a < sp.q_min_p4 || a > P4_BLOCK4_FLEX3)) return 0;
    if (op_threat && a < P4_BLOCK4 && !blocks_threat(b, op, q)) return 0;
    if (c->drop4 && (a == P4_BLOCK4 || a == P4_BLOCK4_PLUS) && !blocks_threat(b, op, q)) return 0;
    if (sp.keep4 >= 2 && a == P4_BLOCK4 && b->pat4[op][q] < sp.keep4_def && !op_threat && mode != 1) return 0;
    return 1;
}

// i 番目以降で最も点の高い手を i 番目に持ってくる (枝刈りで早く打ち切ることが多いので全部は並べない)
static inline void pick_move(Move *m, int i, int n) {
    int bi = i, bs = m[i].score;
#pragma GCC unroll 4
    for (int j = i + 1; j < n; j++)
        if (m[j].score > bs) bs = m[j].score, bi = j;
    if (bi != i) { Move t = m[i]; m[i] = m[bi]; m[bi] = t; }
}

// ---------------------------------------------------------------- PVS

static inline void check_time(Ctx *c) {
    if ((c->nodes & 1023) == 0) {
        if (c->id == 0 && now_ms() - c->t0 >= c->hard_ms) c->stop = 1;
        if (__atomic_load_n(&g_stop, __ATOMIC_RELAXED) || __atomic_load_n(&g_abort, __ATOMIC_RELAXED)) c->stop = 1;
    }
    if (c->max_nodes && c->nodes >= c->max_nodes) c->stop = 1;
}

// 浅い深さで、戦術的でない手を何手まで調べるか
static const int LMP_COUNT[5] = {0, 6, 10, 16, 24};


#define TSFAIL_SIZE (1u << 15)
static _Thread_local uint64_t tsfail[TSFAIL_SIZE];   // 本探索の中の ts で勝てなかった局面 (予算込みのキー)
static _Thread_local int tstree_gate = 1;   // 本探索の中の ts を使う反復か (ts_tree_root)
long tstree_stat[12];   // 本探索の中の ts: 呼んだ回数、ノード、残りの深さ別 [2+d]、勝ち [10]
long nmp_stat[4];
long vz_stat[6];   // 相手の VCT の圏: 調べた回数、勝ち、圏が取れた、絞る前の手の数、絞った後の手の数、ルートで外した手
// 圏の外でも読む手: 自分の四の点を増やす形 (止め三以上。三三の点だけの活二×2 は除く) — 証明木の受け側の四が変わり得る
static inline int vz_keep_move(const Board *b, int me, int q) {
    int a = b->pat4[me][q];
    return a >= sp.vz_keep && !(sp.vz_keep <= P4_FLEX2_2X && a == P4_FLEX2_2X);
}
// 相手に VCT の元 (三・四を作れる点) があるか
static inline int vz_gate(const Board *b, int op) {
    const int16_t *c = b->p4cnt[op];
    for (int k = P4_FLEX3; k <= P4_BLOCK4_FLEX3; k++)
        if (c[k]) return 1;
    return 0;
}
// 相手 (op) にパスしたら VCT があるとき、その証明の圏に印を付ける (c->tzmark == c->tzgen)。圏が取れたら 1
// 案 AF: 相手に四三の点 (打つと四と活三が同時にできる点) があるとき、自分の手はその四三を崩す点と自分の四だけに絞る。
// 他の手 (静かな手・自分の三) を打つと、相手は四三を打ち、自分は四を止めるしかなく、残った活三が達四になって負ける。
// 崩す点 = 四三の点そのものと、その点を通る三・四の線の上の空点 (±b4f3_rad。広めに取るので絞り過ぎない)。
// 相手の四三の点の数を返す (0 なら絞らない)
long b4f3_stat[3];
static int b4f3_mark(Ctx *c, Board *b, int op) {
    int x0, x1, y0, y1, cnt = 0;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    c->tzgen++;
    for (int y = y0; y <= y1; y++) {
        int q = to_pos(x0, y);
        for (int x = x0; x <= x1; x++, q++) {
            if (b->cell[q] != EMPTY || b->pat4[op][q] != P4_BLOCK4_FLEX3 || !legal(b, op, q)) continue;
            cnt++;
            c->tzmark[q] = c->tzgen;
            for (int d = 0; d < 4; d++) {
                if (b->pat[op][q][d] < P_F3 || b->pat[op][q][d] > P_D4) continue;
                for (int k = -sp.b4f3_rad; k <= sp.b4f3_rad; k++) {
                    int r = q + k * DIR_OFFSET[d];
                    if (r < 0 || r >= NCELL || b->cell[r] != EMPTY) continue;
                    c->tzmark[r] = c->tzgen;
                }
            }
        }
    }
    return cnt;
}

static int vz_mark(Ctx *c, Board *b, int op, long nodes) {
    DfpnResult r;
    vz_stat[0]++;
    if (!dfpn_vct(b, op, nodes, 0, &r)) return 0;
    vz_stat[1]++;
    static _Thread_local int cells[NCELL];
    int nz = dfpn_vct_zone(b, op, cells, NCELL);
    if (nz < 0) return 0;
    vz_stat[2]++;
    c->tzgen++;
    for (int i = 0; i < nz; i++) c->tzmark[cells[i]] = c->tzgen;
    return 1;
}   // 調べた回数 (g2-test speed が表示)
static _Thread_local int tp_inside;   // 脅威の潜在力の補正を足している局面の中か

static _Thread_local int tpv_inside;  // 残り深さ 1 の局面の旗の補正を足している局面の中か

// 脅威の材料: 三を作れる点と四を作れる点の数 (三三・四三の点は 2)
static inline int threat_material(const Board *b, int c) {
    const int16_t *k = b->p4cnt[c];
    return k[P4_FLEX3] + k[P4_FLEX3_PLUS] + 2 * k[P4_FLEX3_2X] + k[P4_BLOCK4] + k[P4_BLOCK4_PLUS] + 2 * k[P4_BLOCK4_FLEX3];
}
long tvct_stat[3];  // 木の中の VCT: 呼んだ回数、勝ち、負けのノード
long leaf_stat[4];   // 葉 (評価を返す節点) の数、うち手番側に四の点がない (末端の VCF を呼ばない) 数
long mv_cnt[2][13][13]; int mv_stat_depth = -1;   // G2_MVSTAT=<残り深さ> で集計
__attribute__((constructor)) static void mv_stat_init(void) { const char *e = getenv("G2_MVSTAT"); if (e) mv_stat_depth = atoi(e); }
long mv_stat[2][13][13];   // 読んだ手の数 [相手の脅威を受ける節点か][自分の pat4][相手の pat4]
long bd_stat[6];    // 束ね読み: 試した回数、成功、捨てた手の数、束の石の数の合計
long sing_stat[3];  // singular: 確かめた回数、延長、multi-cut
long l3x_stat[4];   // 準備手: 節点、調べた手、VCT の脅威になった手、延長した手
// 準備手の印: 静かな手 (どちらの三・四の点でもない) のうち、材料の増えが l3x_min 以上で上位 l3x_top 手を打ち、
// 相手がパスしたら自分に VCT があるか (dfpn) を調べる。あれば tactical = 2 (枝刈り・LMR しない、延長の印) にして先に読む
static void prep_mark(Board *b, Move *list, int n, int me, int op) {
    int m0 = threat_material(b, me), o0 = threat_material(b, op);
    int idx[MAX_MOVES], gain[MAX_MOVES], k = 0;
    for (int i = 0; i < n; i++) {
        int q = list[i].pos;
        if (list[i].tactical || b->pat4[me][q] >= P4_FLEX3 || b->pat4[op][q] >= P4_FLEX3) continue;
        board_move(b, q);
        int g = threat_material(b, me) - m0 + o0 - threat_material(b, op);
        board_undo(b);
        if (g < sp.l3x_min) continue;
        int j = k++;
        while (j > 0 && gain[j - 1] < g) { gain[j] = gain[j - 1]; idx[j] = idx[j - 1]; j--; }
        gain[j] = g, idx[j] = i;
    }
    if (k == 0) return;
    l3x_stat[0]++;
    if (k > sp.l3x_top) k = sp.l3x_top;
    for (int t = 0; t < k; t++) {
        int i = idx[t];
        if (restricted(b, me) && board_is_forbidden(b, list[i].pos)) continue;
        DfpnResult r;
        board_move(b, list[i].pos);
        l3x_stat[1]++;
        int w = dfpn_vct(b, me, sp.l3x, 0, &r);
        board_undo(b);
        if (w) {
            l3x_stat[2]++;
            list[i].tactical = 2;
            list[i].score += sp.l3x_w;
        }
    }
}
// 静かな手 (どちらの三・四の点でもない) を、打った後の材料の増減 (自分の増え + 相手の減り) で並べ替える
static void qpot_order(Board *b, Move *list, int n, int me, int op) {
    int m0 = threat_material(b, me), o0 = threat_material(b, op);
    for (int i = 0; i < n; i++) {
        int q = list[i].pos;
        if (list[i].tactical || b->pat4[me][q] >= P4_FLEX3 || b->pat4[op][q] >= P4_FLEX3) continue;
        board_move(b, q);
        int g = threat_material(b, me) - m0 + o0 - threat_material(b, op);
        board_undo(b);
        if (g > 0) list[i].score += g * sp.qpot_w;
        if (g >= sp.qpot_tact) list[i].tactical = 1;
    }
}

// 静かな手の並べ方 (案 W、qfit): 打った後の「形ごとの空点の数」の増減の重み付きの和で並べる。重みは Rapfi が静かな局面で打った手
// 6168 局面に条件付きロジットで合わせた 20 個 (1/100 logit。自分: 活二..四三、相手: 同)。静的評価の当たり 29% → 38% (11/23 の分析と同じ材料)。
// 戦術的な手・三四の点は触らない。並べ替えるだけで、戦術的の印は付けない (p_qpot は付けて節点が増えた)
static const int16_t QFIT_ME[P4_COUNT] = {0, 11, 12, 37, 37, 76, 112, 156, 126, 181, 368, 0, 0};
static const int16_t QFIT_OP[P4_COUNT] = {0, -18, -31, -48, -65, -105, -158, -240, -139, -226, -743, 0, 0};
static void qfit_order(Board *b, Move *list, int n, int me, int op) {
    int f[MAX_MOVES], m = 0;
    long sv = 0, sf = 0;
    for (int i = 0; i < n; i++) {
        int q = list[i].pos;
        f[i] = 0;
        if (list[i].tactical || b->pat4[me][q] >= P4_FLEX3 || b->pat4[op][q] >= P4_FLEX3) continue;
        int16_t c0[2][P4_COUNT];
        memcpy(c0[0], b->p4cnt[me], sizeof c0[0]);
        memcpy(c0[1], b->p4cnt[op], sizeof c0[1]);
        board_move(b, q);
        int v = 0;
        for (int k = 1; k < P4_FLEX4; k++)
            v += QFIT_ME[k] * (b->p4cnt[me][k] - c0[0][k]) + QFIT_OP[k] * (b->p4cnt[op][k] - c0[1][k]);
        board_undo(b);
        f[i] = v * sp.qfit / 64;
        sv += list[i].value, sf += f[i], m++;
    }
    if (m < 2) return;
    int adj = (int)((sv - sf) / m);   // 静かな手の点の平均は変えない (戦術的な手との前後は今のまま)
    for (int i = 0; i < n; i++) {
        int q = list[i].pos;
        if (list[i].tactical || b->pat4[me][q] >= P4_FLEX3 || b->pat4[op][q] >= P4_FLEX3) continue;
        list[i].score += (f[i] + adj - list[i].value) * 16;
    }
}

// 案 W2: list[0..n) の戦術的でない手のうち、形の数の増減の重みの上位 sp.qkeep 手 (重みが qkeep_min 以上) に戦術的の印を付ける
static void qkeep_mark(Board *b, Move *list, int n, int me, int op) {
    int bi[8], bv[8], k = sp.qkeep < 8 ? sp.qkeep : 8, m = 0;
    for (int i = 0; i < n; i++) {
        if (list[i].tactical) continue;
        int q = list[i].pos;
        int16_t c0[2][P4_COUNT];
        memcpy(c0[0], b->p4cnt[me], sizeof c0[0]);
        memcpy(c0[1], b->p4cnt[op], sizeof c0[1]);
        board_move(b, q);
        int v = 0;
        for (int t = 1; t < P4_FLEX4; t++)
            v += QFIT_ME[t] * (b->p4cnt[me][t] - c0[0][t]) + QFIT_OP[t] * (b->p4cnt[op][t] - c0[1][t]);
        board_undo(b);
        if (v < sp.qkeep_min) continue;
        int j = m < k ? m++ : k;
        if (j == k && v <= bv[k - 1]) continue;
        if (j == k) j = k - 1;
        while (j > 0 && bv[j - 1] < v) { bv[j] = bv[j - 1]; bi[j] = bi[j - 1]; j--; }
        bv[j] = v, bi[j] = i;
    }
    for (int j = 0; j < m; j++) list[bi[j]].tactical = 1;
}

// 補正の履歴 (correction history): 事前の学習ではなく、その対局の探索の中で「深く読んだ値 − 静的評価」のずれを
// 脅威の数の組 (両方の色の Pattern4 ごとの空点の数を粗く丸めたもの) ごとに覚える。値は評価の 16 倍
static int16_t ch_tab[2][1 << 16];
long ch_stat[2];
long trap_stat[2];   // 罠を調べた回数、手を替えた回数
static inline unsigned ch_key(const Board *b, int me, int op) {
    const int16_t *m = b->p4cnt[me], *o = b->p4cnt[op];
    unsigned h = 0;
    for (int k = P4_FLEX2_2X; k <= P4_BLOCK4_FLEX3; k++) {
        h = h * 4 + (unsigned)(m[k] > 3 ? 3 : m[k]);
        h = h * 4 + (unsigned)(o[k] > 3 ? 3 : o[k]);
    }
    int a = m[P4_BLOCK3] / 3, d = o[P4_BLOCK3] / 3, e = m[P4_FLEX2] / 6, f = o[P4_FLEX2] / 6;
    h = h * 4 + (unsigned)(a > 3 ? 3 : a);
    h = h * 4 + (unsigned)(d > 3 ? 3 : d);
    h = h * 4 + (unsigned)(e > 3 ? 3 : e);
    h = h * 4 + (unsigned)(f > 3 ? 3 : f);
    h *= 2654435761u;
    return h >> 16;
}
// ---- 木の形の集計 (make tstat で -DG2_TSTAT を付けたビルドだけ。環境変数 G2_TSTAT = 書き出すファイル) ----
// bench の表なし Rapfi の集計 (RAPFI_TSTAT) と同じ形: 手数ごとに、葉の数、節点の種類 (0 = 相手の五の点、1 = 相手の達四の点、2 = 普通) ごとの
// 節点・置換表で切った数・手を読んだ数・cut の数・cut した手が何手目か (1、2〜3、4〜8、9〜)・読んだ手の種類 (自分の四・自分の三・受け・静か) ごとの数と子の木のノード数
#ifdef G2_TSTAT
typedef struct {
    long node[64][3], q[64], ttcut[64][3], exp[64][3], mv[64][3][4], sub[64][3][4], cut[64][3], cutn[64][3][4];
    char it[8192];
    int itlen;
} TStat;
static TStat g_ts;
#define TS(x) x
static inline int ts_p(int ply) { return ply < 63 ? ply : 63; }
static inline int ts_cls(int s, int o) { return s >= P4_BLOCK4 ? 0 : s >= P4_FLEX3 ? 1 : o >= P4_FLEX3 ? 2 : 3; }
static void ts_dump(long nodes, int depth, int move, int ms) {
    const char *path = getenv("G2_TSTAT");
    if (path) {
        FILE *f = fopen(path, "a");
        if (f) {
            fprintf(f, "{\"eng\":\"g2\",\"nodes\":%ld,\"depth\":%d,\"best\":[%d,%d],\"ms\":%d,\"v\":0,\"it\":[%s],\"ply\":[", nodes, depth,
                    move >= 0 ? pos_x(move) : -1, move >= 0 ? pos_y(move) : -1, ms, g_ts.it);
            for (int p = 0; p < 64; p++) {
                fprintf(f, "%s[%ld", p ? "," : "", g_ts.q[p]);
                for (int t = 0; t < 3; t++) {
                    fprintf(f, ",%ld,%ld,%ld,%ld", g_ts.node[p][t], g_ts.ttcut[p][t], g_ts.exp[p][t], g_ts.cut[p][t]);
                    for (int k = 0; k < 4; k++) fprintf(f, ",%ld", g_ts.cutn[p][t][k]);
                    for (int k = 0; k < 4; k++) fprintf(f, ",%ld,%ld", g_ts.mv[p][t][k], g_ts.sub[p][t][k]);
                }
                fprintf(f, "]");
            }
            fprintf(f, "]}\n");
            fclose(f);
        }
    }
    memset(&g_ts, 0, sizeof g_ts);
}
#else
#define TS(x)
#endif

static inline int leaf_eval(const Board *b) {
    int v = evaluate(b);
    if (!sp.ch) return v;
    int me = board_side(b);
    return v + ch_tab[me == BLACK ? 0 : 1][ch_key(b, me, opp_color(me))] * sp.ch / (64 * 16);
}

// 子が葉のときの pvs(c, alpha, beta, 0, ply, ..) の代わり (ev = 子の局面の評価)。ノード数・時間の確認・窓の詰みの距離の扱いは pvs と同じ
static inline int leaf_call(Ctx *c, int alpha, int beta, int ply, int ev) {
    c->pvlen[ply] = 0;
    c->nodes++;
    TS(g_ts.q[ts_p(ply)]++;)
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;
    if (alpha < -(SCORE_WIN - ply)) alpha = -(SCORE_WIN - ply);
    if (beta > SCORE_WIN - ply) beta = SCORE_WIN - ply;
    if (alpha >= beta) return alpha;
    return ev;
}

extern long ord_stat[6];
#ifdef G2_RDUMP
long rd_cut[6][4], rd_low[6], rd_mv[4][2], rd_cat2[4][4];   // 診断 (make rdump): 2 手以上の深さの beta 切りを [置換表の手あり*3 + 深さ 2-3/4-7/8+] に分けて: 数・1 手目・3 手目まで・何手目の和
#endif

static int ns_qs(Ctx *c, int alpha, int beta, int ply, int qd);
static inline int ns_leaf_novcf(const int16_t *p4);
static int pvs(Ctx *c, int alpha, int beta, int depth, int ply, int is_pv) {
    Board *b = c->b;
    // tpv == 2: 葉ではなく残り深さ 1 の局面で 1 回だけ VCF の旗 (tp.c) を調べ、補正の分だけ窓をずらして読み、値に足す
    if (sp.tpv == 2 && depth == 1 && !tpv_inside && alpha > -SCORE_WIN_MIN && beta < SCORE_WIN_MIN &&
        !b->p4cnt[BLACK][P4_FIVE] && !b->p4cnt[WHITE][P4_FIVE]) {
        // 静的な値に補正を足しても窓の外のままなら調べない (葉の版と同じ見切り、tpv_lazy = 0 で常に調べる)
        int stat = sp.tpv_lazy ? evaluate(b) : 0;
        int corr = sp.tpv_lazy && (stat - g_tpv_opp >= beta || stat + g_tpv_own <= alpha) ? 0 : tp_vcf_term(b);
        if (corr) {
            tpv_inside = 1;
            int v = pvs(c, alpha - corr, beta - corr, depth, ply, is_pv);
            tpv_inside = 0;
            return v > SCORE_WIN_MIN || v < -SCORE_WIN_MIN ? v : v + corr;
        }
    }
    // 脅威の潜在力 (tp.c): 根から sp.tp 手目の局面では、補正の分だけ窓をずらして読み、値に補正を足す
    if (sp.tp && ply == sp.tp && depth >= sp.tp_min_depth && !tp_inside && alpha > -SCORE_WIN_MIN && beta < SCORE_WIN_MIN &&
        !b->p4cnt[BLACK][P4_FIVE] && !b->p4cnt[WHITE][P4_FIVE]) {
        int corr = tp_correction(b);
        tp_inside = 1;
        int v = pvs(c, alpha - corr, beta - corr, depth, ply, is_pv);
        tp_inside = 0;
        return v > SCORE_WIN_MIN || v < -SCORE_WIN_MIN ? v : v + corr;
    }
    int me = board_side(b), op = opp_color(me);
    c->pvlen[ply] = 0;
    c->nodes++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;

    // 自分の五
    if (b->p4cnt[me][P4_FIVE]) return SCORE_WIN - ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= MAX_PLY - 2) return evaluate(b);

    // 詰みの距離による枝刈り
    if (alpha < -(SCORE_WIN - ply)) alpha = -(SCORE_WIN - ply);
    if (beta > SCORE_WIN - ply) beta = SCORE_WIN - ply;
    if (alpha >= beta) return alpha;

    // 相手の五の点: 止めるしかない (深さは減らさない)
    int opfive = b->p4cnt[op][P4_FIVE];
#ifdef G2_TSTAT
    const int ts_ply = ts_p(ply), ts_t = opfive ? 0 : has_flex4(b, op) ? 1 : 2;
    int ts_searched = 0;
    if (depth <= 0 && !opfive) g_ts.q[ts_ply]++;
    else g_ts.node[ts_ply][ts_t]++;
#endif
    if (opfive) {
        if (opfive >= 2) return -(SCORE_WIN - ply - 1);
        int q = find_unique_cell(b, op, P4_FIVE);
        if (!legal(b, me, q)) return -(SCORE_WIN - ply - 1);
        TS(g_ts.exp[ts_ply][0]++; g_ts.mv[ts_ply][0][ts_cls(b->pat4[me][q], b->pat4[op][q])]++; long ts_n0 = c->nodes;)
        board_move(b, q);
        if (ply + 1 < MAX_PLY) c->xhalf[ply + 1] = c->xhalf[ply];
        int v = -pvs(c, -beta, -alpha, depth, ply + 1, is_pv);
        board_undo(b);
        TS(g_ts.sub[ts_ply][0][ts_cls(b->pat4[me][q], b->pat4[op][q])] += c->nodes - ts_n0;)
        if (is_pv && !c->stop) {
            c->pv[ply][0] = q;
            memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
            c->pvlen[ply] = c->pvlen[ply + 1] + 1;
        }
        return v;
    }
    // 自分の達四: 勝ち
    if (has_flex4(b, me)) return SCORE_WIN - ply - 2;

    int op_threat = has_flex4(b, op);
    // 静止探索: 深さが尽きたら、相手の活三への防ぎ (脅威がある時) か自分の四だけを読む
    int qmode = depth <= 0, stand = -SCORE_INF;
    if (qmode) {
        // 末端の VCF: 評価の尺度を変えずに、手番側の四の連続による勝ちだけを見つける
        if (sp.leaf_vcf && depth == 0 &&
            b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] + b->p4cnt[me][P4_BLOCK4_FLEX3] > 0) {
            TssResult r;
            if (g_fvcf ? fvcf_solve(b, me, sp.leaf_vcf_depth, sp.leaf_vcf, &r) : tss_solve(b, me, TSS_VCF, sp.leaf_vcf_depth, sp.leaf_vcf, &r))
                return SCORE_WIN - ply - r.nline;
        }
        if (mv_stat_depth >= 0) {   // 集計は G2_MVSTAT の時だけ (全スレッドが同じ変数に書くと遅くなる)
            leaf_stat[0]++;
            if (b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] + b->p4cnt[me][P4_BLOCK4_FLEX3] == 0) leaf_stat[1]++;
        }
        // 四の静止探索 (案 AG、ns.inc の ns_qs)
        if (sp.qs4 && depth <= -sp.qdepth && b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] + b->p4cnt[me][P4_BLOCK4_FLEX3] > 0 &&
            !ns_leaf_novcf(b->p4cnt[me]))
            return ns_qs(c, alpha, beta, ply, sp.qs4);
        if (depth <= -sp.qdepth) return sp.tpv == 1 ? tp_leaf_eval(b, evaluate(b), alpha, beta) : leaf_eval(b);
        if (!op_threat) {
            stand = sp.tpv == 1 ? tp_leaf_eval(b, evaluate(b), alpha, beta) : leaf_eval(b);
            if (stand >= beta) return stand;
            if (stand > alpha) alpha = stand;
        }
    }

    // 置換表
    int ttmove = -1, tthit = 0;
    int excl = ply < MAX_PLY ? c->excl[ply] : -1;
    TTData e = {0};
    if (excl < 0 && tt_probe(b->hash, &e)) {
        ttmove = e.move;
        tthit = 1;
        if (!is_pv && e.depth >= depth) {
            int v = value_from_tt(e.value, ply);
            if (e.flag == TT_EXACT || (e.flag == TT_LOWER && v >= beta) || (e.flag == TT_UPPER && v <= alpha)) {
                TS(if (!qmode) g_ts.ttcut[ts_ply][ts_t]++;)
                return v;
            }
        }
    }

    // 静的評価による打ち切り (Rapfi 風、既定は無効): futility と razoring。手の数の枝刈りの「評価が良くなっているか」もここで決める
    int improving = 1;
    if (!qmode && (sp.mcp || sp.fut || sp.razor)) {
        int sev = evaluate(b);
        if (ply < MAX_PLY) c->seval[ply] = sev;
        improving = ply < 2 || sev > c->seval[ply - 2];
        if (!is_pv && !op_threat && beta < SCORE_WIN_MIN && alpha > -SCORE_WIN_MIN) {
            int m = depth - 1 - improving;
            if (sp.fut && depth <= sp.fut_depth && sev - sp.fut_margin * (m > 0 ? m : 0) >= beta) return sev;
            if (sp.razor && depth <= sp.razor_depth && sev + sp.razor_margin * depth < alpha) return pvs(c, alpha, alpha + 1, 0, ply, 0);
        }
    }

    // 勝勢の側の脅威探索 (ts.c): 評価が高く脅威の手がある局面で、脅威の手だけで勝てるかを短い予算で調べる
    if (sp.ts_tree && !qmode && !op_threat && depth >= sp.ts_tree_depth && (!sp.ts_tree_side || (ply & 1)) && (!sp.ts_tree_pv || is_pv) && tstree_gate &&
        b->p4cnt[me][P4_FLEX3] + b->p4cnt[me][P4_FLEX3_PLUS] + b->p4cnt[me][P4_FLEX3_2X] + b->p4cnt[me][P4_BLOCK4_FLEX3] +
        b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] > 0 && evaluate(b) >= sp.ts_tree_eval) {
        TsResult tr;
        // 同じ予算で勝てなかった局面は覚えておき、反復深化の次の回で呼び直さない
        uint64_t fk = b->hash ^ (uint64_t)sp.ts_tree * 0x9e3779b97f4a7c15ull ^ (uint64_t)sp.ts_tree_plies << 58;
        uint64_t *fe = &tsfail[fk & (TSFAIL_SIZE - 1)];
        int w = 0;
        tr.nodes = 0;
        if (sp.ts_tree_fail && *fe == fk) tstree_stat[11]++;
        else {
            tstree_stat[0]++;
            w = ts_probe(b, me, sp.ts_tree_plies, sp.ts_tree, &tr);
            if (!w && sp.ts_tree_fail) *fe = fk;
        }
        tstree_stat[1] += tr.nodes;
        tstree_stat[2 + (depth < 7 ? depth : 7)]++;
        if (w) {
            tstree_stat[10]++;
            int v = SCORE_WIN - ply - 2 * tr.depth - 1;
            // 証明した勝ちは置換表に下限として残す (反復深化の次の回で ts を呼び直さない)
            if (sp.ts_tree_tt) tt_store(b->hash, v, tr.move, 100, TT_LOWER, ply);
            return v;
        }
    }
    // 木の中の VCT (df-pn): 手番側に三・四の材料があれば、短い予算で自分の VCT を調べる。本探索は四で深さを使うので、
    // 四と三の混ざった勝ちは「静かな手 1〜2 手の後」に置くと届かない。同じ予算で勝てなかった局面は覚えて呼び直さない
    if (sp.tvct && !qmode && !op_threat && depth >= sp.tvct_depth && (sp.tvct_pv || !is_pv) && beta > -SCORE_WIN_MIN &&
        threat_material(b, me) >= sp.tvct_min) {
        uint64_t fk = b->hash ^ (uint64_t)sp.tvct * 0x9e3779b97f4a7c15ull ^ 0x5bd1e995u;
        uint64_t *fe = &tsfail[fk & (TSFAIL_SIZE - 1)];
        if (*fe != fk) {
            DfpnResult dr;
            tvct_stat[0]++;
            if (sp.tvct_mode == 1) {
                TssResult tr;
                dr.win = tss_solve(b, me, TSS_VCT, sp.tvct_plies, sp.tvct, &tr);
                dr.move = tr.move, dr.nodes = tr.nodes;
            } else dfpn_vct(b, me, sp.tvct, 0, &dr);
            if (dr.win && dr.move >= 0) {
                tvct_stat[1]++;
                int v = SCORE_WIN - ply - 12;
                tt_store(b->hash, v, dr.move, 100, TT_LOWER, ply);
                return v;
            }
            tvct_stat[2] += dr.nodes;
            *fe = fk;
        }
    }
    // 脅威圏: パスしたら相手に VCF があるなら、その手順を崩し得る点と自分の四だけを読む (他は同じ手順で負け)
    // 手番側の VCF (本探索の深さでは届かない長い四の連続)
    if (sp.own_vcf && !qmode && depth >= sp.own_vcf && tz_gate(b, me)) {
        TzZone z;
        if (tz_probe_att(b, me, sp.tz_nodes, &z)) return SCORE_WIN - ply - z.plies;
    }
    int tzon = 0, tzplies = 0, tzres = -1;   // tzres: -1 = 調べていない、0 = 相手に VCF なし、1/2 = あり
    int want_nmp = sp.nmp && !is_pv && !qmode && !op_threat && !b->passes && depth >= sp.nmp_depth &&
                   beta < SCORE_WIN_MIN && beta > -SCORE_WIN_MIN;
    if (!qmode && !op_threat && ((sp.tz && depth >= sp.tz_depth) || want_nmp)) {
        if (!tz_gate(b, op)) tzres = 0;
        else {
            TzZone z;
            tzres = tz_probe(b, sp.tz_nodes, &z);
            if (tzres == 1 && sp.tz && depth >= sp.tz_depth) {
                tzon = 1;
                tzplies = z.plies;
                c->tzgen++;
                for (int i = 0; i < z.n; i++) c->tzmark[z.cells[i]] = c->tzgen;
            }
        }
    }
    if (sp.b4f3 && !tzon && !qmode && !op_threat && depth >= sp.b4f3_depth && b->p4cnt[op][P4_BLOCK4_FLEX3] > 0) {
        b4f3_stat[0]++;
        if (b4f3_mark(c, b, op)) { tzon = 1; tzplies = 5; b4f3_stat[1]++; }
    }
    // null move: 五目並べは石が増えて損をしない (ツークツワンクがない) ので、パスしても beta 以上なら打ち切ってよい。
    // パスした後に相手の VCF で負ける局面 (読みの深さが足りず誤る典型) は脅威圏の判定で除く
    if (want_nmp) nmp_stat[0]++;
    if (want_nmp && tzres == 0) nmp_stat[1]++;
    if (want_nmp && tzres == 0 && evaluate(b) >= beta) {
        nmp_stat[2]++;
        int r = sp.nmp_r + depth / 6;
        board_pass(b);
        int v = -pvs(c, -beta, -beta + 1, depth - 1 - r, ply + 1, 0);
        board_pass(b);
        if (c->stop) return 0;
        if (v >= beta) { nmp_stat[3]++; return v >= SCORE_WIN_MIN ? beta : v; }
    }
    // ProbCut: 相手の脅威がない節点では、上位の数手を浅く (pc_red 手少なく) beta + pc_margin の窓で読み、
    // それを超えたら深く読んでも beta を超えるとみて切る (2 段まとめて浅く読む可変深度)
    if (sp.probcut && !is_pv && !qmode && !op_threat && !tzon && depth >= sp.pc_depth && beta > -SCORE_WIN_MIN &&
        beta + sp.pc_margin < SCORE_WIN_MIN) {
        int rb = beta + sp.pc_margin, tries = 0;
        Move pl[MAX_MOVES];
        int pn = gen_moves(c, pl, me, op, 0, ttmove, ply, 0, 0);
        for (int i = 0; i < pn && tries < sp.pc_moves; i++) {
            pick_move(pl, i, pn);
            int q = pl[i].pos;
            if (restricted(b, me) && board_is_forbidden(b, q)) continue;
            tries++;
            board_move(b, q);
            int v = -pvs(c, -rb, -rb + 1, depth - 1 - sp.pc_red, ply + 1, 0);
            board_undo(b);
            if (c->stop) return 0;
            if (v >= rb) return v;
        }
    }

    // 相手の活三を受ける節点: 自分に VCF があれば勝ち。なければ、受けにならない自分のただの四 (四三でなく、
    // 自分の石が相手の四の線に乗らない) は、相手が止めた後に同じ活三が残るだけなので読まない
    c->drop4 = 0;
    if (op_threat && !sp.def_own4 && depth <= sp.def_own4_depth) {
        if (b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] >= sp.def_vcf_min) {
            TssResult vr;
            if (fvcf_solve(b, me, sp.def_vcf_depth, sp.def_vcf_nodes, &vr)) return SCORE_WIN - ply - vr.nline;
        }
        c->drop4 = 1;
    }
    // 相手の VCT の圏 (relevance zone): パスしたら相手に VCT があるなら、その証明の圏の外の手 (反撃の形を作る手を除く) は
    // 同じ手順で負けるので読まない。手の並べ方に頼らない枝刈り
    int vzon = sp.vz && !qmode && !op_threat && !tzon && depth >= sp.vz_depth && (sp.vz_pv || !is_pv) &&
               alpha > -SCORE_WIN_MIN && vz_gate(b, op) && vz_mark(c, b, op, sp.vz_nodes);
    Move list[MAX_MOVES];
    // 先に浅く読んで最初の手を決める (置換表の手がないとき)
    if (sp.iid && !qmode && excl < 0 && ttmove < 0 && depth >= sp.iid && !op_threat) {
        pvs(c, alpha, beta, depth - 2 - depth / 4, ply, is_pv);
        if (c->stop) return 0;
        if (tt_probe(b->hash, &e)) ttmove = e.move, tthit = 1;
    }
    // singular 延長: 置換表の手だけが飛び抜けて良い (他の手は全部、置換表の点より sing_margin × 深さ / 8 以上悪い) なら 1 手延長する。
    // 三・四に限らず「この一手」の手順 (静かな手を含む) を深く読む
    int sing_ext = 0;
    if (sp.sing && !qmode && excl < 0 && ply > 0 && ply < MAX_PLY && tthit && ttmove >= 0 && depth >= sp.sing_depth &&
        e.flag != TT_UPPER && e.depth >= depth - 3) {
        int tv = value_from_tt(e.value, ply);
        if (tv > -SCORE_WIN_MIN && tv < SCORE_WIN_MIN) {
            int sb = tv - sp.sing_margin * depth / 8;
            sing_stat[0]++;
            c->excl[ply] = ttmove;
            int v = pvs(c, sb - 1, sb, (depth - 1) / 2, ply, 0);
            c->excl[ply] = -1;
            if (c->stop) return 0;
            if (v < sb) sing_ext = 1, sing_stat[1]++;
            else if (sp.sing_mc && !is_pv && sb >= beta) { sing_stat[2]++; return sb; }
        }
    }
    int n, i0 = 0, ttstage = 0, gmode = qmode && !op_threat, drop4 = c->drop4;
    if (sp.ttfirst && ttmove >= 0 && !tzon && !vzon && !sp.tpo && !sp.mcp && !(op_threat && sp.def_line) &&
        gen_ok(c, ttmove, me, op, op_threat, gmode)) {
        // 段階的な手の生成: 置換表の手だけを先に読み、切れなければ残りを生成する
        ttstage = 1;
        list[0].pos = ttmove;
        list[0].score = 1 << 28;
        list[0].value = 0;
        list[0].tactical = b->pat4[me][ttmove] >= sp.tact_own || b->pat4[op][ttmove] >= sp.tact_def;
        n = 1;
    } else
        n = gen_moves(c, list, me, op, op_threat, ttmove, ply, gmode, tzon);
    if (sp.qpot && !op_threat && !qmode && depth >= sp.qpot_depth) qpot_order(b, list, n, me, op);
    if (sp.qfit && !op_threat && !qmode && depth >= sp.qfit_depth) qfit_order(b, list, n, me, op);
    if (sp.l3x && !op_threat && !qmode && !tzon && depth >= sp.l3x_depth) prep_mark(b, list, n, me, op);
    c->drop4 = 0;
    if (vzon) {
        int m = 0;
        vz_stat[3] += n;
        for (int i = 0; i < n; i++)
            if (c->tzmark[list[i].pos] == c->tzgen || vz_keep_move(b, me, list[i].pos)) list[m++] = list[i];
        n = m;
        vz_stat[4] += n;
    }
    // 脅威の潜在力 (tp.c): 手番側の λ2 の脅威の点と、相手の λ2 の脅威の点 (先にふさぐ) を先に読む
    if (sp.tpo && !qmode && !op_threat && !tzon && depth >= sp.tpo_depth && tp_prepare(b) > 0)
        for (int i = 0; i < n; i++) {
            int m = tp_mark(list[i].pos);
            if (!m || list[i].pos == ttmove) continue;
            list[i].score += (m & 1 ? sp.tpo_own : 0) + (m & 2 ? sp.tpo_opp : 0);
            if (sp.tpo == 2) list[i].tactical = 1;
        }
    int best = stand, bestmove = -1, alpha0 = alpha, searched = 0;
    int rzon = sp.rz && !is_pv && !qmode && depth >= sp.rz_depth && !op_threat && !tzon;
    if (rzon) rz_reset(ply);
    // 葉の手前の戦術的な手の futility: 評価が alpha よりずっと低いなら、ただの三とその受けで alpha を超えることはまずない
    // (残り深さ 1、stand - alpha < -600 で三が alpha を超えたのは 0.4〜2%)。四・四三・三三は残す
    int tfon = sp.tfut && depth == 1 && !is_pv && !op_threat && !qmode && alpha > -SCORE_WIN_MIN && alpha < SCORE_WIN_MIN &&
               evaluate(b) + sp.tfut_margin <= alpha;

    int bd_fail = 0;
    int pmax = 0, pmax_n = -1;
    // 子が葉になる手を盤を変えずに評価してよいか (子の pvs が葉で評価以外のことをする設定では使わない)
    int leaf_ok = !sp.no_leaf_probe && !rzon && !sp.tp && !sp.leaf_vcf && mv_stat_depth < 0 && sp.qdepth == 0 && sp.tpv != 1 && !sp.ch &&
                  !(g_eval_params.bmv_me | g_eval_params.bmv_op);   // lmr_pol: 候補手の点の最大 (段階的な生成で n が増えたら取り直す)
    TS(if (!qmode) g_ts.exp[ts_ply][ts_t]++;)

moves_loop:
    for (int i = i0; i < n; i++) {
        pick_move(list, i, n);
        int q = list[i].pos, tactical = list[i].tactical || op_threat || tzon || (vzon && sp.vz_tact);
        if (q == excl) continue;
        // 全部の深さの手の数の枝刈り (Rapfi 風、既定は無効)。i + 1 = 何手目か (枝刈りした手も数える)
        if (sp.mcp && !qmode && searched > 0 && best > -SCORE_WIN_MIN && (sp.mcp_tact || !tactical) && (sp.mcp_pv || !is_pv) &&
            (i + 1) * (2 - improving) >= mcp_table[depth < 63 ? depth : 63])
            continue;
        if (searched > 0 && !is_pv && !tactical && best > -SCORE_WIN_MIN) {
            if (depth >= 1 && depth <= 4 && searched * 10000 >= LMP_COUNT[depth] * (ply & 1 ? sp.asym_opp : sp.asym_own) * sp.lmp_mul) {
                // ここから先の静かな手はすべて読まない (searched と best は減らない) ので、残りを戦術的な手だけに詰める
                // (残りの 60 手ほどを 1 手ずつ最大値で選び直す O(n^2) の無駄をなくす。読む手と順番は同じ)
                if (sp.qkeep && depth >= sp.qfit_depth) {
                    // 案 W2: 切る静かな手のうち、形の数の増減 (Rapfi に合わせた重み) が上位 qkeep 手だけは読む (戦術的な手として扱う)
                    qkeep_mark(b, list + i, n - i, me, op);
                    int w = i;
                    for (int j = i; j < n; j++)
                        if (list[j].tactical) list[w++] = list[j];
                    n = w;
                    i--;
                    continue;
                }
                int w = i + 1;
                for (int j = i + 1; j < n; j++)
                    if (list[j].tactical) list[w++] = list[j];
                n = w;
                continue;
            }
            if (list[i].value < sp.cand_min) continue;
        }
        if (tfon && searched > 0 && best > -SCORE_WIN_MIN) {
            int a = b->pat4[me][q];
            if (a < P4_BLOCK4 && a != P4_FLEX3_2X && (sp.tfut >= 2 || a >= P4_FLEX3 || !tactical)) continue;
        }
        if (sp.defer4 && !qmode && !is_pv && !op_threat && depth <= sp.defer4 && searched > 0 && best > -SCORE_WIN_MIN &&
            b->pat4[me][q] == P4_BLOCK4 && b->pat4[op][q] < sp.defer4_def) continue;
        if (restricted(b, me) && board_is_forbidden(b, q)) continue;
        int rzout = rzon && !tactical && searched >= sp.rz_after && rz_count(ply) > 0 && best > -SCORE_WIN_MIN &&
                    !rz_relevant(ply, q, sp.rz_rad, sp.rz_lines);
        if (rzout && sp.rz == 2) continue;

        // 束ね読み (null move の逆): 残りの静かな手を数個まとめて同時に置き、それでも alpha に届かなければ、
        // 1 手ずつでも届かない (石が増えて損をしない) ので、1 回の探索で全部捨てる。届いたらこの節点では bd_retry 回までで諦めて 1 手ずつ読む
        int bdm = !is_pv && !qmode && bd_fail < sp.bd_retry && alpha > -SCORE_WIN_MIN && ply + 1 < MAX_PLY
                      ? (op_threat ? (sp.bdd && !tzon && depth >= sp.bdd_depth && depth <= sp.bdd_maxd && searched >= sp.bdd_after ? 2 : 0)
                                   : (sp.bd && !tactical && depth >= sp.bd_depth && searched >= sp.bd_after ? 1 : 0)) : 0;
        if (bdm) {
            int m = 0, mmax = bdm == 2 ? sp.bdd : sp.bd, br = bdm == 2 ? sp.bdd_r : sp.bd_r;
            for (int j = i; j < n && m < mmax; j++) {
                if (j > i) pick_move(list, j, n);
                int r = list[j].pos;
                if (b->pat4[me][r] >= P4_FLEX3) break;
                if (bdm == 1 && (list[j].tactical || b->pat4[op][r] >= P4_FLEX3)) break;
                if (restricted(b, me) && board_is_forbidden(b, r)) break;
                board_move_color(b, r, me);
                m++;
            }
            if (m >= 2) {
                if (!(m & 1)) board_pass(b);
                c->xhalf[ply + 1] = 0;
                int v = -pvs(c, -alpha - 1, -alpha, depth - 1 - br, ply + 1, 0);
                if (!(m & 1)) board_pass(b);
                for (int k = 0; k < m; k++) board_undo(b);
                if (c->stop) return 0;
                bd_stat[bdm == 2 ? 4 : 0]++;
                bd_stat[3] += m;
                if (v <= alpha) {
                    bd_stat[bdm == 2 ? 5 : 1]++;
                    bd_stat[2] += m;
                    if (v > best) best = v;
                    searched += m;
                    i += m - 1;
                    continue;
                }
                bd_fail++;
            } else if (m == 1) board_undo(b);
        }
        int a4 = b->pat4[me][q], prep = list[i].tactical == 2;
        int v, nd = depth - 1;
#ifdef G2_TSTAT
        const int ts_c = ts_cls(a4, b->pat4[op][q]);
        const long ts_n0 = c->nodes;
        ts_searched++;
        if (!qmode) g_ts.mv[ts_ply][ts_t][ts_c]++;
#endif
        // 活三を作る手 (相手は受けるしかない) の延長
        long mv_nb = c->nodes; int mv_d = b->pat4[op][q];   // (石を置いた後も q の形は置く前のまま)
        int ext_ok = 2 * (ply + depth) < sp.ext_limit * c->root_depth;
        int carry = ply < MAX_PLY - 1 ? c->xhalf[ply] : 0;   // ext_three == 2: 半手分の延長の繰り越し
        if (sp.ext_three == 1 && !qmode && a4 >= P4_FLEX3 && a4 <= P4_FLEX3_2X && ext_ok) nd = depth;
        // ext_three == 2: 活三を作る手を半手だけ延長する (2 手で 1 手分。繰り越しを子に渡す)
        if (sp.ext_three == 2 && !qmode && a4 >= P4_FLEX3 && a4 <= P4_FLEX3_2X && ext_ok) {
            if (carry) carry = 0;
            else nd = depth, carry = 1;
        }
        if (ply + 1 < MAX_PLY) c->xhalf[ply + 1] = (uint8_t)carry;
        if (sp.ext_four == 1 && !qmode && a4 >= P4_BLOCK4 && a4 <= P4_BLOCK4_FLEX3 && ext_ok) nd = depth;
        // ext_four == 2: 四を半手だけ延長する (四 2 回で 1 手分。繰り越しは三の半手延長と共用)
        if (sp.ext_four == 2 && !qmode && a4 >= P4_BLOCK4 && a4 <= P4_BLOCK4_FLEX3 && ext_ok) {
            if (carry) nd = depth, carry = 0;
            else carry = 1;
            if (ply + 1 < MAX_PLY) c->xhalf[ply + 1] = (uint8_t)carry;
        }
        if (prep && sp.l3x_ext && ext_ok) nd = depth, l3x_stat[3]++;
        if (sing_ext && q == ttmove && ext_ok && nd < depth) nd = depth;
        if (tzon && sp.tz_ext && ext_ok) nd = depth;
        if (nd <= 0 && leaf_ok && a4 < P4_BLOCK4) {   // (四を作る手は子が受けるしかないので葉にならない)
            // 子が葉 (評価を返すだけ) になる手は、盤を変えずに打った後の集計だけを求めて評価する (子の pvs と同じ値・ノード数)。
            // 子に五・五の点・達四がある (葉にならない) ときは普通に読む
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            if (!ls.p4cnt[op][P4_FIVE] && !ls.p4cnt[me][P4_FIVE] && !ls.p4cnt[op][P4_FLEX4] && (!sp.qs4 || ns_leaf_novcf(ls.p4cnt[op])) &&
                b->nmoves + 1 < b->size * b->size && ply + 1 < MAX_PLY - 2) {
                int ev = evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
                if (searched == 0) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
                else {
                    v = -leaf_call(c, -alpha - 1, -alpha, ply + 1, ev);
                    if (v > alpha && v < beta) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
                }
                goto child_done;
            }
        }
        board_move(b, q);
        if (searched == 0) {
            v = -pvs(c, -beta, -alpha, nd, ply + 1, is_pv);
        } else {
            int r = 0;
            if (!qmode && depth >= 3 && searched >= sp.lmr_moves && !tactical) {
                if (sp.lmr_log && depth >= sp.lmr_log_min) {
                    r = lmr_table[depth < 63 ? depth : 63][searched < 63 ? searched : 63];
                    if (is_pv) r = r * sp.lmr_pv / 100;
                    if (r < 1) r = 1;
                } else {
                    r = 1 + (searched >= 10) + (depth >= 8 && searched >= 20);
                }
                if (sp.lmr_pol && sp.policy) {
                    // 手の並べ方の点が最大の手より lmr_pol (100 ≒ 1 logit) 低いごとに 1 手多く削る (Rapfi 風)
                    if (pmax_n != n) {
                        pmax = -(1 << 30);
                        for (int j = 0; j < n; j++)   // (段階的な生成で先に置いた置換表の手は点がないので除く)
                            if (list[j].score < (1 << 28) && list[j].value > pmax) pmax = list[j].value;
                        if (pmax == -(1 << 30)) pmax = list[i].value;
                        pmax_n = n;
                    }
                    int extra = (pmax - list[i].value) / sp.lmr_pol;
                    r += extra < sp.lmr_pol_max ? extra : sp.lmr_pol_max;
                }
                if (sp.asym_lmr && (ply & 1)) r -= sp.asym_lmr;   // 案 Z: 相手の節点では削りを減らす
                if (sp.asym_lmr < 0 && !(ply & 1)) r -= sp.asym_lmr;   // 負の値: 自分の節点で削りを増やす
                if (r < 0) r = 0;
                if (r > nd - 1) r = nd - 1 > 0 ? nd - 1 : 0;
            }
            if (sp.lmr_tact && tactical && !r && !qmode && depth >= 3 && !op_threat && !tzon && searched >= sp.lmr_tact &&
                a4 < P4_BLOCK4 && a4 != P4_FLEX3_2X && nd >= 2)
                r = 1;
            if (rzout) {
                r += sp.rz_red;
                if (r > nd - 1) r = nd - 1 > 0 ? nd - 1 : 0;
            }
            v = -pvs(c, -alpha - 1, -alpha, nd - r, ply + 1, 0);
            if (v > alpha && r) v = -pvs(c, -alpha - 1, -alpha, nd, ply + 1, 0);
            if (v > alpha && v < beta) v = -pvs(c, -beta, -alpha, nd, ply + 1, 1);
        }
        if (rzon && v <= alpha && !c->stop) {
            // 反証の読み筋: 置換表の最善手を rz_len 手たどる
            int k = 0;
            for (; k < sp.rz_len; k++) {
                TTData te;
                if (!tt_probe(b->hash, &te) || te.move < 0 || b->cell[te.move] != EMPTY) break;
                rz_add(ply, te.move);
                board_move(b, te.move);
            }
            while (k-- > 0) board_undo(b);
        }
        board_undo(b);
    child_done:
        TS(if (!qmode) g_ts.sub[ts_ply][ts_t][ts_c] += c->nodes - ts_n0;)
        if (c->stop) return 0;
        if (!qmode && depth == mv_stat_depth) mv_stat[op_threat != 0][a4][mv_d] += c->nodes - mv_nb, mv_cnt[op_threat != 0][a4][mv_d]++;
        searched++;

        if (v > best) {
            best = v;
            bestmove = q;
            if (v > alpha) {
                alpha = v;
                if (is_pv) {
                    c->pv[ply][0] = q;
                    memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
                    c->pvlen[ply] = c->pvlen[ply + 1] + 1;
                }
                if (v >= beta) {
                    TS(if (!qmode) { g_ts.cut[ts_ply][ts_t]++; g_ts.cutn[ts_ply][ts_t][ts_searched <= 1 ? 0 : ts_searched <= 3 ? 1 : ts_searched <= 8 ? 2 : 3]++; })
                    if (!is_pv && !qmode && depth >= 2) { ord_stat[0]++; ord_stat[1] += searched == 1; ord_stat[2] += searched <= 3; ord_stat[3] += searched; }
                    if (!list[i].tactical && ply < MAX_PLY && c->killer[ply][0] != q) {
                        c->killer[ply][1] = c->killer[ply][0];
                        c->killer[ply][0] = q;
                    }
                    if (sp.ph && !qmode) {
                        // パターン履歴: cut した手の形 (自分・相手) に加点、その前に読んで cut しなかった手の形に減点
                        int bonus = depth * depth * 16 < 1024 ? depth * depth * 16 : 1024;
                        ph_add(&c->ph[me][0][ph_class[board_pidx(b, me, q)]], bonus);
                        ph_add(&c->ph[me][1][ph_class[board_pidx(b, op, q)]], bonus);
                        if (sp.ph_malus)
                            for (int j = 0; j < i; j++) {
                                int r = list[j].pos;
                                if (b->cell[r] != EMPTY) continue;
                                ph_add(&c->ph[me][0][ph_class[board_pidx(b, me, r)]], -bonus);
                                ph_add(&c->ph[me][1][ph_class[board_pidx(b, op, r)]], -bonus);
                            }
                    }
                    int *h = &c->history[me][q];
                    *h += depth * depth * 32;
                    if (*h > (1 << 20)) {
                        for (int cc = 1; cc <= 2; cc++)
                            for (int p = 0; p < NCELL; p++) c->history[cc][p] /= 2;
                    }
                    break;
                }
            }
        }
    }

    if (ttstage == 1 && best < beta) {
        // 置換表の手で切れなかった: 残りを生成する (置換表の手を先頭に置いて、その次から読む)
        ttstage = 2;
        c->drop4 = drop4;
        n = gen_moves(c, list, me, op, op_threat, ttmove, ply, gmode, tzon);
        if (sp.qpot && !op_threat && !qmode && depth >= sp.qpot_depth) qpot_order(b, list, n, me, op);
        if (sp.qfit && !op_threat && !qmode && depth >= sp.qfit_depth) qfit_order(b, list, n, me, op);
        if (sp.l3x && !op_threat && !qmode && !tzon && depth >= sp.l3x_depth) prep_mark(b, list, n, me, op);
        c->drop4 = 0;
        i0 = 0;
        for (int k = 0; k < n; k++)
            if (list[k].pos == ttmove) {
                Move t = list[0];
                list[0] = list[k];
                list[k] = t;
                i0 = 1;
                break;
            }
        goto moves_loop;
    }
    if (excl >= 0) return searched == 0 ? alpha0 : best;
    if (!is_pv && !qmode && depth >= 2 && best < beta) ord_stat[4]++;   // singular の確かめ: 置換表には書かない
    if (searched == 0) {
        // 打てる手がない: 相手の活三を止められない (負け)、または全部禁じ手 / 静止探索で四がない
        if (op_threat) best = -(SCORE_WIN - ply - 3);
        else if (tzon) best = -(SCORE_WIN - ply - tzplies);
        else if (vzon) best = -(SCORE_WIN - ply - 30);
        else if (qmode) best = stand;
        else best = evaluate(b);
    }

    int flag = best >= beta ? TT_LOWER : (best > alpha0 ? TT_EXACT : TT_UPPER);
    tt_store(b->hash, best, bestmove, depth, flag, ply);
    if (sp.ch && !qmode && depth >= sp.ch_depth && searched > 0 && !op_threat && best > -SCORE_WIN_MIN && best < SCORE_WIN_MIN) {
        int st = evaluate(b);
        if (flag == TT_EXACT || (flag == TT_LOWER && best > st) || (flag == TT_UPPER && best < st)) {
            int d = best - st, w = depth < 8 ? depth : 8;
            if (d > 1000) d = 1000;
            if (d < -1000) d = -1000;
            int16_t *e = &ch_tab[me == BLACK ? 0 : 1][ch_key(b, me, op)];
            *e = (int16_t)(*e + (d * 16 - *e) * w / 256);
            ch_stat[0]++;
        }
    }
    return best;
}

#include "ns.inc"
#include "rs.inc"
#include "rc.inc"
#include "cs.inc"   // 新しい探索の芯 cs (p_cs = 1、既定 0。docs/CORE_SPEC.md)
static int jb_best[MAX_PLY], jb_n;   // 案 JB: 主スレッドの反復ごとの最善手 (root_duel の候補)
#define RS_NODE (sp.rc ? rc_pvs : rs_pvs)   // 根の下の探索: rc (芯を作り直した探索、p_rc) か rs

// ---------------------------------------------------------------- ルート

typedef struct {
    int pos;
    int score;      // 前の反復の点 (並べ替え用)
} RootMove;

#define ASPIRATION 60

static void log_info(const Ctx *c, int depth, int score, const int *pv, int pvlen, int verbose) {
    if (!verbose) return;
    double ms = now_ms() - c->t0;
    fprintf(stderr, "depth %2d sel %2d score %6d nodes %9ld nps %8.0f time %6.0f pv", depth, c->seldepth, score, c->nodes,
            ms > 0 ? c->nodes / ms * 1000 : 0, ms);
    for (int i = 0; i < pvlen && i < 12; i++) fprintf(stderr, " %d,%d", pos_x(pv[i]), pos_y(pv[i]));
    tt_stat = 1;
    fprintf(stderr, " | tt fill %.1f%% stores %ld evict %ld\n", tt_fill(), tt_nst, tt_nev);
}

// Lazy SMP: 補助スレッドも同じ反復深化を (深さを少しずらして) 回し、置換表を通じて主スレッドを助ける
static const int SKIP_SIZE[20] = {1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
static const int SKIP_PHASE[20] = {0, 1, 0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 6, 7};

static void ctx_reset(Ctx *c, Board *b, int id, double t0) {
    c->b = b;
    c->id = id;
    c->nodes = 0;
    c->max_nodes = 0;
    c->stop = 0;
    c->dgated = 0;
    c->own_unknown = 0;
    c->t0 = t0;
    c->hard_ms = 1 << 30;
    c->seldepth = 0;
    c->root_depth = 0;
    memset(c->killer, 0, sizeof c->killer);
    memset(c->rk, 0, sizeof c->rk);
    for (int i = 0; i <= MAX_PLY; i++) c->excl[i] = -1;
    memset(c->pvlen, 0, sizeof c->pvlen);
    // history は前の手の情報を少し残す
    for (int cc = 1; cc <= 2; cc++)
        for (int p = 0; p < NCELL; p++) c->history[cc][p] /= 4;
    rs_age(id);
    rs_sv_age(id);
}

// 反復深化 (ルートの候補 root[0..nr) を調べ、結果を res に入れる)
// 案 IT (16.81): 根の上位 2 手の正確な値を反復ごとに残し (rx_v/rx_d = 最新、rx_v2/rx_d2 = 1 つ前)、2 反復の平均で手を選び直す
long g_rx_stat;   // 案 IT で手を選び直した回数
static int rx_v[NCELL], rx_d[NCELL], rx_v2[NCELL], rx_d2[NCELL];
static void rx_put(int p, int v, int d) {
    if (rx_d[p] != d) rx_v2[p] = rx_v[p], rx_d2[p] = rx_d[p];
    rx_v[p] = v, rx_d[p] = d;
}
static void iterate(Ctx *c, RootMove *root, int nr, const SearchLimits *lim, SearchResult *res) {
    double jd_t0 = now_ms() - c->t0;   // 案 JD: 本の反復を始めた時刻 (根の詰め探索の後)
    Board *b = c->b;
    int max_depth = lim->max_depth > 0 ? lim->max_depth : MAX_PLY - 10;
    int prev_score = 0, prev_best = -1, unstable = 0;
    double dur[MAX_PLY + 1] = {0};   // 反復ごとの時間 (根の決闘の見込み)
    int ov_move = -1, ov_score = 0, ov_depth = -1, mpv_pos = -1;   // 案 IT
    if (c->id == 0) jb_n = 0;
    if (sp.rs_mpv && c->id == 0) memset(rx_d, 0, sizeof rx_d), memset(rx_d2, 0, sizeof rx_d2);
    for (int depth = 1; depth <= max_depth; depth++) {
        if (c->id > 0 && sp.smp_skip) {
            // 補助スレッドはスレッドごとに一部の深さを飛ばす (同じ深さを全員で読まないように)
            int k = (c->id - 1) % 20;
            if ((depth + SKIP_PHASE[k]) / SKIP_SIZE[k] % 2) continue;
        }
        c->root_depth = depth;
        c->cutcnt[1] = c->cutcnt[2] = 0;   // 案 IH: 根は rs_pvs を通らないので反復ごとに 0 に戻す
        c->seval[0] = evaluate(b);   // 組み直した探索 (rs) の「評価が良くなっているか」用
        double it0 = now_ms();
        // 本探索の中の ts を、根の手番側が前の反復で -ts_tree_root 以下 (相手が押している) のときだけ使う
        tstree_gate = !sp.ts_tree_root || (depth > 1 && prev_score <= -sp.ts_tree_root);
        // 案 HY (16.62): 先に rs_py 段深い細い読み (HA の手数の枝刈り) をして、その最善手を根の先頭に置く。
        // 細い読みの置換表の記録は rs_pyp/4 段浅く数え、HN の順位も残さない (本の読みが細い読みの値で切られないように)
        if (sp.rs && sp.rs_py && c->id == 0 && depth >= sp.rs_pyd && nr > 1) {
            int sv = sp.rs_mcpf; sp.rs_mcpf = sp.rs_pym; rs_pilot_pen = sp.rs_pyp;
            RS_NODE(c, -SCORE_INF, SCORE_INF, (depth + sp.rs_py) * RSU, 0, 1, 0);
            sp.rs_mcpf = sv; rs_pilot_pen = 0;
            if (!c->stop && c->pvlen[0] > 0) {
                int pm = c->pv[0][0];
                for (int i = 1; i < nr; i++) if (root[i].pos == pm) { RootMove t = root[i]; memmove(&root[1], &root[0], sizeof(RootMove) * i); root[0] = t; break; }
            }
            if (c->stop) break;
        }
        // aspiration window: 前の反復の点の周りの狭い窓で調べ、外れたら広げてやり直す
        int lo = -SCORE_INF, hi = SCORE_INF, best, bestmove, searched;
        int aw_d = sp.rs_aw ? sp.rs_aw : ASPIRATION;   // 案 IP: 窓の半分の幅
        int bestpv[MAX_PLY], bestpvlen;
        if (depth >= 4 && prev_score > -SCORE_WIN_MIN && prev_score < SCORE_WIN_MIN) {
            lo = prev_score - aw_d;
            hi = prev_score + aw_d;
        }
        for (;;) {
            int alpha = lo, beta = hi;
            best = -SCORE_INF, bestmove = -1, searched = 0, bestpvlen = 0;
#ifdef G2_RDUMP
            { extern void rs_sh_newpass(int, long); if (c->id == 0) rs_sh_newpass(depth, c->nodes); }
#endif
            for (int i = 0; i < nr; i++) {
                int p = root[i].pos;
                int p4own = b->pat4[board_side(b)][p];
                int v;
                if (sp.smp_solver && g_lost[p] && nr > 1) {
                    // 詰み専用スレッドが負けと証明した手は読まない
                    v = -SCORE_WIN + 40;
                    searched++;
                    root[i].score = v;
                    if (v > best) best = v, bestmove = p, bestpvlen = 0;
                    continue;
                }
                c->mvty[0] = p4own >= P4_BLOCK4 ? 3 : p4own >= P4_FLEX3 ? 2 : b->pat4[opp_color(board_side(b))][p] >= P4_FLEX3 ? 1 : 0;
#ifdef G2_RDUMP
                long rd_n0 = c->nodes; int rd_a = alpha;
#endif
                board_move(b, p);
#ifdef G2_TRACE
                tr_on[1] = tr_len > 0 && p == tr_path[0] && c->id == 0;
                if (tr_on[1]) fprintf(stderr, "RT it %d i %d searched %d a %d b %d\n", depth, i, searched, alpha, beta);
#endif
                if (sp.rs) {
                    c->ralpha = alpha;   // 案 ME
                    // 案 IW (16.84): 根の四は rs_r4x/4 段深く読む (四と止めで 2 手使う分、四の後ろが浅くなり四が不利に見えるのを補う)
                    int rdep = (depth - 1) * RSU + (sp.rs_r4x && p4own >= P4_BLOCK4 ? sp.rs_r4x : 0);
                    // 組み直した探索 (rs.inc): 深さは RSU 単位。根の 3 手目以降は rs_root で削れる
                    if (searched == 0) {
                        v = -RS_NODE(c, -beta, -alpha, rdep, 1, 1, 0);
                        if (sp.rs_mpv && c->id == 0 && !c->stop && v > alpha && v < beta) rx_put(p, v, depth);
                    } else if (sp.rs_mpv && c->id == 0 && searched == 1 && depth >= 4 && alpha > -SCORE_WIN_MIN && alpha < SCORE_WIN_MIN) {
                        // 案 IT: 2 番目の手は alpha − rs_mpvw までの窓で PV として読み、正確な値を得る
                        int wl = alpha - sp.rs_mpvw;
                        v = -RS_NODE(c, -beta, -wl, rdep, 1, 1, 0);
                        mpv_pos = p;
                        if (!c->stop && v > wl && v < beta) rx_put(p, v, depth);
                    } else {
                        int rr = 0;
                        if (sp.rs_root && searched >= 2 && depth >= 3 && p4own < P4_BLOCK4) {
                            if (!rs_lmr_ok) rs_lmr_init();
                            rr = (int)(rs_lmr_tab[depth < 63 ? depth : 63][searched < 63 ? searched + 1 : 63] * sp.rs_root * RSU / 200);
                            if (rr > (depth - 2) * RSU) rr = (depth - 2) * RSU;
                        }
                        v = rr ? -RS_NODE(c, -alpha - 1, -alpha, rdep - rr, 1, 0, 1) : alpha + 1;
                        // 案 IZ (16.85): 根の IB。根で削った手 (rs_root) が alpha を rs_xdm 点以上超えたら、読み直しを 1 段深くする (PV の読み直しも同じ深さ)。
                        // IB は rs_pvs の中だけで、根の手は削らない (既定) ので働いていなかった。根の削り (IE、+22.5/939) と組にして、意外に良かった根の手だけを深く確かめる
                        int rd2 = rdep;
                        if (sp.rs_rxd && rr && v > alpha && v < SCORE_WIN_MIN && alpha > -SCORE_WIN_MIN && v > alpha + sp.rs_xdm) rd2 += RSU, rs_stat[12]++;
                        if (v > alpha && !c->stop) v = -RS_NODE(c, -alpha - 1, -alpha, rd2, 1, 0, 1);
                        if (v > alpha && v < beta && !c->stop) {
                            int a0 = alpha;
                            v = -RS_NODE(c, -beta, -alpha, rd2, 1, 1, 0);
                            if (sp.rs_mpv && c->id == 0 && !c->stop && v > a0 && v < beta) rx_put(p, v, depth);   // 案 IT
                        }
                    }
                } else if (sp.ns) {
                    // 新しい探索 (ns.inc): 深さは NSU 単位
                    if (searched == 0) v = -ns_pvs(c, -beta, -alpha, (depth - 1) * NSU, 1, 1, 0);
                    else {
                        // 案 AH-3: 根の 3 手目以降も手ごとに削る (ns_root % の強さ)。alpha を超えたら削らずに読み直す
                        int rr = 0;
                        if (sp.ns_root && searched >= 2 && depth >= 3) {
                            if (ns_lmr_k != sp.ns_lk) ns_lmr_init();
                            rr = ns_lmr[depth < 63 ? depth : 63][searched < 63 ? searched : 63] * sp.ns_root / 100;
                            if (p4own >= P4_BLOCK4) rr = 0;   // 四は削らない
                            if (rr > (depth - 2) * NSU) rr = (depth - 2) * NSU;
                        }
                        v = rr ? -ns_pvs(c, -alpha - 1, -alpha, (depth - 1) * NSU - rr, 1, 0, 1) : alpha + 1;
                        if (v > alpha && !c->stop) v = -ns_pvs(c, -alpha - 1, -alpha, (depth - 1) * NSU, 1, 0, 1);
                        if (v > alpha && v < beta && !c->stop) v = -ns_pvs(c, -beta, -alpha, (depth - 1) * NSU, 1, 1, 0);
                    }
                } else if (searched == 0) {
                    v = -pvs(c, -beta, -alpha, depth - 1, 1, 1);
                } else {
                    v = -pvs(c, -alpha - 1, -alpha, depth - 1, 1, 0);
                    if (v > alpha && v < beta && !c->stop) v = -pvs(c, -beta, -alpha, depth - 1, 1, 1);
                }
                board_undo(b);
#ifdef G2_TRACE
                if (tr_len > 0 && p == tr_path[0] && c->id == 0) fprintf(stderr, "RV it %d v %d a %d\n", depth, v, alpha), tr_on[1] = 0;
#endif
#ifdef G2_RDUMP
                // 根の手ごとの読み (make rdump。主スレッドだけ): 深さ 何番目 手 値 ノード数 alpha を超えたか
                if (c->id == 0) fprintf(stderr, "RD %d %d %d,%d %d %ld %d%s\n", depth, searched + 1, pos_x(p), pos_y(p), v, c->nodes - rd_n0, v > rd_a || searched == 0, c->stop ? " stop" : "");
#endif
                if (c->stop) break;
                searched++;
                root[i].score = v;
                if (v > best) {
                    best = v;
                    bestmove = p;
                    if (v > alpha) alpha = v;
                    bestpv[0] = p;
                    memcpy(&bestpv[1], c->pv[1], sizeof(int) * c->pvlen[1]);
                    bestpvlen = c->pvlen[1] + 1;
                    if (v > lo || searched == 1) {
                        // 反復の途中で打ち切られても、全幅で調べてより良かった手は使える
                        if (c->id == 0) g_cur_best = p;
                        res->move = p;
                        res->score = v;
                        res->pvlen = bestpvlen;
                        memcpy(res->pv, bestpv, sizeof(int) * bestpvlen);
                    }
                    if (v >= beta) break;
                } else {
                    root[i].score = -SCORE_INF - i;   // null window で落ちた手は順位だけ
                }
            }
            if (c->stop) break;
            // 案 IP (16.77): 窓から外れたら、いきなり全幅にせず窓を倍々に広げる (rs_aw 点から。外れた側だけ広げ、下に外れたら上端を真ん中へ寄せる)。
            // 深い反復ほど全幅の読み直しは高くつくので、読み直しの無駄を減らす (IB と同じ「読み直しの無駄を減らす」側)
            if (sp.rs_aw && best > -SCORE_WIN_MIN && best < SCORE_WIN_MIN) {
                if (best <= lo && lo > -SCORE_INF) { aw_d *= 2; hi = (lo + hi) / 2; lo = aw_d > sp.rs_awm ? -SCORE_INF : best - aw_d; continue; }
                if (best >= hi && hi < SCORE_INF) { aw_d *= 2; hi = aw_d > sp.rs_awm ? SCORE_INF : best + aw_d; continue; }
                break;
            }
            if (best <= lo && lo > -SCORE_INF) { lo = -SCORE_INF; continue; }
            if (best >= hi && hi < SCORE_INF) { hi = SCORE_INF; continue; }
            break;
        }
        if (c->stop && searched > 0 && best < -SCORE_WIN_MIN && searched < nr) {
            // 打ち切り時に、調べ終えた手が全部負けと分かっただけなら、まだ調べていない次の候補を打つ
            res->move = root[searched].pos;
            res->score = prev_score;
        }
        if (c->stop && searched == 0) break;
        if (!c->stop) {
            unstable = depth > 1 && bestmove != prev_best;
            if (c->id == 0 && depth < MAX_PLY) jb_best[depth] = bestmove, jb_n = depth + 1;   // 案 JB: 反復ごとの最善手
            int it_alt = unstable ? prev_best : mpv_pos;   // 案 IT: 最善手が替わったら前の最善手、替わらなければ 2 番目の手と比べる
            prev_best = bestmove;
            res->depth = depth;
            prev_score = best;
            // 案 IT: 最善手と 2 番目の手の両方に、この反復と 1 つ前の反復の正確な値があれば、2 反復の平均の高いほうを打つ手にする (偶奇の揺れをならす)
            ov_depth = -1;
            if (sp.rs_mpv && c->id == 0 && it_alt >= 0 && it_alt != bestmove && bestmove >= 0 && best > -SCORE_WIN_MIN && best < SCORE_WIN_MIN) {
                int b0 = bestmove, m0 = it_alt;
                if (rx_d[b0] == depth && rx_d2[b0] == depth - 1 && rx_d[m0] == depth && rx_d2[m0] == depth - 1 &&
                    rx_v[m0] + rx_v2[m0] > rx_v[b0] + rx_v2[b0] + 2 * sp.rs_mpvm) {
                    res->move = m0, res->score = rx_v[m0];
                    ov_move = m0, ov_score = rx_v[m0], ov_depth = depth;
                    g_rx_stat++;
                }
            }
            mpv_pos = -1;
            if (c->id == 0) log_info(c, depth, best, bestpv, bestpvlen, lim->verbose);
#ifdef G2_TSTAT
            if (c->id == 0 && g_ts.itlen < 8000)
                g_ts.itlen += snprintf(g_ts.it + g_ts.itlen, sizeof g_ts.it - g_ts.itlen, "%s[%d,%ld,%d,%d,%d,%d]", g_ts.itlen ? "," : "", depth, c->nodes,
                                       pos_x(bestmove), pos_y(bestmove), best, (int)(now_ms() - c->t0));
#endif
            // 補助スレッドが勝ちを読み切ったら全員止める (その手を主スレッドが使う)
            if (sp.smp_pick && c->id > 0 && best > SCORE_WIN_MIN) __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
        }
        // 次の反復のために並べ替え (最善手を先頭、他は点の順。安定ソート)
        for (int i = 1; i < nr; i++) {
            RootMove m = root[i];
            int j = i - 1;
            while (j >= 0 && root[j].score < m.score) { root[j + 1] = root[j]; j--; }
            root[j + 1] = m;
        }
        if (c->stop) break;
        if (best > SCORE_WIN_MIN || best < -SCORE_WIN_MIN) {
            // 詰みが見えた: 少し深く確かめたら終わる
            if (depth >= 2 + (SCORE_WIN - (best > 0 ? best : -best))) break;
        }
        // 劣勢 (点が -dgate 以下) なら、上限の dgate_soft % を過ぎたら次の反復を始めず、残りを選んだ手の確かめに使う
        c->dgated = sp.dgate && c->id == 0 && lim->hard_ms > 0 && best <= -sp.dgate && best > -SCORE_WIN_MIN;
        if (sp.dgate_own && c->id == 0 && lim->hard_ms > 0 && c->own_unknown && best >= sp.dgate_own && best < SCORE_WIN_MIN) c->dgated = 2;
        if (depth < sp.dgate_depth) c->dgated = 0;
        if (c->dgated && now_ms() - c->t0 >= (double)lim->hard_ms * sp.dgate_soft / 100) break;
        if (lim->soft_ms > 0 && now_ms() - c->t0 >= (double)lim->soft_ms * (unstable ? sp.unstable_pct : 100) / 100) break;
        // 案 JD: 最後の rb_c 反復のどれかで最善手が替わった (迷っている) なら、詰め探索の後の残り時間の rb_s % を過ぎたところで本の反復を止め、JC に回す
        if (sp.rb && sp.rb_c && c->id == 0 && lim->hard_ms > 0 && lim->soft_ms > 0 && depth >= 4) {
            int ch = 0;
            for (int d = jb_n - 1; d >= 2 && d >= jb_n - sp.rb_c; d--) ch |= jb_best[d] != jb_best[d - 1];
            if (ch && now_ms() - c->t0 >= jd_t0 + (lim->hard_ms - jd_t0) * sp.rb_s / 100) break;
        }
        // 根の決闘: 次の反復 (前の反復の duel_pred/10 倍と見込む) が上限までに終わらないなら、ここで止めて上位の手だけを読み直す
        if (sp.duel && sp.duel_pred > 0 && c->id == 0 && lim->hard_ms > 0 && depth >= 4) {
            double t = now_ms(), next;
            dur[depth] = t - it0;
            if (sp.duel == 2 && depth >= 3 && dur[depth - 2] > 0.5) {
                // 次の反復の時間を、直前 2 段の伸び (偶奇で揺れるので 2 段分の比の平方根) から見込む
                double x = dur[depth] / dur[depth - 2], r = x > 1 ? x : 1;
                for (int k = 0; k < 8; k++) r = 0.5 * (r + x / r);   // 平方根 (libm を使わない)
                if (r < 1.3) r = 1.3;
                next = dur[depth] * r * sp.duel_pred / 10;
            } else
                next = dur[depth] * sp.duel_pred / 10;
            if (t + next > c->t0 + c->hard_ms) break;
        }
    }
    // 案 IT: 最後に終わった反復で手を選び直していて、途中の反復がその反復の最善手のままなら、選び直した手に戻す
    if (ov_depth >= 0 && ov_depth == res->depth && res->move == prev_best) res->move = ov_move, res->score = ov_score;
}

// ---------------------------------------------------------------- 最良優先の木 (best-first minimax)
// αβ の反復深化は時間を 10 倍にしても 1.5 段しか深くならない (分岐の大半が三・四の応酬)。そこで木を明示的に持ち、
// ルートから「今いちばん良い筋」をたどって葉を 1 つ広げる、を繰り返す。葉の点は浅い αβ (深さ bfm_d) で付け、
// 親へは最大 (negamax) で戻す。時間はいちばん良い筋とその対案だけに使われ、主な筋は αβ よりずっと深くなる。
// 点はすべて同じ深さの偶奇 (木の深さ + 探索の深さ) で付ける (手番の加点のぶれを避ける)。
typedef struct {
    int move;       // この節点に来る手
    int val;        // この節点の手番側から見た点
    int first, n;   // 子 (bf_nodes の添字)。first < 0 = まだ広げていない (-2 = 広げられない)
} BfNode;
#define BF_MAX 16384
static BfNode bf_nodes[BF_MAX];
static int bf_cnt;
long bf_stat[4];   // 広げた回数、木の最大の深さ、最後の主な筋の長さ、αβ と違う手を選んだ回数

// 節点 ni (盤はその局面) を広げる。cand/ncand が与えられたらその手 (ルート) を、なければ生成した上位 bfm_k 手を子にする
static int bf_expand(Ctx *c, int ni, int t, const RootMove *cand, int ncand) {
    Board *b = c->b;
    int me = board_side(b), op = opp_color(me);
    int mv[MAX_MOVES], n = 0;
    if (cand) {
        for (int i = 0; i < ncand; i++) mv[n++] = cand[i].pos;
    } else {
        if (b->p4cnt[me][P4_FIVE] || b->nmoves >= b->size * b->size) { bf_nodes[ni].first = -2; return 1; }
        Move list[MAX_MOVES];
        TTData e;
        int op_threat = has_flex4(b, op);
        int opfive = b->p4cnt[op][P4_FIVE];
        if (opfive) {
            int q = find_cell(b, op, P4_FIVE);
            if (legal(b, me, q)) mv[n++] = q;
        } else {
            int tm = tt_probe(b->hash, &e) ? e.move : -1;
            c->drop4 = 0;
            int m = gen_moves(c, list, me, op, op_threat, tm, t < MAX_PLY ? t : MAX_PLY - 1, 0, 0);
            sort_moves(list, m);
            for (int i = 0; i < m && n < sp.bfm_k; i++)
                if (legal(b, me, list[i].pos)) mv[n++] = list[i].pos;
        }
    }
    if (n == 0 || bf_cnt + n > BF_MAX) { bf_nodes[ni].first = -2; return 1; }
    int first = bf_cnt, best = -SCORE_INF;
    int d = sp.bfm_d + ((t + 1) & 1);   // 子は木の深さ t + 1。t + 1 + d の偶奇をそろえる
    for (int i = 0; i < n; i++) {
        int alpha = best > -SCORE_INF ? best - sp.bfm_margin : -SCORE_INF;
        board_move(b, mv[i]);
        c->root_depth = t + 1 + d;
        int v = -pvs(c, -SCORE_INF, -alpha, d, t + 1 < MAX_PLY - 12 ? t + 1 : MAX_PLY - 12, 1);
        board_undo(b);
        if (c->stop) return 0;
        bf_nodes[first + i] = (BfNode){mv[i], -v, -1, 0};
        if (v > best) best = v;
    }
    bf_cnt += n;
    bf_nodes[ni].first = first;
    bf_nodes[ni].n = n;
    bf_nodes[ni].val = best;
    return 1;
}

static int bf_best_child(int ni) {
    const BfNode *nd = &bf_nodes[ni];
    int bj = nd->first;
    for (int j = nd->first + 1; j < nd->first + nd->n; j++)
        if (-bf_nodes[j].val > -bf_nodes[bj].val) bj = j;
    return bj;
}

static void bf_search(Ctx *c, RootMove *root, int nr, const SearchLimits *lim, SearchResult *res) {
    Board *b = c->b;
    double t_end = c->t0 + (double)(lim->soft_ms > 0 ? lim->soft_ms : lim->hard_ms) * sp.bfm_pct / 100;
    if (lim->hard_ms > 0 && t_end > c->t0 + lim->hard_ms) t_end = c->t0 + lim->hard_ms;
    c->hard_ms = (int)(t_end - c->t0);
    bf_cnt = 1;
    bf_nodes[0] = (BfNode){-1, 0, -1, 0};
    int kroot = nr < sp.bfm_k + 3 ? nr : sp.bfm_k + 3;
    if (!bf_expand(c, 0, 0, root, kroot)) return;
    int path[MAX_PLY], maxt = 0, lastlen = 0;
    while (!c->stop && now_ms() < t_end) {
        int ni = 0, t = 0;
        while (bf_nodes[ni].first >= 0 && t < MAX_PLY - 16) {
            path[t] = ni;
            ni = bf_best_child(ni);
            board_move(b, bf_nodes[ni].move);
            t++;
        }
        int v = bf_nodes[ni].val, ok = 1, dead = bf_nodes[ni].first == -2 || v > SCORE_WIN_MIN || v < -SCORE_WIN_MIN || t >= MAX_PLY - 16;
        if (!dead) ok = bf_expand(c, ni, t, NULL, 0);
        for (int k = t; k > 0; k--) board_undo(b);
        if (!ok) break;
        lastlen = t;
        if (t > maxt) maxt = t;
        if (dead) break;   // いちばん良い筋が読み切り (詰み・終局) に着いた
        bf_stat[0]++;
        for (int k = t - 1; k >= 0; k--) {
            int pi = path[k], bj = bf_best_child(pi);
            bf_nodes[pi].val = -bf_nodes[bj].val;
        }
    }
    c->stop = 0;
    int bj = bf_best_child(0);
    if (lim->verbose) {
        fprintf(stderr, "bfm: nodes %d expansions %ld max depth %d root value %d pv", bf_cnt, bf_stat[0], maxt, bf_nodes[0].val);
        for (int ni = 0; bf_nodes[ni].first >= 0;) { ni = bf_best_child(ni); fprintf(stderr, " %d,%d", pos_x(bf_nodes[ni].move), pos_y(bf_nodes[ni].move)); }
        fprintf(stderr, "\n");
    }
    if (maxt > bf_stat[1]) bf_stat[1] = maxt;
    bf_stat[2] = lastlen;
    if (sp.bfm == 2) {
        // 併用: αβ の選んだ手 A を、木の点で veto 以上上回る手 B があるときだけ B に替える
        int aj = -1;
        for (int j = bf_nodes[0].first; j < bf_nodes[0].first + bf_nodes[0].n; j++)
            if (bf_nodes[j].move == res->move) aj = j;
        if (aj < 0 || bj == aj || -bf_nodes[bj].val - -bf_nodes[aj].val < sp.bfm_veto) return;
        if (lim->verbose) fprintf(stderr, "bfm veto: %d,%d (%d) -> %d,%d (%d)\n", pos_x(res->move), pos_y(res->move), -bf_nodes[aj].val,
                                  pos_x(bf_nodes[bj].move), pos_y(bf_nodes[bj].move), -bf_nodes[bj].val);
    }
    if (bf_nodes[bj].move != res->move) bf_stat[3]++;
    res->move = bf_nodes[bj].move;
    res->score = bf_nodes[0].val;
    res->pvlen = 1;
    res->pv[0] = res->move;
}

typedef struct {
    Ctx *c;
    RootMove root[MAX_MOVES];
    int nr;
    SearchLimits lim;
    SearchResult res;
} Helper;

static Helper helpers[MAX_THREADS];

long solver_stat[6];                      // 自分の勝ち、確かめた回数、負けと証明、安全と証明、確かめられず、根の手を替えた回数
typedef struct { Board *b; int me; long hard; double t0; RootMove root[MAX_MOVES]; int nr; int id; } SolverArg;
static SolverArg solver_arg;

static void *solver_main(void *arg) {
    SolverArg *a = arg;
    Board *b = a->b;
    int me = a->me, op = opp_color(me);
    tss_set_thread(a->id);
    fvcf_set_thread(a->id);
    tz_set_thread(a->id);
    double end = a->t0 + a->hard - 2;
    DfpnResult dr;
    int own = (int)(a->hard * sp.solver_own / 100);
    if (own > 0 && dfpn_vct(b, me, 1L << 40, own, &dr) && dr.move >= 0) {
        g_solver_win = dr.move, solver_stat[0]++;
        __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
        return NULL;
    }
    TsResult tsr;
    int tsms = (int)(a->hard * sp.ts_pct / 100);
    if (tsms > 0 && !__atomic_load_n(&g_stop, __ATOMIC_RELAXED) && ts_win(b, me, 40, 1L << 40, tsms, &tsr) && tsr.move >= 0) {
        g_solver_win = tsr.move, solver_stat[0]++;
        __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
        return NULL;
    }
    // 主スレッドの最善手 (なければ根の上位の手) を打って、相手の VCT を確かめ続ける。確かめられなければ時間を倍にして、次の手と交互に
    static int budget[NCELL];
    static uint8_t done[NCELL];   // 1 = 安全と証明、2 = 負けと証明
    memset(budget, 0, sizeof budget);
    memset(done, 0, sizeof done);
    int rr = 0;
    while (!__atomic_load_n(&g_stop, __ATOMIC_RELAXED)) {
        double left = end - now_ms();
        if (left < 2) break;
        int m = g_cur_best;
        if (m < 0 || done[m]) {
            // 最善手は済んだ: 根の上位 8 手を順に (済んでいない手)
            m = -1;
            for (int k = 0; k < 8 && k < a->nr; k++) {
                int q = a->root[(rr + k) % (a->nr < 8 ? a->nr : 8)].pos;
                if (!done[q]) { m = q; break; }
            }
            rr++;
            if (m < 0) break;
        }
        int ms = budget[m] ? budget[m] * 2 : sp.solver_ms;
        if (ms > left) ms = (int)left;
        budget[m] = ms;
        board_move(b, m);
        int lose = dfpn_vct_resume(b, op, 1L << 40, ms, &dr);
        board_undo(b);
        solver_stat[1]++;
        if (lose) done[m] = 2, g_lost[m] = 1, solver_stat[2]++;
        else if (!dr.aborted) done[m] = 1, solver_stat[3]++;
        else solver_stat[4]++;
    }
    return NULL;
}

static void *helper_main(void *arg) {
    Helper *h = arg;
    tss_set_thread(h->c->id);
    fvcf_set_thread(h->c->id);
    tz_set_thread(h->c->id);
    tl_nostore = !sp.smp_tt;
    if (sp.smp_idle) return NULL;
    iterate(h->c, h->root, h->nr, &h->lim, &h->res);
    return NULL;
}

// 相手の VCT への受け (df-pn): 相手がパスしたら VCT がある局面なら、ルートの候補を順に打って相手の VCT が
// 証明された手 (負けが確定) を外す。時間が尽きて調べられなかった手・証明できなかった手は残す。全部負けなら外さない。
// 時間は上限時間の dfdef_pct % (その 1/4 で相手の VCT の有無を調べる)
static void dfpn_defenses(Ctx *c, Board *b, int op, RootMove *root, int *nr, long hard, int verbose) {
    double t_end = c->t0 + hard * sp.dfdef_pct / 100.0;
    DfpnResult r;
    int budget0 = (int)(hard * sp.dfdef_pct / 400);
    if (budget0 < 1 || !dfpn_vct(b, op, 1L << 40, budget0, &r)) return;
    RootMove keep[MAX_MOVES];
    int nk = 0, lost = 0, n = *nr;
    for (int i = 0; i < n; i++) {
        double left = t_end - now_ms();
        int per = (int)(left / (n - i < 8 ? n - i : 8));
        if (per >= 1) {
            board_move(b, root[i].pos);
            int lose = dfpn_vct(b, op, 1L << 40, per, &r);
            board_undo(b);
            if (lose) { lost++; continue; }
        }
        keep[nk++] = root[i];
    }
    if (verbose) fprintf(stderr, "opponent has VCT: %d / %d root moves proven lost\n", lost, n);
    if (nk > 0 && lost > 0) {
        memcpy(root, keep, sizeof(RootMove) * nk);
        *nr = nk;
    }
}

// 案 Y: 罠の多い手を選ぶ (相手が間違えやすい局面へ誘う)。
// 探索の点がほぼ同じ (最善 − trap_margin 以上と null window で確かめた) 上位 trap_k 手について、打った後の相手の自然な応手 (並べ方の上位
// trap_n 手) のうち、こちらに VCF / VCT (df-pn) が生じる手の割合 (上位ほど重い、1/(順位+1)) を「罠の密度」とする。
// 相手が最善の 1 手を見つけなければ負ける局面は、読みの浅い相手・評価の外れる相手ほど間違える。最善手より密度が trap_min % 以上高い手に替える。
// 残りの時間 (soft で止まった後から hard まで) だけを使う
static int trap_density(Ctx *c, Board *b, int me, int op, double t_end) {
    Move list[MAX_MOVES];
    int op_threat = has_flex4(b, me);
    int n = gen_moves(c, list, op, me, op_threat, -1, 1, 0, 0);
    sort_moves(list, n);
    int wsum = 0, wwin = 0, k = 0;
    for (int i = 0; i < n && k < sp.trap_n; i++) {
        int r = list[i].pos;
        if (!legal(b, op, r)) continue;
        int w = 64 / (k + 1);
        k++;
        double left = t_end - now_ms();
        if (left < 1) break;
        board_move(b, r);
        TssResult tr;
        DfpnResult dr;
        int win = 0;
        if (!b->p4cnt[op][P4_FIVE] && !has_flex4(b, op)) {
            win = fvcf_solve(b, me, 40, 20000, &tr);
            int ms = (int)(left < sp.trap_ms ? left : sp.trap_ms);
            if (!win && ms >= 1 && !b->p4cnt[op][P4_BLOCK4] && !b->p4cnt[op][P4_BLOCK4_PLUS] && !b->p4cnt[op][P4_BLOCK4_FLEX3])
                win = dfpn_vct(b, me, 1L << 40, ms, &dr);
        }
        board_undo(b);
        wsum += w;
        if (win) wwin += w;
    }
    return wsum ? wwin * 100 / wsum : 0;
}

static void trap_pick(Ctx *c, Board *b, RootMove *root, int nr, const SearchLimits *lim, SearchResult *res) {
    int me = board_side(b), op = opp_color(me);
    double t_end = c->t0 + lim->hard_ms;
    if (now_ms() > t_end - 5) return;
    c->stop = 0;
    c->hard_ms = lim->hard_ms;
    int best = res->score, d = res->depth - 2;
    if (d < 1) d = 1;
    int cand[8], nc = 0;
    cand[nc++] = res->move;
    for (int i = 0; i < nr && nc < sp.trap_k && nc < 8; i++)
        if (root[i].pos != res->move) cand[nc++] = root[i].pos;
    board_move(b, cand[0]);
    int bestd = trap_density(c, b, me, op, t_end), pick = -1, pickd = bestd;
    board_undo(b);
    for (int j = 1; j < nc; j++) {
        if (now_ms() > t_end - 3) break;
        int thr = best - sp.trap_margin;
        board_move(b, cand[j]);
        c->root_depth = d + 1;
        int v = -pvs(c, -thr, -thr + 1, d, 1, 0);
        int ok = !c->stop && v >= thr;
        int dens = ok ? trap_density(c, b, me, op, t_end) : -1;
        board_undo(b);
        if (c->stop) break;
        if (ok && dens >= pickd + sp.trap_min) pick = cand[j], pickd = dens;
    }
    c->stop = 0;
    trap_stat[0]++;
    if (lim->verbose) fprintf(stderr, "trap: best %d,%d density %d, cands %d, pick %d (%d%%), %.0f ms\n", pos_x(res->move), pos_y(res->move), bestd, nc, pick, pickd, now_ms() - c->t0);
    if (pick >= 0) {
        trap_stat[1]++;
        if (lim->verbose) fprintf(stderr, "trap: %d,%d (%d%%) -> %d,%d (%d%%)\n", pos_x(res->move), pos_y(res->move), bestd, pos_x(pick), pos_y(pick), pickd);
        res->move = pick;
        res->pvlen = 1;
        res->pv[0] = pick;
        res->reason = "trap";
    }
}

// 探索で選んだ手を打った後に相手の VCT がないかを df-pn で確かめ、負けが証明されたら次の候補 (前の反復の点の順) を
// 確かめる。残り時間の半分ずつを使い、証明できなかった手 (勝ちがない・打ち切り) を打つ。全部負けなら元の手のまま
static void verify_move(Ctx *c, Board *b, int op, RootMove *root, int nr, int hard_ms, SearchResult *res, int verbose) {
    int cand[MAX_MOVES], nc = 0;
    cand[nc++] = res->move;
    for (int i = 0; i < nr; i++)
        if (root[i].pos != res->move) cand[nc++] = root[i].pos;
    for (int i = 0; i < nc; i++) {
        double left = c->t0 + hard_ms - now_ms();
        int per = (int)(i + 1 < nc ? left / 2 : left);
        if (per < 2) return;
        DfpnResult r;
        board_move(b, cand[i]);
        int lose;
        if (sp.dfver_ts) {
            TsResult tr;
            lose = 0;
            r.nodes = 0;
            r.aborted = 0;
            if (sp.dfver_ts == 1) lose = dfpn_vct(b, op, 1L << 40, per / 2, &r);
            if (!lose) {
                lose = ts_win(b, op, 40, 1L << 40, sp.dfver_ts == 1 ? per / 2 : per, &tr);
                r.nodes += tr.nodes;
                r.aborted = tr.aborted;
            }
        } else if (sp.dfver_l3) {
            L3Result lr;
            lose = l3_win(b, op, 1L << 40, per, &lr);
            r.nodes = lr.nodes;
            r.aborted = lr.aborted;
        } else
            lose = dfpn_vct(b, op, 1L << 40, per, &r);
        board_undo(b);
        if (verbose) fprintf(stderr, "verify %d,%d: %s (%ld nodes)\n", pos_x(cand[i]), pos_y(cand[i]), lose ? "opponent VCT" : r.aborted ? "unknown" : "safe", r.nodes);
        if (!lose) {
            if (i > 0) {
                res->move = cand[i];
                res->pvlen = 0;
                res->reason = "verified";
            }
            return;
        }
    }
}

// 余った時間の詰み探索 (lts): 本探索が soft で止まった後、hard までの時間で
// (1) ルートで打ち切った自分の VCT の df-pn を続きから調べ、勝ちが見つかればそれを打つ
// (2) 選んだ手を打った後に相手の VCT がないかを確かめ、負けと証明されたら次の候補へ (verify_move)
long lts_stat[4];
long dgate_stat[4];   // 劣勢の確かめをした回数、手を替えた回数、優勢で自分の VCT の続きを調べた回数、その勝ち   // 呼んだ回数、自分の VCT の続きを調べた回数、その勝ち、確かめで手を替えた回数
static void late_solve(Ctx *c, Board *b, int me, int op, RootMove *root, int nr, const SearchLimits *lim, SearchResult *res, int own_unknown) {
    int end_ms = lim->hard_ms - sp.lts_margin;
    double left = c->t0 + end_ms - now_ms();
    if (left < 2) return;
    lts_stat[0]++;
    if ((sp.lts & 1) && own_unknown) {
        int ms = (int)((sp.lts & 2) ? left * sp.lts_own_pct / 100 : left);
        DfpnResult dr;
        lts_stat[1]++;
        if (ms >= 1 && dfpn_vct_resume(b, me, 1L << 40, ms, &dr) && dr.move >= 0) {
            lts_stat[2]++;
            if (lim->verbose) fprintf(stderr, "late vct %d,%d (%ld nodes)\n", pos_x(dr.move), pos_y(dr.move), dr.nodes);
            res->move = dr.move;
            res->score = SCORE_WIN - 20;
            res->pvlen = 0;
            res->reason = "vct-late";
            return;
        }
    }
    if (sp.lts & 2) {
        int before = res->move;
        verify_move(c, b, op, root, nr, end_ms, res, lim->verbose);
        if (res->move != before) lts_stat[3]++;
    }
}

// 根の決闘 (案 AB): 本探索が soft で止まって時間が余ったら、上位 1 + duel_k 手だけで 1 段深い反復を (終わる限り) 続ける。
// 全部の手の反復は終わらないが、2〜3 手に絞れば終わることが多い。読み比べて 2 番手以下が勝てば替える
long duel_stat[4];   // 呼んだ回数、終えた反復、手を替えた回数、終えた反復の深さの和
static void root_duel(Ctx *c, RootMove *root, int nr, const SearchLimits *lim, SearchResult *res) {
    Board *b = c->b;
    if (nr < 2 || res->depth < 2 || lim->hard_ms <= 0 || lim->ponder) return;
    if (res->score > SCORE_WIN_MIN || res->score < -SCORE_WIN_MIN) return;
    if (c->t0 + lim->hard_ms - now_ms() < (double)lim->hard_ms * sp.duel_min / 100) return;
    // 今の最善手を先頭に
    for (int i = 1; i < nr; i++)
        if (root[i].pos == res->move) { RootMove t = root[0]; root[0] = root[i]; root[i] = t; break; }
    int k = 1 + sp.duel_k;
    if (k > nr) k = nr;
    if (sp.duel_h) {
        // 案 JB: 2 番手以下を、反復ごとの最善手 (深さ duel_h 以上、新しい順、今の最善手と重ならない) から選ぶ。なければ決闘しない
        int n = 1;
        for (int d = jb_n - 1; d >= sp.duel_h && n < k; d--) {
            int q = jb_best[d], dup = 0, at = -1;
            for (int j = 0; j < n; j++) dup |= root[j].pos == q;
            if (dup) continue;
            for (int j = n; j < nr; j++) if (root[j].pos == q) { at = j; break; }
            if (at < 0) continue;
            RootMove t = root[n]; root[n] = root[at]; root[at] = t;
            n++;
        }
        k = n;
        if (k < 2) return;
    }
    duel_stat[0]++;
    for (int depth = res->depth + 1; depth < MAX_PLY - 10; depth++) {
        c->root_depth = depth;
        int best = -SCORE_INF, bi = 0, alpha = -SCORE_INF, sc[16];
        for (int i = 0; i < k; i++) {
            board_move(b, root[i].pos);
            int v;
            if (sp.rs) {   // 案 JB: rs の木で読む (元の決闘は古い pvs で読んでいた)
                if (i == 0) v = -RS_NODE(c, -SCORE_INF, SCORE_INF, (depth - 1) * RSU, 1, 1, 0);
                else {
                    int a = alpha + sp.duel_margin;
                    v = -RS_NODE(c, -a - 1, -a, (depth - 1) * RSU, 1, 0, 1);
                    if (v > a && !c->stop) v = -RS_NODE(c, -SCORE_INF, -a, (depth - 1) * RSU, 1, 1, 0);
                }
            } else if (i == 0) v = -pvs(c, -SCORE_INF, SCORE_INF, depth - 1, 1, 1);
            else {
                int a = alpha + sp.duel_margin;
                v = -pvs(c, -a - 1, -a, depth - 1, 1, 0);
                if (v > a && !c->stop) v = -pvs(c, -SCORE_INF, -a, depth - 1, 1, 1);
            }
            board_undo(b);
            if (c->stop) return;
            sc[i] = v;
            if (v > best + (i ? sp.duel_margin : 0)) {
                best = v, bi = i;
                if (v > alpha) alpha = v;
            }
        }
        duel_stat[1]++;
        duel_stat[3] += depth;
        if (bi != 0) {
            duel_stat[2]++;
            RootMove t = root[0]; root[0] = root[bi]; root[bi] = t;
        }
        if (lim->verbose) fprintf(stderr, "duel%s depth %d: %d,%d %d / %d,%d %d -> %d,%d\n", bi ? "-switch" : "", depth, pos_x(root[bi ? bi : 0].pos), pos_y(root[bi ? bi : 0].pos), best,
                                  pos_x(root[bi ? 0 : 1].pos), pos_y(root[bi ? 0 : 1].pos), sc[bi ? 0 : 1], pos_x(root[0].pos), pos_y(root[0].pos));
        res->move = root[0].pos;
        res->score = best;
        res->depth = depth;
        res->pvlen = 1;
        res->pv[0] = root[0].pos;
        if (best > SCORE_WIN_MIN || best < -SCORE_WIN_MIN) return;
    }
}

// 案 JC (15.37): 根だけ最善優先。15.36 で、根の候補の後の局面を別々に読むと (根より 2 段ほど深く届く) 悪手と良い手を 12/14 で正しく比べた。
// 本の反復深化で上位 rb 手に絞ったら、残りの時間で各候補の後の局面を rs で別々に反復深化する。いちばん浅い候補を次に 1 段深くし (同じ深さなら値の高い順)、
// 最善より rb_m 点以上低くなった候補は外す。打つ手は、残った候補が全部読み終えた深さのうち最も深い深さで値の最も高い手
long rb_stat[4];   // 呼んだ回数、手を替えた回数、読み終えた子の反復の数、届いた深さの和 (- 本の深さ)
static void root_bestfirst(Ctx *c, RootMove *root, int nr, const SearchLimits *lim, SearchResult *res) {
    Board *b = c->b;
    if (nr < 2 || res->depth < 2 || lim->hard_ms <= 0 || lim->ponder || res->move < 0) return;
    if (res->score > SCORE_WIN_MIN || res->score < -SCORE_WIN_MIN) return;
    if (c->t0 + lim->hard_ms - now_ms() < (double)lim->hard_ms * sp.rb_min / 100) return;
    for (int i = 1; i < nr; i++)
        if (root[i].pos == res->move) { RootMove t = root[0]; root[0] = root[i]; root[i] = t; break; }
    enum { K = 8 };
    int k = sp.rb < nr ? sp.rb : nr;
    if (k > K) k = K;
    // 段ごとに、生きている候補を前の段の値の順に 1 段深く読む。段を読み終えたら、最善より rb_m 低い候補を外す (ただし上位 2 手は残す)
    int pos[K], alive[K], cur[K], prevv[K], ord[K];
    for (int i = 0; i < k; i++) pos[i] = root[i].pos, alive[i] = 1, prevv[i] = -i;   // 最初は根の順
    if (sp.rb_c && k >= 2 && jb_n >= 2) {
        // 案 JD: 1 つ前の反復の最善手が候補になければ、最後の候補と入れ替える
        int q = jb_best[jb_n - 2], in = 0;
        for (int i = 0; i < k; i++) in |= pos[i] == q;
        if (!in && q >= 0) pos[k - 1] = q;
    }
    rb_stat[0]++;
    int d0 = res->depth, D = -1, bi = -1, bestD = 0;
    for (int d = d0; d < MAX_PLY - 10; d++) {
        int n = 0;
        for (int i = 0; i < k; i++) if (alive[i]) ord[n++] = i;
        for (int x = 1; x < n; x++) { int t = ord[x], y = x - 1; while (y >= 0 && prevv[ord[y]] < prevv[t]) { ord[y + 1] = ord[y]; y--; } ord[y + 1] = t; }
        c->root_depth = d;
        int done = 1, win = -1;
        for (int x = 0; x < n; x++) {
            int i = ord[x];
            board_move(b, pos[i]);
            int v = -RS_NODE(c, -SCORE_INF, SCORE_INF, (d - 1) * RSU, 1, 1, 0);
            board_undo(b);
            if (c->stop) { done = 0; break; }
            rb_stat[2]++;
            cur[i] = v;
            if (v > SCORE_WIN_MIN) { win = i; break; }
        }
        if (win >= 0) { D = d, bi = win, bestD = cur[win]; break; }
        if (!done) break;
        // 段を読み終えた: 打つ手を更新し、外す候補を決める
        int b1 = -1, b2 = -1;
        for (int x = 0; x < n; x++) { int i = ord[x]; if (b1 < 0 || cur[i] > cur[b1]) b2 = b1, b1 = i; else if (b2 < 0 || cur[i] > cur[b2]) b2 = i; }
        D = d, bi = b1, bestD = cur[b1];
        for (int x = 0; x < n; x++) { int i = ord[x]; prevv[i] = cur[i]; if (i != b1 && i != b2 && cur[i] < cur[b1] - sp.rb_m) alive[i] = 0; }
        if (cur[b1] < -SCORE_WIN_MIN) break;   // 全部負け
    }
    if (bi < 0) return;
    rb_stat[3] += D - d0 + 1;
    if (lim->verbose) {
        fprintf(stderr, "bestfirst D %d:", D);
        for (int i = 0; i < k; i++) fprintf(stderr, " %d,%d%s %d", pos_x(pos[i]), pos_y(pos[i]), alive[i] ? "" : "x", prevv[i]);
        fprintf(stderr, " -> %d,%d\n", pos_x(pos[bi]), pos_y(pos[bi]));
    }
    if (pos[bi] != res->move) rb_stat[1]++;
    res->move = pos[bi];
    res->score = bestD;
    res->pvlen = 1;
    res->pv[0] = pos[bi];
}

// 案 FA: 勝ちを読む専用の探索 (THINKING_LOG 16.46)。本探索 rs を「三・四の手も削る」形 (ws_tact → rs_tact、ws_ext3 → rs_ext3) に
// 切り替え、詰みの境の null window (勝ち以上か) で反復深化する。表なし Rapfi は三・四の手も削ることで長い勝ちを見つけており (部品を抜くと
// 168→121/189)、G2 の本探索でも rs_tact=0 で 19〜31 手の勝ちが 3 秒で 500→578/753 になったが、本探索をその形にすると指し手は弱くなる。
// そこで本探索は今のまま、勝ちの有無だけをこの形で読む。受け側の手は手数の枝刈りにかからない (best が負けの間は刈らない) ので、
// 見つけた勝ちは受けを全部読んだ勝ち。手番側に勝ちがあれば 1 と勝ちの手を返す。ms ミリ秒 (または nodes ノード) まで
long ws_stat[6];   // 呼んだ回数、勝ち、確かめた手の数、確かめで負けと分かった手、手を替えた回数、使ったノード
static int ws_win(Ctx *c, Board *b, double ms, long nodes, int *move) {
    int me = board_side(b), op = opp_color(me);
    *move = -1;
    if (ms < 1 && !nodes) return 0;
    ws_stat[0]++;
    int st = sp.rs_tact, se3 = sp.rs_ext3, smf = sp.rs_mcpf, smx = sp.rs_mcx, srl = sp.rs_rl;
    sp.rs_tact = sp.ws_tact, sp.rs_ext3 = sp.ws_ext3;
    // 案 MF (16.109): 勝ちを読む探索を、長い詰みに強い ME の形 (HA の手数で四も刈る、ビット 2 で Rapfi 型の削りも) にする
    if (sp.ws_me) sp.rs_mcpf = 1, sp.rs_mcx = 1, sp.rs_rl = (sp.ws_me & 2) ? 1 : sp.rs_rl;
    int hard0 = c->hard_ms, rd0 = c->root_depth;
    long mx0 = c->max_nodes, n0 = c->nodes;
    if (ms >= 1) c->hard_ms = (int)(now_ms() - c->t0 + ms);
    if (nodes) c->max_nodes = c->nodes + nodes;
    if (mx0 && (!c->max_nodes || c->max_nodes > mx0)) c->max_nodes = mx0;
    c->stop = 0;
    Move list[MAX_MOVES];
    int op_threat = has_flex4(b, op);
    TTData e;
    int n = gen_moves(c, list, me, op, op_threat, tt_probe(b->hash, &e) ? e.move : -1, 0, 0, 0);
    sort_moves(list, n);
    int win = 0;
    // 窓の全部で読む反復深化 (詰みの境の null window だけだと、置換表に最善手が残らず並びが悪い: 1/3 標本 90 万ノードで 56 対 89)
    for (int d = 1; d <= sp.ws_dmax && !win && !c->stop; d++) {
        c->root_depth = d;
        c->seval[0] = evaluate(b);
        int alpha = -SCORE_INF, beta = SCORE_INF, best = -SCORE_INF, bi = -1, searched = 0;
        for (int i = 0; i < n && !c->stop; i++) {
            int q = list[i].pos;
            if (!legal(b, me, q)) continue;
            c->mvty[0] = b->pat4[me][q] >= P4_BLOCK4 ? 3 : b->pat4[me][q] >= P4_FLEX3 ? 2 : b->pat4[op][q] >= P4_FLEX3 ? 1 : 0;
            board_move(b, q);
            int v;
            if (searched == 0) v = -rs_pvs(c, -beta, -alpha, (d - 1) * RSU, 1, 1, 0);
            else {
                v = -rs_pvs(c, -alpha - 1, -alpha, (d - 1) * RSU, 1, 0, 1);
                if (v > alpha && !c->stop) v = -rs_pvs(c, -beta, -alpha, (d - 1) * RSU, 1, 1, 0);
            }
            board_undo(b);
            if (c->stop) break;
            searched++;
            if (v > best) best = v, bi = i;
            if (v > alpha) alpha = v;
        }
        if (bi > 0) {
            Move t = list[bi];
            memmove(&list[1], &list[0], sizeof(Move) * bi);
            list[0] = t;
        }
        if (bi >= 0 && best >= SCORE_WIN_MIN && !c->stop) win = 1, *move = list[0].pos;
    }
    ws_stat[5] += c->nodes - n0;
    if (getenv("G2_WSDBG")) fprintf(stderr, "ws depth %d nodes %ld win %d max %ld\n", c->root_depth, c->nodes - n0, win, c->max_nodes);
    if (win) ws_stat[1]++;
    sp.rs_tact = st, sp.rs_ext3 = se3, sp.rs_mcpf = smf, sp.rs_mcx = smx, sp.rs_rl = srl;
    c->hard_ms = hard0, c->root_depth = rd0, c->max_nodes = mx0, c->stop = 0;
    return win;
}

// 案 FA の確かめ: 本探索で選んだ手を打った後、相手に勝ちがないかを勝ちを読む探索で調べ、勝ちがあれば次の候補 (前の反復の点の順) へ。
// 候補ごとに残りの半分を使う。全部負けなら元の手のまま
static void ws_verify(Ctx *c, Board *b, RootMove *root, int nr, double t_end, long n_end, SearchResult *res, int verbose) {
    int cand[MAX_MOVES], nc = 0;
    cand[nc++] = res->move;
    for (int i = 0; i < nr; i++)
        if (root[i].pos != res->move) cand[nc++] = root[i].pos;
    for (int i = 0; i < nc && i < 8; i++) {
        double left = t_end - now_ms();
        long nleft = n_end ? n_end - c->nodes : 0;
        if (n_end ? nleft < 100 : left < 2) return;
        int last = i + 1 >= nc || i + 1 >= 8;
        board_move(b, cand[i]);
        int fr = (sp.ws_me & 4) && i == 0 ? 85 : 50;   // 案 MF ビット 4: 1 手目の確かめに残りの 85% を使う
        int m, lose = ws_win(c, b, n_end ? 0 : (last ? left : left * fr / 100), n_end ? (last ? nleft : nleft * fr / 100) : 0, &m);
        board_undo(b);
        ws_stat[2]++;
        if (lose) ws_stat[3]++;
        if (verbose) fprintf(stderr, "ws verify %d,%d: %s\n", pos_x(cand[i]), pos_y(cand[i]), lose ? "opponent wins" : "no win found");
        if (!lose) {
            if (i > 0) {
                ws_stat[4]++;
                res->move = cand[i];
                res->pvlen = 0;
                res->reason = "ws-verified";
            }
            return;
        }
    }
}

// ルートの詰み探索 (自分の VCT の df-pn と αβ の脅威探索)。勝ちを見つけたら res に入れて 1 を返す
static int root_solvers(Ctx *c, Board *b, int me, const SearchLimits *lim, long hard, int solve_ok, int *own_unknown, SearchResult *res) {
    int vmove;
    // df-pn は上限時間の vct_pct % まで
    DfpnResult dr;
    dr.aborted = 0;
    if (solve_ok && sp.vct_pct > 0 && !lim->ponder &&
        (sp.vct_dfpn ? (dfpn_vct(b, me, 1L << 40, (int)(hard * sp.vct_pct / 100), &dr) && (vmove = dr.move) >= 0)
                     : vct_solve(b, sp.vct_depth, hard * sp.vct_pct * 6, &vmove))) {
        res->move = vmove;
        res->score = SCORE_WIN - 20;
        res->reason = "vct";
        return 1;
    }
    *own_unknown = solve_ok && sp.vct_pct > 0 && sp.vct_dfpn && !lim->ponder && dr.aborted;
    c->own_unknown = *own_unknown;
    TsResult tsr;
    if (solve_ok && sp.ts_pct > 0 && !lim->ponder && ts_win(b, me, 40, 1L << 40, (int)(hard * sp.ts_pct / 100), &tsr) && tsr.move >= 0) {
        res->move = tsr.move;
        res->score = SCORE_WIN - 20;
        res->reason = "ts";
        return 1;
    }
    int wmove;
    if (solve_ok && sp.ws_pct > 0 && !lim->ponder &&
        ws_win(c, b, c->max_nodes ? 0 : hard * sp.ws_pct / 100.0, c->max_nodes ? c->max_nodes * sp.ws_pct / 100 : 0, &wmove) && wmove >= 0) {
        res->move = wmove;
        res->score = SCORE_WIN - 20;
        res->reason = "ws";
        return 1;
    }
    if (lim->verbose) fprintf(stderr, "root solvers %.0f ms\n", now_ms() - c->t0);
    return 0;
}

static void search_root_main(Board *b, const SearchLimits *lim, SearchResult *res) {
    Ctx *c = &ctxs[0];
    if (!lmr_table_ok) lmr_init();
    if (!pol_ok || pol_rule != b->rule.forbid_33 * 4 + b->rule.forbid_44 * 2 + b->rule.forbid_overline) {
        policy_init();
        pol_rule = b->rule.forbid_33 * 4 + b->rule.forbid_44 * 2 + b->rule.forbid_overline;
    }
    rs_fast_init();
    tt_alloc();
    tt_used = 1;
    tt_gen++;
    __atomic_store_n(&g_stop, 0, __ATOMIC_RELAXED);
    double t0 = now_ms();
    ctx_reset(c, b, 0, t0);
    c->hard_ms = lim->hard_ms > 0 ? lim->hard_ms : 1 << 30;
    // 選んだ手の確かめ (dfver_pct) の時間を探索の上限から取っておく
    if (sp.dfver_pct > 0 && lim->hard_ms > 0) c->hard_ms = lim->hard_ms * (100 - sp.dfver_pct) / 100;
    c->max_nodes = lim->max_nodes;
    // 案 FA: 選んだ手の確かめ (ws_ver %) の時間・ノードを本探索から取っておく
    if (sp.ws_ver > 0) {
        if (lim->hard_ms > 0) c->hard_ms = c->hard_ms * (100 - sp.ws_ver) / 100;
        if (lim->max_nodes) c->max_nodes = lim->max_nodes * (100 - sp.ws_ver) / 100;
    }
    memset(res, 0, sizeof *res);
    res->move = -1;
    res->reason = "search";

    int me = board_side(b), op = opp_color(me);
    if (b->nmoves == 0) {
        res->move = to_pos(b->size / 2, b->size / 2);
        res->reason = "center";
        return;
    }
    if (csp.on) {
        // p_cs = 1: 根の下の探索をすべて cs で行う (根の詰み探索も呼ばない。cs.inc)
        cs_root(b, lim, res);
        return;
    }
    // 即決の手
    int q = find_cell(b, me, P4_FIVE);
    if (q >= 0) { res->move = q; res->score = SCORE_WIN; res->reason = "five"; return; }
    if (b->p4cnt[op][P4_FIVE]) {
        q = find_cell(b, op, P4_FIVE);
        res->move = q;
        res->score = b->p4cnt[op][P4_FIVE] >= 2 || !legal(b, me, q) ? -SCORE_WIN : 0;
        res->reason = "block-five";
        if (b->p4cnt[op][P4_FIVE] >= 2 || legal(b, me, q)) {
            // 1 つなら止めるしかない。2 つ以上なら負け (どちらかを止める)
            return;
        }
        // 黒が止める点が禁じ手: 負けだが他の手を探す (下へ)
    }
    q = legal_flex4(b, me);
    if (q >= 0) { res->move = q; res->score = SCORE_WIN - 2; res->reason = "flex4"; return; }

    // 詰み探索 (vcf.c): 自分の VCF → 相手の VCF への受け → 自分の VCT
    // ノード数は持ち時間に比例させる (VCF・VCT の 1 ノードはおよそ 1.5us)
    long hard = lim->hard_ms > 0 ? lim->hard_ms : 1000;
    if (lim->ponder) hard = 100;   // 先読み: 止められない詰み探索は短く
    int vmove;
    TssResult vres;
    int vwin = g_fvcf ? fvcf_solve(b, board_side(b), 40, hard * 60, &vres) : tss_solve(b, board_side(b), TSS_VCF, 40, hard * 60, &vres);
    vmove = vres.move;
    if (vwin) {
        res->move = vmove;
        res->score = SCORE_WIN - 10;
        res->reason = "vcf";
        return;
    }
    static int defs[MAX_MOVES];
    int ndefs = vcf_defenses(b, hard * 60, defs);   // -1 = 相手に VCF なし
    // df-pn は上限時間の vct_pct % まで。smp_par なら補助スレッドの αβ を先に始め、主スレッドがその間に調べる
    int own_unknown = 0;   // ルートの自分の VCT を時間切れで決められなかった (余った時間で続きを調べる)
    int solve_ok = ndefs < 0 || sp.vct_vsvcf;   // 相手に VCF があっても自分の VCT を調べるか (受けを兼ねた三・四の勝ち)
    int solver = sp.smp_solver && n_threads > 1 && !lim->ponder && solve_ok;
    int par = !solver && sp.smp_par && n_threads > 1 && !lim->ponder;
    if (!par && !solver && root_solvers(c, b, me, lim, hard, solve_ok, &own_unknown, res)) return;
    if (ndefs < 0 && sp.vctdef_pct > 0) {
        // 相手に VCT があれば、それを崩し得る手 (返されなかった手は負けと証明済み) に絞る
        ndefs = vct_defenses(b, sp.vct_depth, hard * sp.vctdef_pct * 6, defs);
        if (lim->verbose && ndefs >= 0) fprintf(stderr, "opponent has VCT: %d defenses\n", ndefs);
    }
    if (lim->verbose && ndefs >= 0) fprintf(stderr, "opponent has VCF: %d defenses\n", ndefs);

    // ルートの候補
    int op_threat = has_flex4(b, op);
    Move list[MAX_MOVES];
    TTData e;
    c->keep_off = ndefs > 0;
    int n = gen_moves(c, list, me, op, op_threat, tt_probe(b->hash, &e) ? e.move : -1, 0, 0, 0);
    sort_moves(list, n);
    c->keep_off = 0;
    RootMove root[MAX_MOVES];
    int nr = 0;
    // 相手の VCF への受け (vcf_defenses、受けになり得る手の上位集合) を先に調べる。def_restrict なら受けだけに絞る
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++) {
            int p = list[i].pos, isdef = 0;
            for (int k = 0; k < ndefs && !isdef; k++) isdef = defs[k] == p;
            if ((ndefs <= 0 || isdef == (pass == 0)) && legal(b, me, p)) root[nr++] = (RootMove){p, 0};
        }
        if (ndefs <= 0 || sp.def_restrict) break;
    }
    if (nr == 0 && ndefs > 0) {
        // 受けが候補の外 (遠い点) にしかない
        for (int k = 0; k < ndefs; k++)
            if (legal(b, me, defs[k])) root[nr++] = (RootMove){defs[k], 0};
    }
    if (nr == 0) {
        // 防ぎ手がない (相手の活三を止められない) か全部禁じ手: 何でもよいので合法手
        n = gen_moves(c, list, me, op, 0, -1, 0, 0, 0);
        sort_moves(list, n);
        for (int i = 0; i < n; i++)
            if (legal(b, me, list[i].pos)) root[nr++] = (RootMove){list[i].pos, 0};
        if (nr == 0) {
            for (int y = 0; y < b->size && res->move < 0; y++)
                for (int x = 0; x < b->size; x++) {
                    int p = to_pos(x, y);
                    if (b->cell[p] == EMPTY && legal(b, me, p)) { res->move = p; break; }
                }
            // 空点が禁じ手しかない: エラーにせず空点を返す (禁じ手を打って負け。返さないと対局が壊れる)
            for (int y = 0; y < b->size && res->move < 0; y++)
                for (int x = 0; x < b->size; x++)
                    if (b->cell[to_pos(x, y)] == EMPTY) { res->move = to_pos(x, y); break; }
            res->reason = "no-move";
            return;
        }
        res->move = root[0].pos;
        res->score = -SCORE_WIN;
        res->reason = "lost";
        return;
    }
    if (sp.vz_root && ndefs < 0 && nr > 1 && !op_threat && vz_mark(c, b, op, sp.vz_root_nodes)) {
        // ルート: 相手の VCT の圏の外の手 (反撃の形を作る手を除く) を外す
        int m = 0;
        for (int i = 0; i < nr; i++)
            if (c->tzmark[root[i].pos] == c->tzgen || vz_keep_move(b, me, root[i].pos)) root[m++] = root[i];
        if (lim->verbose) fprintf(stderr, "opponent VCT zone: %d / %d root moves kept\n", m, nr);
        if (m > 0) { vz_stat[5] += nr - m; nr = m; }
    }
    if ((sp.rs_lnf & 4) && nr > 1) {
        // 案 NE (16.132) ビット 4: 根でも孤立した四を外す (ほかに手が残るときだけ。白番で相手の止める点が禁手の四は残す)
        int k = 0;
        RootMove keep[MAX_MOVES];
        for (int i = 0; i < nr; i++) {
            int p = root[i].pos;
            if (!(b->pat4[me][p] == P4_BLOCK4 && b->pat4[op][p] < sp.rs_lnfd && !rs_lnf_win(b, me, op, p))) keep[k++] = root[i];
        }
        if (k > 0 && k < nr) { memcpy(root, keep, sizeof(RootMove) * k); nr = k; }
    }
    if (sp.dfdef_pct > 0 && ndefs < 0 && nr > 1) dfpn_defenses(c, b, op, root, &nr, hard, lim->verbose);
    res->move = root[0].pos;
    if (nr == 1) { res->reason = "only-move"; return; }

    pthread_t th[MAX_THREADS], sth;
    int started[MAX_THREADS] = {0}, sstarted = 0;
    int nab = n_threads - solver;   // αβ を読むスレッドの数 (主スレッドを含む)
    if (solver) {
        memset((void *)g_lost, 0, sizeof g_lost);
        g_cur_best = -1;
        g_solver_win = -1;
        int sid = n_threads - 1;
        boards[sid] = *b;
        solver_arg.b = &boards[sid];
        solver_arg.me = me;
        solver_arg.hard = lim->hard_ms > 0 ? lim->hard_ms : hard;
        solver_arg.t0 = t0;
        solver_arg.id = sid;
        memcpy(solver_arg.root, root, sizeof(RootMove) * nr);
        solver_arg.nr = nr;
        sstarted = pthread_create(&sth, NULL, solver_main, &solver_arg) == 0;
    }
    for (int t = 1; t < nab && !lim->ponder; t++) {
        Helper *h = &helpers[t];
        boards[t] = *b;
        h->c = &ctxs[t];
        ctx_reset(h->c, &boards[t], t, t0);
        memcpy(h->root, root, sizeof(RootMove) * nr);
        h->nr = nr;
        h->lim = *lim;
        h->lim.soft_ms = 0;
        if (sp.smp_idle == 2) h->lim.max_depth = 0;   // 原因調べ用: 主スレッドが深さ固定でも補助スレッドは止められるまで読む
        h->lim.verbose = 0;
        memset(&h->res, 0, sizeof h->res);
        h->res.move = -1;
        started[t] = pthread_create(&th[t], NULL, helper_main, h) == 0;
    }
    if (par && root_solvers(c, b, me, lim, hard, solve_ok, &own_unknown, res)) {
        // 補助スレッドが読んでいる間に主スレッドが勝ちを見つけた: 止めて勝ちの手を返す
        __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
        res->nodes = c->nodes;
        for (int t = 1; t < nab; t++)
            if (started[t]) pthread_join(th[t], NULL), res->nodes += ctxs[t].nodes;
        res->ms = (int)(now_ms() - c->t0);
        return;
    }
    if (sp.bfm) {
        // 最良優先の木: 先に浅い反復深化で手を並べ、残りの時間は木を広げる
        SearchLimits sl = *lim;
        int stopped = 0;
        if (sp.bfm == 2 && lim->soft_ms > 0) {
            // 併用: αβ に時間の (100 − bfm_share)% を使い、残りで木を広げて選んだ手を確かめる
            sl.soft_ms = lim->soft_ms * (100 - sp.bfm_share) / 100;
            int h = sl.soft_ms * 13 / 10;
            if (h < c->hard_ms) c->hard_ms = h;
        } else
            sl.max_depth = sp.bfm_d + 1;
        iterate(c, root, nr, &sl, res);
        if (sp.bfm == 2 && c->stop && !__atomic_load_n(&g_stop, __ATOMIC_RELAXED)) c->stop = 0, stopped = 1;
        (void)stopped;
        if (!c->stop && res->move >= 0 && res->score < SCORE_WIN_MIN && res->score > -SCORE_WIN_MIN) bf_search(c, root, nr, lim, res);
    } else {
        if (sp.rb && sp.rb_c && sp.rs && c->id == 0 && lim->hard_ms > 0 && lim->soft_ms > 0 && !lim->ponder) {
            // 案 JD: 本の反復は既定と同じ。最後の rb_c 反復のどれかで最善手が替わった (迷っている) 局面だけ、残りの時間で JC をする
            iterate(c, root, nr, lim, res);
            int changed = 0;
            for (int d = jb_n - 1; d >= 2 && d >= jb_n - sp.rb_c; d--) changed |= jb_best[d] != jb_best[d - 1];
            if (!c->stop && changed) root_bestfirst(c, root, nr, lim, res);
        } else if (sp.rb && sp.rs && c->id == 0 && lim->hard_ms > 0 && lim->soft_ms > 0 && !lim->ponder) {
            // 案 JC: 本の反復は上限の rb_s % で止め、残りを根の候補ごとの反復深化に使う
            SearchLimits rl = *lim;
            double el = now_ms() - c->t0;   // 根の詰め探索の時間は除いて、残りの rb_s % を本の反復に
            rl.soft_ms = (int)(el + (lim->hard_ms - el) * sp.rb_s / 100);
            iterate(c, root, nr, &rl, res);
            if (!c->stop) root_bestfirst(c, root, nr, lim, res);
        } else {
            iterate(c, root, nr, lim, res);
            if (sp.duel && !c->stop) root_duel(c, root, nr, lim, res);
        }
    }
    __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
    res->nodes = c->nodes;
    if (sstarted) pthread_join(sth, NULL);
    for (int t = 1; t < nab && !lim->ponder; t++) {
        if (!started[t]) continue;
        pthread_join(th[t], NULL);
        res->nodes += ctxs[t].nodes;
        // 補助スレッドの結果を使う: 勝ちを読み切った、または主スレッドより深い反復を終えて点が下がらない
        const SearchResult *hr = &helpers[t].res;
        if (!sp.smp_pick || hr->depth <= 0 || hr->move < 0) continue;
        int win = hr->score > SCORE_WIN_MIN && res->score <= SCORE_WIN_MIN;
        int deeper = hr->depth > res->depth && hr->score >= res->score && res->score <= SCORE_WIN_MIN;
        if (win || deeper) {
            if (lim->verbose) fprintf(stderr, "thread %d: depth %d score %d move %d,%d\n", t, hr->depth, hr->score, pos_x(hr->move), pos_y(hr->move));
            res->move = hr->move;
            res->score = hr->score;
            res->depth = hr->depth;
            res->pvlen = hr->pvlen;
            memcpy(res->pv, hr->pv, sizeof(int) * hr->pvlen);
        }
    }
    if (solver) {
        if (g_solver_win >= 0) {
            res->move = g_solver_win;
            res->score = SCORE_WIN - 20;
            res->pvlen = 0;
            res->reason = "vct-solver";
        } else if (res->move >= 0 && g_lost[res->move]) {
            // 選んだ手は相手に VCT があると証明された: 根の順 (直前の反復の点の順) で負けと証明されていない手に替える
            for (int i = 0; i < nr; i++)
                if (!g_lost[root[i].pos]) {
                    if (lim->verbose) fprintf(stderr, "solver: %d,%d loses, play %d,%d\n", pos_x(res->move), pos_y(res->move), pos_x(root[i].pos), pos_y(root[i].pos));
                    res->move = root[i].pos;
                    res->pvlen = 0;
                    res->reason = "solver-safe";
                    solver_stat[5]++;
                    break;
                }
        }
    }
    res->seldepth = c->seldepth;
    if (sp.trap && lim->hard_ms > 0 && !lim->ponder && res->move >= 0 && res->depth >= 3 && nr > 1 &&
        res->score < SCORE_WIN_MIN && res->score > -SCORE_WIN_MIN)
        trap_pick(c, b, root, nr, lim, res);
    if (sp.dfver_pct > 0 && lim->hard_ms > 0 && res->move >= 0 && res->score < SCORE_WIN_MIN)
        verify_move(c, b, op, root, nr, lim->hard_ms, res, lim->verbose);
    if (sp.ws_ver > 0 && !lim->ponder && res->move >= 0 && res->score < SCORE_WIN_MIN && nr > 1) {
        c->max_nodes = lim->max_nodes;
        // 16.109: 補助スレッドを止める印 (g_stop) が立ったままだと、確かめの探索が最初の 1024 ノードで止まっていた (案 FA の確かめは働いていなかった)。
        // 補助スレッドはもう待ち終えているので、確かめの間だけ下ろす
        __atomic_store_n(&g_stop, 0, __ATOMIC_RELAXED);
        ws_verify(c, b, root, nr, c->t0 + (lim->hard_ms > 0 ? lim->hard_ms - sp.lts_margin : 1e9), lim->max_nodes, res, lim->verbose);
        __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
    }
    if (sp.lts && !sp.dfver_pct && lim->hard_ms > 0 && !lim->ponder && res->move >= 0 && res->score < SCORE_WIN_MIN)
        late_solve(c, b, me, op, root, nr, lim, res, own_unknown);
    else if (c->dgated == 2 && !lim->ponder && res->move >= 0) {
        // 優勢: 自分の VCT の df-pn を残りの時間で続きから調べる
        DfpnResult dr2;
        int ms = (int)(c->t0 + lim->hard_ms - sp.lts_margin - now_ms());
        dgate_stat[2]++;
        if (ms >= 2 && dfpn_vct_resume(b, me, 1L << 40, ms, &dr2) && dr2.move >= 0) {
            dgate_stat[3]++;
            if (lim->verbose) fprintf(stderr, "late vct %d,%d (%ld nodes)\n", pos_x(dr2.move), pos_y(dr2.move), dr2.nodes);
            res->move = dr2.move;
            res->score = SCORE_WIN - 20;
            res->pvlen = 0;
            res->reason = "vct-late";
        }
    } else if (c->dgated == 1 && !sp.dfver_pct && !lim->ponder && res->move >= 0) {
        dgate_stat[0]++;
        int before = res->move;
        verify_move(c, b, op, root, nr, lim->hard_ms - sp.lts_margin, res, lim->verbose);
        if (res->move != before) dgate_stat[1]++;
    }
    res->ms = (int)(now_ms() - c->t0);
}

// ---------------------------------------------------------------- 先読み (ポンダー)
static Board ponder_board;
static pthread_t ponder_thread;
static int ponder_running;

static void *ponder_main(void *arg) {
    (void)arg;
    tss_set_thread(0);
    fvcf_set_thread(0);
    SearchLimits sl = {0};
    sl.ponder = 1;
    SearchResult res;
    if (!__atomic_load_n(&g_abort, __ATOMIC_RELAXED)) search_root(&ponder_board, &sl, &res);
    return NULL;
}

void search_ponder_start(const Board *b) {
    if (ponder_running) search_ponder_stop();
    ponder_board = *b;
    __atomic_store_n(&g_abort, 0, __ATOMIC_RELAXED);
    ponder_running = pthread_create(&ponder_thread, NULL, ponder_main, NULL) == 0;
}

void search_ponder_stop(void) {
    if (!ponder_running) return;
    __atomic_store_n(&g_abort, 1, __ATOMIC_RELAXED);
    pthread_join(ponder_thread, NULL);
    __atomic_store_n(&g_abort, 0, __ATOMIC_RELAXED);
    ponder_running = 0;
    tss_set_thread(0);
    fvcf_set_thread(0);
}

// 長い持ち時間 (1 手の上限が long_ms 以上) では、深い所の静かな手を大きく削る設定にする。
// 3 秒 対 rapfi-n1m では 4 回とも既定より上 (22.5% 対 18.6%)、1 秒では差なし、300ms では悪い (2026-12-02、THINKING_LOG 10.5)
void search_root(Board *b, const SearchLimits *lim, SearchResult *res) {
#ifdef G2_TRACE
    {
        const char *tp = getenv("G2_TRPATH");
        tr_len = 0;
        memset(tr_on, 0, sizeof tr_on);
        int x, y, k;
        while (tp && tr_len < 64 && sscanf(tp, " %d,%d%n", &x, &y, &k) == 2) tr_path[tr_len++] = to_pos(x, y), tp += k;
    }
#endif
    int on = sp.long_ms > 0 && lim->hard_ms >= sp.long_ms;
    int pc = sp.probcut, tf = sp.tfut, ll = sp.lmr_log;
    if (on) {
        sp.probcut = 1, sp.tfut = 1;
        if (sp.lmr_log != 1) sp.lmr_log = 1, lmr_table_ok = 0;
    }
    // 案 CW: 相手の活三の点の減点は G2 が白番の時に効き、黒番では弱くなる (16.54) ので、根の手番で重みを替える
    int f3 = g_eval_params.cnt_f3_op, f3n = board_side(b) == WHITE ? sp.f3_opw : sp.f3_opb;
    if (f3n >= 0) g_eval_params.cnt_f3_op = f3n;
    search_root_main(b, lim, res);
    g_eval_params.cnt_f3_op = f3;
    TS(ts_dump(res->nodes, res->depth, res->move, res->ms);)
    if (on) {
        sp.probcut = pc, sp.tfut = tf;
        if (sp.lmr_log != ll) sp.lmr_log = ll, lmr_table_ok = 0;
    }
}

// 案 CL: 対局のはじめに、天元 1 石の局面を rs_warm ノードだけ読んで、位置によらない履歴 (BA・BD) の表を温める (0 = しない)。
// 表は局面によらないので、別の局面の読みの実績も最初の数手の並べ方に使える。置換表と主の履歴は温めた後に消す
static int g_warmed;
void search_warm_reset(void) { g_warmed = 0; }
void search_warm_tables(const Board *b0) {
    if (sp.rs_warm <= 0 || g_warmed) return;
    g_warmed = 1;
    static Board wb;
    board_init(&wb, b0->size, &b0->rule);
    board_move(&wb, to_pos(b0->size / 2, b0->size / 2));
    SearchLimits sl = {0};
    sl.max_nodes = sp.rs_warm;
    sl.hard_ms = 1 << 30;
    SearchResult r;
    int vct = sp.vct_pct, ts = sp.ts_pct;
    sp.vct_pct = 0, sp.ts_pct = 0;
    search_root(&wb, &sl, &r);
    sp.vct_pct = vct, sp.ts_pct = ts;
    search_clear_tt();
    search_new_game();
}

