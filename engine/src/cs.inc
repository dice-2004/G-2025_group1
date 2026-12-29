// cs.inc: 新しく独立した α-β 探索の芯 cs (p_cs = 1、既定: 規則で選ぶ。0 = いつも前の芯 rs、2 = いつも cs)。search.c が rc.inc の後に #include する。
//
// 骨組みは docs/CORE_SPEC.md、係数と部品ごとの式は docs/CORE_COEF.md (G2 の測定から決めた値。食い違えばこちらを取る)。
// この 2 つと G2 のソースだけから書いた (外部のエンジンのコードは見ていない)。
// 節の番号 (§3.4 など) は CORE_SPEC.md の節。仕様と違う所は CORE_COEF.md §3 に書いた。
//
// 使う G2 の部品: 盤 (board_move/board_undo、pat/pat4/p4cnt/vsum/sums_before、board_is_forbidden、hash)、
// 時間とノードの止め (check_time と Ctx の nodes/stop/max_nodes/hard_ms)、find_on_lines / find_unique_cell / legal。
// 評価・置換表・履歴・手の生成と並べ方・反復深化はすべて cs のもの。複数スレッドでは置換表だけを分け合う。

// ---------------------------------------------------------------- 調整値 (CORE_COEF.md §2)

static struct {
    int on;             // p_cs: 根の下の探索をすべて cs で行うか。1 = 対局で確かめた規則だけ、2 = どの規則でも、0 = 行わない
    int mc_a, mc_b;     // 手数の上限: N = ⌊(mc_a + mc_b·d) / 10⌋
    int lmr_a, lmr_b, r_pv, r_hist;   // 削り (/100): r = lmr_a + lmr_b·ln(d)·ln(n)、PV なら − r_pv。成績の分は − h / r_hist
    int fut_n;   // 削られずに来た節点での fut の代わり (0 = fut と同じ)
    int r_ja, r_jq, r_jd;   // 打った後の評価が alpha に r_jq·(d − 1) 以上届かない手の削りに r_ja (/100) を足す (d ≥ r_jd、根と PV 以外)
    int fut, fut_d, fut_c;     // 高いほうの見切り: d ≤ fut_d で、静的評価 − fut_c − fut·d ≥ beta
    int fv, fvr, fvd;   // 確かめてから見切る: fut_d < d ≤ fvd で 静的評価 − fv·d ≥ beta なら、d − fvr で読んで beta 以上ならその値を返す。fv 0 = 使わない
    int r_hx, r_hq, r_hd;   // PV でない d ≥ r_hd の節点で、相手に四・beta に r_hq·d 以上足りない・置換表の手がない、のどれかなら削りに +r_hx/100。0 = 使わない
    int r_cx, r_cq;     // 削りを節点で変える (/100): 相手に四 +r_cx、ほかは improving −r_cx、beta に足りない幅が r_cq·d 未満 −r_cx・以上 +r_cx。0 = 使わない
    int asp_d, asp_w, asp_inf;        // 根の窓: 深さ asp_d から、半幅 asp_w、広げた半幅が asp_inf 以上なら無限
    int hrange, ohist;  // 成績の点の範囲 (±hrange)、並べ方に ohist·h / hrange
    int rp, rq;         // 形ごとの成績で、升の成績を信じる重み。直前の 2 手からのずれの成績を足すか (0 = 足さない)
    int ocm, ow_s, ow_o;              // 並べ方: 応手の加点、自分の側と相手の側の形の点の重み
    int ot[P_COUNT];    // 線の形ごとの点 (DEAD..F5)
    int ext5;           // 相手の五を止める節点の延長 (/100)
    int ec, eck, ecm;   // 案 EC (16.147): 葉の評価の補正。1 = 脅威の組、2 = ずれ × 形、4 = 3x3 と升。0 へ寄せる回数、合計の上限
    int cr, cl, cm;     // 候補の範囲 (§4.1): 各石の周りの正方形の半径、直線の長さ、石を囲む長方形を広げる幅 (どれも PAD まで)
    int rcr, rcl, rcm;  // 根の候補の範囲 (同じ意味)
    int vq;             // 1 = 葉の四で、ただの四 (P4 = B4) は正方形の中だけ
    int vr, vl;         // 葉の四を探す範囲 (§4.5): 正方形の半径、直線の長さ。vr が PAD を超えれば盤全体
    int stop_it, max_depth;           // 詰み・負けない手 1 つの反復の後、あと何回で止めるか。反復の最大の深さ
} csp = {
    .on = 1,
    .mc_a = 40, .mc_b = 10,
    .lmr_a = 50, .lmr_b = 90, .r_pv = 100, .r_hist = 4096,
    .fut = 200, .fut_d = 5, .fut_c = 0, .r_cx = 0, .r_cq = 200, .fv = 0, .fvr = 3, .fvd = 10, .r_hx = 0, .r_hq = 200, .r_hd = 4, .fut_n = 0, .r_ja = 0, .r_jq = 100, .r_jd = 4,
    .asp_d = 4, .asp_w = 400, .asp_inf = 3200,
    .cr = 3, .cl = 4, .cm = 3, .rcr = 3, .rcl = 4, .rcm = 3, .vr = 2, .vl = 4,
    .hrange = 8192, .ohist = 30, .rp = 64, .rq = 1,
    .ocm = 15, .ow_s = 2, .ow_o = 1,
    .ot = {-1, 0, 0, 1, 1, 3, 6, 12, 24, 96, 96, 384},
    .ec = 7, .eck = 64, .ecm = 3000,
    .ext5 = 100,
    .stop_it = 1, .max_depth = 99,
};

// ---------------------------------------------------------------- 定数・表

#define CS_MAXPLY (MAX_PLY - 8)
#define CS_EV_MAX 28000                 // 葉の評価の上限 (詰みの値と重ならない)
#define CS_NONE (-SCORE_WIN - 2)        // 値「なし」(§3.3): いちばん低い本当の値 (−SCORE_WIN) のすぐ下
#define CS_INF (SCORE_WIN + 1)          // 根の窓の無限大
#define CS_DEPTH_MISS (-20)             // 置換表に当たらなかったときの深さ
#define CS_DEPTH_EVAL (-3)              // 置換表の「静的評価だけ」の深さの印 (§3.3、§7.1)
#define CS_MAXMV 512
#define CS_P4_FBD (-1)                  // 等級 P4' の「禁じ手の形」(§0): どの比較でも NONE より下、NONE とは等しくない
enum { CS_B_NONE = 0, CS_B_UPPER = 1, CS_B_LOWER = 2, CS_B_EXACT = 3 };

static inline int cs_mate_in(int n) { return SCORE_WIN - n; }
static inline int cs_mated_in(int n) { return -SCORE_WIN + n; }
static inline int cs_is_mate(int v) { return v >= SCORE_WIN_MIN || v <= -SCORE_WIN_MIN; }
static inline int cs_floor(double x) { int i = (int)x; return (double)i > x ? i - 1 : i; }

static double cs_lnn[CS_MAXMV];   // ln(n)
static uint8_t cs_fshape[PIDX_COUNT];   // 黒の線の形が禁じ手の形 (三 2 本以上・四 2 本以上・長連の線。五があれば 0)
static int8_t cs_p4b[PIDX_COUNT];        // 黒の形の等級 P4' (§0): 禁じ手の形なら CS_P4_FBD、それ以外は pat4
static int cs_fshape_rule = -1;
static int cs_renju;             // 黒に禁じ手がある
static int cs_ot[3][P_COUNT];    // [色] 線の形ごとの点 (一直線の四四は cs_ln の読み方)

// 線の形の読み方: 一直線の四四 (P_D4) は、連珠の黒なら長連、それ以外の側なら達四と同じ
static inline int cs_ln(int c, int p) { return p != P_D4 ? p : cs_renju && c == BLACK ? P_OL : P_F4; }

static void cs_init_tables(const Board *b) {
    int rk = b->rule.forbid_overline * 4 + b->rule.forbid_44 * 2 + b->rule.forbid_33;
    if (cs_fshape_rule != rk) {
        for (int i = 0; i < PIDX_COUNT; i++) {
            int p[4] = {i / (P_COUNT * P_COUNT * P_COUNT), i / (P_COUNT * P_COUNT) % P_COUNT, i / P_COUNT % P_COUNT, i % P_COUNT};
            int f3 = 0, f4 = 0, ol = 0, five = 0;
            for (int d = 0; d < 4; d++) {
                if (p[d] == P_F5) five = 1;
                if (p[d] == P_OL) ol = 1;
                if (p[d] == P_F3) f3++;
                if (p[d] == P_B4 || p[d] == P_F4) f4++;
                if (p[d] == P_D4) f4 += 2;
            }
            cs_fshape[i] = !five && ((b->rule.forbid_overline && ol) || (b->rule.forbid_44 && f4 >= 2) || (b->rule.forbid_33 && f3 >= 2));
            cs_p4b[i] = cs_fshape[i] ? CS_P4_FBD : (int8_t)g_p4_table[i];
        }
        cs_fshape_rule = rk;
    }
    cs_renju = rule_has_forbidden(&b->rule);
    for (int c = BLACK; c <= WHITE; c++)
        for (int i = 0; i < P_COUNT; i++) cs_ot[c][i] = csp.ot[cs_ln(c, i)];
    if (!cs_lnn[2])
        for (int i = 2; i < CS_MAXMV; i++) cs_lnn[i] = ln_(i);
}

// ---------------------------------------------------------------- 置換表 (§8.3、cs 専用)

typedef struct {
    uint32_t key;    // ハッシュの上位 32 ビット | 1 (0 = 空)
    int16_t value;   // INT16_MIN = なし
    int16_t eval;    // INT16_MIN = なし
    uint16_t mvf;    // (手 + 1) | 境界 << 10
    uint8_t depth;   // ⌊d⌋ + 20 (−20〜235)
    uint8_t gen;
} CsTTEntry;
typedef struct { CsTTEntry e[5]; uint32_t pad; } CsTTBucket;   // 64 バイト

static CsTTBucket *cs_tt;
static size_t cs_tt_mask;
static int cs_tt_mb;
static uint8_t cs_tt_gen;

typedef struct { int hit, value, eval, move, depth, bound; } CsTTE;

static void cs_tt_alloc(void) {
    if (cs_tt && cs_tt_mb == tt_mb) return;
    free(cs_tt);
    size_t n = 1;
    while (n * 2 * sizeof(CsTTBucket) <= (size_t)tt_mb << 20) n *= 2;
    void *p = NULL;
    while (posix_memalign(&p, (size_t)1 << 21, n * sizeof(CsTTBucket)) && n > 1) p = NULL, n /= 2;   // 取れなければ半分にする
    if (!p) abort();
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    madvise(p, n * sizeof(CsTTBucket), MADV_HUGEPAGE);   // 大きなページを頼む (今の置換表と同じ、THINKING_LOG 17.10)
#endif
    memset(p, 0, n * sizeof(CsTTBucket));
    cs_tt = p;
    cs_tt_mask = n - 1;
    cs_tt_mb = tt_mb;
}

static int cs_active;           // いまの規則で cs を使うか
static Rule cs_rule;            // いまの規則 (search_set_rule で受け取る)
static int cs_rule_ok;

// 規則 r でこの芯を使うか。自由 (六以上も勝ち) では前の芯に負けた (THINKING_LOG 16.147)。禁じ手が一部だけの授業の規則は対局で確かめていない
static int cs_wanted(const Rule *r) {
    if (csp.on != 1) return csp.on > 1;
    if (rule_has_forbidden(r)) return r->forbid_33 && r->forbid_44 && r->forbid_overline;   // 連珠
    return r->black_exact_five && r->white_exact_five;                                      // 標準 (ちょうど五)
}

// 使うほうの置換表だけを持つ (両方を持つと max_memory を超える)
static int cs_tt_use(void) {
    if (!cs_active) {
        free(cs_tt);
        cs_tt = NULL;
        return 0;
    }
    free(tt);
    tt = NULL;
    tt_used = 0;
    cs_tt_alloc();
    return 1;
}

// 規則と p_cs から芯を選び、替わったら置換表を用意し直す
static void cs_select(void) {
    int on = cs_rule_ok && cs_wanted(&cs_rule);
    if (on == cs_active) return;
    cs_active = on;
    if (tt || cs_tt) search_warmup();
}

void search_set_rule(const Rule *r) {
    cs_rule = *r;
    cs_rule_ok = 1;
    cs_select();
}

static int cs_set_param(const char *name, long v) {
    int x = (int)v;
#define CSP(n) else if (!strcmp(name, "cs_" #n)) csp.n = x
    if (!strcmp(name, "cs")) {
        csp.on = x;
        cs_select();
    }
    CSP(mc_a); CSP(mc_b);
    CSP(lmr_a); CSP(lmr_b); CSP(r_pv); CSP(r_hist);
    CSP(fut); CSP(fut_d); CSP(fut_c); CSP(r_cx); CSP(r_cq); CSP(fv); CSP(fvr); CSP(fvd); CSP(r_hx); CSP(r_hq); CSP(r_hd); CSP(fut_n); CSP(r_ja); CSP(r_jq); CSP(r_jd);
    CSP(asp_d); CSP(asp_w); CSP(asp_inf);
    CSP(hrange); CSP(ohist); CSP(rp); CSP(rq);
    CSP(ocm); CSP(ow_s); CSP(ow_o);
    CSP(ext5); CSP(ec); CSP(eck); CSP(ecm);
    CSP(cr); CSP(cl); CSP(cm); CSP(rcr); CSP(rcl); CSP(rcm); CSP(vq); CSP(vr); CSP(vl);
    CSP(stop_it); CSP(max_depth);
    else if (!strncmp(name, "cs_ot", 5) && name[5] >= '0' && name[5] <= '9' && atoi(name + 5) < P_COUNT) csp.ot[atoi(name + 5)] = x;
    else return 0;
#undef CSP
    // 0 で割らない。根の窓は必ず開く
    if (csp.r_hist < 1) csp.r_hist = 1;
    if (csp.hrange < 1) csp.hrange = 1;
    if (csp.rp < 1) csp.rp = 1;
    if (csp.eck < 1) csp.eck = 1;
    // 範囲は盤外の番兵の幅まで
    int *w[] = {&csp.cr, &csp.cl, &csp.cm, &csp.rcr, &csp.rcl, &csp.rcm, &csp.vl};
    for (int i = 0; i < 7; i++) *w[i] = *w[i] < 0 ? 0 : *w[i] > PAD ? PAD : *w[i];
    if (csp.asp_w < 1) csp.asp_w = 1;
    return 1;
}

static void cs_tt_clear(void) {
    if (cs_tt) memset(cs_tt, 0, (cs_tt_mask + 1) * sizeof(CsTTBucket));
    cs_tt_gen = 0;
}

static inline void cs_tt_prefetch(uint64_t key) { if (cs_tt) __builtin_prefetch(&cs_tt[key & cs_tt_mask]); }

// 鍵に中身を混ぜる: 2 つのスレッドの書き込みが混ざった入れ物は、鍵が合わず使われない (1 スレッドなら混ぜないのと同じ)
static inline uint32_t cs_tt_mix(const CsTTEntry *e) {
    return ((uint32_t)(uint16_t)e->value << 16 | (uint16_t)e->eval) ^ ((uint32_t)e->mvf << 8 | e->depth) * 0x9E3779B1u;
}

static int cs_tt_probe(uint64_t key, int ply, CsTTE *o) {
    CsTTBucket *bk = &cs_tt[key & cs_tt_mask];
    uint32_t k32 = (uint32_t)(key >> 32) | 1u;
    for (int i = 0; i < 5; i++) {
        CsTTEntry w = bk->e[i], *e = &w;
        if ((w.key ^ cs_tt_mix(e)) != k32) continue;
        if (w.gen != cs_tt_gen) bk->e[i].gen = cs_tt_gen;
        o->hit = 1;
        o->value = e->value == INT16_MIN ? CS_NONE : value_from_tt(e->value, ply);
        o->eval = e->eval == INT16_MIN ? CS_NONE : e->eval;
        o->move = (int)(e->mvf & 0x3FF) - 1;
        o->bound = e->mvf >> 10 & 3;
        o->depth = (int)e->depth - 20;
        return 1;
    }
    o->hit = 0, o->value = CS_NONE, o->eval = CS_NONE, o->move = -1, o->bound = CS_B_NONE, o->depth = CS_DEPTH_MISS;
    return 0;
}

static void cs_tt_store(uint64_t key, int value, int eval, int bound, int move, int depth, int ply) {
    CsTTBucket *bk = &cs_tt[key & cs_tt_mask];
    uint32_t k32 = (uint32_t)(key >> 32) | 1u;
    CsTTEntry *e = NULL, old = {0};
    for (int i = 0; i < 5; i++) {
        old = bk->e[i];     // 検査と読み出しを同じ写しで行う (間に別のスレッドが書いても、別の局面の手を引き継がない)
        if ((old.key ^ cs_tt_mix(&old)) == k32) { e = &bk->e[i]; break; }
    }
    if (depth < -20) depth = -20;
    if (depth > 235) depth = 235;
    if (e) {
        if (bound != CS_B_EXACT && depth + 2 < (int)old.depth - 20) return;
        if (move < 0) move = (int)(old.mvf & 0x3FF) - 1;
    } else {
        int best = 1 << 30;
        for (int i = 0; i < 5; i++) {
            CsTTEntry *x = &bk->e[i];
            int s = ((int)x->depth - 20) - (int)(uint8_t)(cs_tt_gen - x->gen);
            if (s < best) best = s, e = x;
        }
    }
    CsTTEntry w;
    w.value = value == CS_NONE ? INT16_MIN : (int16_t)value_to_tt(value, ply);
    w.eval = eval == CS_NONE ? INT16_MIN : (int16_t)eval;
    w.mvf = (uint16_t)(((move + 1) & 0x3FF) | bound << 10);
    w.depth = (uint8_t)(depth + 20);
    w.gen = cs_tt_gen;
    w.key = k32 ^ cs_tt_mix(&w);
    *e = w;
}

// ---------------------------------------------------------------- 状態

typedef struct {
    int move;           // その節点で打った手 (-1 = なし・根の前)
    int8_t p4[3];       // moveP4[黒]、moveP4[白] (等級 P4')
    int staticEval;     // CS_NONE = 評価がない (T4 の節点・根の前)
    int ext5;           // T5 の延長をした
} CsStack;

typedef struct {
    int pos, score;
    int pass;           // 値を書いた根の読みの番号 (途中で止まった反復用)
    int ub;             // いちばん新しい読みで示された値の上限 (CS_INF = 示されていない、「負けない手が 1 つだけ」用)
    int pv[64], pvlen;
} CsRootMove;

// 2 番目以降で読んだ手の成績: d = 切れた重み (または期待との差の和)、n = 読んだ重み。重みは残りの深さ
typedef struct { float d, n; } CsRec;

typedef struct {
    Ctx *c;
    Board *b;
    CsStack stack[CS_MAXPLY + 12];
    int16_t cm[3][NCELL];       // 応手 [相手の色][相手の直前の升] (-1 = なし)
    int pv[CS_MAXPLY + 2][CS_MAXPLY + 2], pvlen[CS_MAXPLY + 2];
    // 候補の範囲 (§4.1): 各石の周り 7x7 + 直線 4 マスに入る石の数 (差分で持つ)
    uint16_t cnt[NCELL];
    int16_t fb[MAX_MOVES + 16][P4_COUNT];   // [石の数] 禁じ手の形の黒の空点を pat4 の等級ごとに数えた数 (P4' の数 = p4cnt − これ)
    int16_t p43[MAX_MOVES + 16][3];         // [石の数][色] いちばん新しく確かめられた四三の点 (-1 = なし、§4.2)
    int rootgen;            // 1 = 根の候補を並べている (範囲は rcr・rcl・rcm)
    int nonedge;            // 端から 3 マス以上離れた石の数
    uint32_t mark[NCELL], markgen;
    // 根
    CsRootMove root[MAX_MOVES];
    int nroot;
    int rootidx[NCELL];     // 升 → root の番号 (-1 = 根の候補でない)
    uint8_t tried[NCELL];   // 根で読んだ手
    int rootPass;           // 根の読みの番号 (窓の読み直しごとに 1 進む)
    int rootDone;           // 1 回以上の反復を終えた (根の置換表の手に、いま並んでいる根の手の先頭を使う)
    int seldepth;
    // 成績 (1 手の読みの間だけ数え、次の手では 0 から)。[手番の色] の全体、升ごと、升 × 形の組ごと (期待との差)、直前の 2 手からのずれ × 形の組ごと (見積もりとの差)
    float allC[3], allN[3], allR[3];
    CsRec sq[3][NCELL], sh[3][NCELL][256], rel[2][3][16][256];
    int redin;          // 1 = 次に入る節点は、削った読みで来た
    uint64_t pe_hash;   // 削りを決めるために、打った後の節点で先に数えた静的評価
    int pe_val;
    int nofut;          // 1 = 次に入る節点は、見切りの確かめのための読み (その節点では見切らない)
    CsRec ec_th[8192], ec_rl[8192], ec_lo[65536];   // 評価の補正 (案 EC)
    Board work;             // 数を作り直すときの作業用の盤
} CsState;

// 状態はスレッドごとに持つ (分け合うのは置換表だけ)。主スレッドの分だけ静的に置き、補助スレッドの分は使うときに取る
static CsState cs_main_state, *cs_helper_state[MAX_THREADS];
static _Thread_local CsState *cs_cur;
#define cs (*cs_cur)

// 4 方向の並びと向き (§4.2・§4.3): 右、下、右上、右下。+ が「前」、− が「後ろ」。CS_DIDX は線の形の番号 (DIR_OFFSET の番号)
static const int CS_DIR[4] = {1, STRIDE, 1 - STRIDE, 1 + STRIDE};
static const int CS_DIDX[4] = {0, 1, 3, 2};

static int cs_offc[124], cs_noffc, cs_offr[124], cs_noffr;
static int cs_offvcf[124], cs_noffvcf;
static int cs_offs_key = -1;     // いまの表を作ったときの範囲

// 半径 r の正方形 + 8 方向に l マスの直線。dy の昇順、同じ dy は dx の昇順
static int cs_offs_make(int *out, int r, int l) {
    int n = 0;
    for (int dy = -PAD; dy <= PAD; dy++)
        for (int dx = -PAD; dx <= PAD; dx++) {
            if (!dx && !dy) continue;
            int ax = abs(dx), ay = abs(dy), m = ax > ay ? ax : ay;
            int line = dx == 0 || dy == 0 || ax == ay;
            if (m <= r || (line && m <= l)) out[n++] = dy * STRIDE + dx;
        }
    return n;
}

#ifdef CS_RSTAT
static void rs_dump(void);
#endif
static void cs_offsets_init(void) {
    int key = ((((csp.cr * 16 + csp.cl) * 16 + (csp.vr > PAD ? 15 : csp.vr)) * 16 + csp.vl) * 16 + csp.rcr) * 16 + csp.rcl;
    if (cs_offs_key == key) return;
    cs_noffc = cs_offs_make(cs_offc, csp.cr, csp.cl);
    cs_noffr = cs_offs_make(cs_offr, csp.rcr, csp.rcl);
    cs_noffvcf = cs_offs_make(cs_offvcf, csp.vr > PAD ? PAD : csp.vr, csp.vl);
    cs_offs_key = key;
#ifdef CS_RSTAT
    static int reg;
    if (!reg) reg = 1, atexit(rs_dump);
#endif
}

static inline int cs_edge_far(const Board *b, int p) {
    int x = pos_x(p), y = pos_y(p);
    return x > 2 && y > 2 && x < b->size - 3 && y < b->size - 3;
}

static inline void cs_cnt_add(int p, int delta) {
    for (int i = 0; i < cs_noffc; i++) cs.cnt[p + cs_offc[i]] += (uint16_t)delta;
}

// 着手の後に、禁じ手の形の黒の空点の数を差分で直す (変わった空点は盤の取り消しの記録にある。石のあるマスの pidx は置く前のまま)
static inline void cs_fb_update(const Board *b) {
    if (!cs_renju) return;
    int n = b->nmoves;
    int16_t *f = cs.fb[n];
    memcpy(f, cs.fb[n - 1], sizeof cs.fb[0]);
    int i0 = b->pidx[BLACK][b->moves[n - 1]];
    if (cs_fshape[i0]) f[g_p4_table[i0]]--;
    for (int i = b->undo_mark[n - 1]; i < b->nundo; i++) {
        int o = b->undo[i].ib, w = b->pidx[BLACK][b->undo[i].qd >> 2];
        if (o == w) continue;
        if (cs_fshape[o]) f[g_p4_table[o]]--;
        if (cs_fshape[w]) f[g_p4_table[w]]++;
    }
}
static inline int cs_p4(const Board *b, int c, int x) {   // 形の等級 P4' (§0)
    return c == BLACK ? cs_p4b[b->pidx[BLACK][x]] : b->pat4[WHITE][x];
}
static inline int cs_n(const Board *b, int c, int k) {    // 等級 P4' が k の空点の数
    return b->p4cnt[c][k] - (c == BLACK ? cs.fb[b->nmoves][k] : 0);
}

// 着手の後の、手数ごとに持つ数 (禁じ手の形の数と、色ごとの四三の点)
static inline void cs_after_put(const Board *b) {
    cs_fb_update(b);
    int n = b->nmoves, m = b->moves[n - 1];
    for (int c = BLACK; c <= WHITE; c++) {
        int t = cs.p43[n - 1][c];
        if (cs_n(b, c, P4_BLOCK4_FLEX3))
            for (int k = -5; k <= 5; k++) {
                if (!k) continue;
                for (int i = 0; i < 4; i++) {
                    int q = m + k * CS_DIR[i];
                    if (b->cell[q] == EMPTY && cs_p4(b, c, q) == P4_BLOCK4_FLEX3) t = q;
                }
            }
        cs.p43[n][c] = (int16_t)t;
    }
}
// 調べるために仮に置く (候補の数は直さない)。board_undo で戻す
static inline void cs_put(Board *b, int m, int color) {
    board_move_color(b, m, color);
    cs_after_put(b);
}

static inline void cs_do_move(Board *b, int m) {
    board_move(b, m);
    cs_after_put(b);
    cs_cnt_add(m, +1);
    cs.nonedge += cs_edge_far(b, m);
}

static inline void cs_undo_move(Board *b) {
    int m = b->moves[b->nmoves - 1];
    cs.nonedge -= cs_edge_far(b, m);
    cs_cnt_add(m, -1);
    board_undo(b);
}

static void cs_cnt_rebuild(const Board *b) {
    memset(cs.cnt, 0, sizeof cs.cnt);
    cs.nonedge = 0;
    for (int p = 0; p < NCELL; p++)
        if (b->cell[p] == BLACK || b->cell[p] == WHITE) cs_cnt_add(p, +1), cs.nonedge += cs_edge_far(b, p);
    memset(cs.fb, 0, sizeof cs.fb);
    cs.p43[0][BLACK] = cs.p43[0][WHITE] = -1;
    if (b->nmoves > 0) {
        // 局面の写しを初手から並べ直して、手数ごとの数を作る
        // 作業用の盤はスレッドごと (共有の static にすると、同時に始めた補助スレッドが壊し合う)
        Board *t = &cs.work;
        *t = *b;
        while (t->nmoves > 0) board_undo(t);
        for (int i = 0; i < b->nmoves; i++) cs_put(t, b->moves[i], b->cell[b->moves[i]]);
    }
}

// 候補の空点を番地の昇順に out へ (§4.1)
static int cs_candidates(const Board *b, int *out) {
    int n = 0;
    if (b->nmoves == 0) return 0;
    if (cs.nonedge == 0) {
        // 端の近くの石しかない: 各石の周り 9x9 (範囲は石を囲む長方形を 4 マス広げた所)
        int x0, x1, y0, y1;
        board_area(b, 4, &x0, &x1, &y0, &y1);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                int q = to_pos(x, y);
                if (b->cell[q] != EMPTY) continue;
                int ok = 0;
                for (int dy = -4; dy <= 4 && !ok; dy++)
                    for (int dx = -4; dx <= 4 && !ok; dx++) {
                        int c = b->cell[q + dy * STRIDE + dx];
                        ok = c == BLACK || c == WHITE;
                    }
                if (ok) out[n++] = q;
            }
        return n;
    }
    int x0, x1, y0, y1;
    if (cs.rootgen) {
        board_area(b, csp.rcm, &x0, &x1, &y0, &y1);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                int q = to_pos(x, y);
                if (b->cell[q] != EMPTY) continue;
                for (int i = 0; i < cs_noffr; i++) {
                    int c = b->cell[q + cs_offr[i]];
                    if (c == BLACK || c == WHITE) { out[n++] = q; break; }
                }
            }
        return n;
    }
    board_area(b, csp.cm, &x0, &x1, &y0, &y1);
    for (int y = y0; y <= y1; y++) {
        int q = to_pos(x0, y);
        for (int x = x0; x <= x1; x++, q++)
            if (b->cell[q] == EMPTY && cs.cnt[q]) out[n++] = q;
    }
    return n;
}

// ---------------------------------------------------------------- 盤の述語

static inline int cs_forbidden(Board *b, int x) {   // 黒が x に打つと本当の禁じ手
    return cs_renju && cs_fshape[b->pidx[BLACK][x]] && board_is_forbidden(b, x);
}
static inline int cs_fbd(Board *b, int x) {         // 偽の禁じ手 (§0)
    return cs_renju && cs_fshape[b->pidx[BLACK][x]] && !board_is_forbidden(b, x);
}
static inline int cs_n4(const Board *b, int c) { return cs_n(b, c, P4_BLOCK4) + cs_n(b, c, P4_BLOCK4_PLUS) + cs_n(b, c, P4_BLOCK4_FLEX3); }
// 四の手: 等級が B4 以上、または黒の禁じ手の形でどれかの線が四 (受けの段の生成だけで使う)
static inline int cs_fourish(const Board *b, int c, int x) {
    int k = cs_p4(b, c, x);
    if (k != CS_P4_FBD) return k >= P4_BLOCK4;
    const uint8_t *p = b->pat[c][x];
    return cs_ln(c, p[0]) >= P_B4 || cs_ln(c, p[1]) >= P_B4 || cs_ln(c, p[2]) >= P_B4 || cs_ln(c, p[3]) >= P_B4;
}
static inline int cs_restricted(int color) { return cs_renju && color == BLACK; }

// 葉の評価 (§1): 今の局面と 1 手前の局面の、手番から見た空点の値の差の平均 (単位 U)
static inline int cs_eval(const Board *b) {
    int S = board_side(b), O = opp_color(S);
    int64_t cur = (int64_t)b->vsum[S] - b->vsum[O], prev = cur;
    if (b->nmoves > 0) {
        const int32_t *v = b->sums_before[b->nmoves - 1].vsum;
        prev = (int64_t)v[S] - v[O];
    }
    int64_t v = (cur + prev) / 2;
    if (v > CS_EV_MAX) v = CS_EV_MAX;
    if (v < -CS_EV_MAX) v = -CS_EV_MAX;
    return (int)v;
}

// 相手 O の本当の四三の点 (§4.2)。なければ -1。見るのは覚えた点 (いまも四三なら) か、番地の昇順で最初の点の 1 つだけ
static int cs_real43(Board *b, int O) {
    if (!cs_n(b, O, P4_BLOCK4_FLEX3)) return -1;
    int t = cs.p43[b->nmoves][O];
    if (t < 0 || b->cell[t] != EMPTY || cs_p4(b, O, t) != P4_BLOCK4_FLEX3) {
        int cand[CS_MAXMV], n = cs_candidates(b, cand);
        t = -1;
        for (int i = 0; i < n && t < 0; i++)
            if (cs_p4(b, O, cand[i]) == P4_BLOCK4_FLEX3) t = cand[i];
    }
    if (t < 0 || !cs_restricted(O)) return t;
    cs_put(b, t, O);
    int ok = cs_n(b, O, P4_FLEX4) > 0;
    board_undo(b);
    return ok ? t : -1;
}

// ---------------------------------------------------------------- すぐの勝ち負けの判定 (§8.1)

static int cs_quick(Board *b, int ply, int beta) {
    int S = board_side(b), O = opp_color(S);
    if (b->p4cnt[S][P4_FIVE]) return cs_mate_in(ply + 1);
    if (b->p4cnt[O][P4_FIVE] == 1) return 0;
    if (b->p4cnt[O][P4_FIVE] >= 2) return cs_mated_in(ply + 2);
    if (cs_n(b, S, P4_FLEX4)) return cs_mate_in(ply + 3);
    if (cs_mate_in(ply + 5) < beta) return 0;
    int ofours = cs_n4(b, O);
    if (cs_n(b, S, P4_BLOCK4_FLEX3)) {
        // 相手に四の手がなければ勝ち (連珠の黒はいつも)。そうでなければ仮に打って確かめる
        if (ofours == 0 && !(cs_renju && S == BLACK)) return cs_mate_in(ply + 5);
        int cand[CS_MAXMV], n = cs_candidates(b, cand);
        for (int i = 0; i < n; i++) {
            int t = cand[i];
            if (cs_p4(b, S, t) != P4_BLOCK4_FLEX3) continue;
            cs_put(b, t, S);
            int q = find_on_lines(b, t, S, P4_FIVE, 0);
            int ok = q >= 0 && cs_n(b, S, P4_FLEX4) > 0 && cs_p4(b, O, q) < P4_BLOCK4 && !(O == BLACK && cs_fbd(b, q));
            board_undo(b);
            if (ok) return cs_mate_in(ply + 5);
        }
    }
    // 三三: 黒に禁じ手のあるルールの黒では勝ちにならない
    if (!cs_restricted(S) && cs_n(b, S, P4_FLEX3_2X) && ofours == 0 && !cs_n(b, O, P4_FLEX4)) return cs_mate_in(ply + 5);
    return 0;
}

// ---------------------------------------------------------------- 受けの生成 (§4.3)

static inline void cs_add(int *out, int *n, int q) {
    if (cs.mark[q] == cs.markgen) return;
    cs.mark[q] = cs.markgen;
    out[(*n)++] = q;
}

// 達四の点を生んだ手 A: O の達四の点の数が 0 から正になった最後の手 (どちらの色の手でも)。なければ -1
static int cs_f4_origin(const Board *b, int O) {
    for (int i = b->nmoves; i > 0; i--) {
        int n = b->sums_before[i - 1].p4cnt[O][P4_FLEX4] - (O == BLACK ? cs.fb[i - 1][P4_FLEX4] : 0);
        if (n == 0) return b->moves[i - 1];
    }
    return -1;
}

// 空点 x に c が打ったときの線の形 (i は CS_DIR の番号)
static inline int cs_shape(const Board *b, int c, int x, int i) { return cs_ln(c, b->pat[c][x][CS_DIDX[i]]); }

// p から off の向きに、色 c の続いた石を越えた最初の空点 (max マスまで)。なければ -1。*passed = 越えた石の数
static inline int cs_beyond(const Board *b, int p, int off, int c, int max, int *passed) {
    int k = 1, q = -1;
    for (; k <= max; k++) {
        int r = p + k * off;
        if (b->cell[r] == c) continue;
        if (b->cell[r] == EMPTY) q = r;
        break;
    }
    *passed = k - 1;
    return q;
}

// 線 i の上の達四の点 f への受け: f と両隣の空点。隣も同じ線の達四の点なら f とその隣だけ
static void cs_def_line(Board *b, int O, int f, int i, int *out, int *n) {
    int x, e[2] = {cs_beyond(b, f, -CS_DIR[i], O, 4, &x), cs_beyond(b, f, CS_DIR[i], O, 4, &x)};
    cs_add(out, n, f);
    for (int j = 0; j < 2; j++)
        if (e[j] >= 0 && cs_shape(b, O, e[j], i) == P_F4 && !(cs_restricted(O) && cs_forbidden(b, e[j]))) {
            cs_add(out, n, e[j]);
            return;
        }
    for (int j = 0; j < 2; j++)
        if (e[j] >= 0) cs_add(out, n, e[j]);
}

// (a) A から off の向きに 4 マスまで (O の石も空点も越える)、線の形も等級も達四の最初の空点
static int cs_find_f4(const Board *b, int O, int A, int i, int off) {
    for (int k = 1; k <= 4; k++) {
        int f = A + k * off;
        if (b->cell[f] == O) continue;
        if (b->cell[f] != EMPTY) return -1;
        if (cs_shape(b, O, f, i) == P_F4 && cs_p4(b, O, f) == P4_FLEX4) return f;
    }
    return -1;
}

// (b) A から止め三の線を歩いて達四の点を探す。後ろは 4 マスまでで条件に合わない空点は 1 つだけ越え、前は残りの歩数まで (空点はいくつでも越える)
static int cs_find_44(const Board *b, int O, int A, int i) {
    int left = 4;
    for (int sg = -1; sg <= 1; sg += 2) {
        int max = left, skips = sg < 0 ? 1 : 4;
        for (int k = 1; k <= max; k++) {
            int f = A + k * sg * CS_DIR[i];
            if (b->cell[f] != O) {
                if (b->cell[f] != EMPTY) break;
                if (cs_p4(b, O, f) >= P4_FLEX4 && cs_shape(b, O, f, i) >= P_B4) return f;
                if (skips-- <= 0) break;
            }
            left--;
        }
    }
    return -1;
}

// 達四の受けの点 (自分の四の手を除く前)
static int cs_def_f4_raw(Board *b, int O, int *out) {
    int n = 0, A = cs_f4_origin(b, O);
    if (A >= 0) {
        // 石のあるマスの形は置く前のまま = A が空のときの形
        int nline = 0, lf = -1, li = 0;
        for (int i = 0; i < 4; i++) {
            if (cs_shape(b, O, A, i) != P_F3) continue;
            int f = cs_find_f4(b, O, A, i, -CS_DIR[i]);
            if (f < 0) f = cs_find_f4(b, O, A, i, CS_DIR[i]);
            if (f >= 0) nline++, lf = f, li = i;
        }
        if (nline >= 2) return 0;
        if (nline == 1) { cs_def_line(b, O, lf, li, out, &n); return n; }
        for (int i = 0; i < 4; i++) {
            if (cs_shape(b, O, A, i) != P_B3) continue;
            int f = cs_find_44(b, O, A, i);
            if (f < 0) continue;
            if (cs_shape(b, O, f, i) == P_F4) { cs_def_line(b, O, f, i, out, &n); return n; }
            cs_add(out, &n, f);
            for (int j = 0; j < 4; j++) {
                int passed, x;
                int e0 = cs_beyond(b, f, -CS_DIR[j], O, 4, &passed);
                int e1 = cs_beyond(b, f, CS_DIR[j], O, 4 - passed, &x);
                if (e0 >= 0 && cs_shape(b, O, e0, j) >= P_B4) cs_add(out, &n, e0);
                if (e1 >= 0 && cs_shape(b, O, e1, j) >= P_B4) cs_add(out, &n, e1);
            }
            return n;
        }
    }
    int cand[CS_MAXMV], nc = cs_candidates(b, cand);
    for (int i = 0; i < nc; i++)
        if (cs_fourish(b, O, cand[i])) cs_add(out, &n, cand[i]);
    return n;
}

static int cs_drop_fours(const Board *b, int S, int *out, int n) {
    int m = 0;
    for (int i = 0; i < n; i++)
        if (!cs_fourish(b, S, out[i])) out[m++] = out[i];
    return m;
}

static int cs_def_f4(Board *b, int S, int O, int *out) {
    cs.markgen++;
    return cs_drop_fours(b, S, out, cs_def_f4_raw(b, O, out));
}

// 四三の受け。*empty = 1 なら受けがない (普通の段へ)
static int cs_def_43(Board *b, int S, int O, int t, int *out, int *empty) {
    int n = 0, nq = 0, q0[4], pt[4];
    uint8_t is[4][2][5] = {{{0}}};   // [線][後ろ/前][距離] 三の受けの点
    *empty = 0;
    cs.markgen++;
    cs_add(out, &n, t);
    for (int i = 0; i < 4; i++) {
        pt[i] = cs_shape(b, O, t, i);
        if (pt[i] != P_F3) continue;
        // 守りの石を置くと t の線の形が活三より下がる空点だけが受け
        int d = CS_DIDX[i], flip = CS_DIR[i] == DIR_OFFSET[d] ? 1 : -1;
        uint32_t key = board_key(b, t, d);
        for (int sd = 0; sd < 2; sd++)
            for (int k = 1; k <= 4; k++) {
                int o = sd ? k : -k, q = t + o * CS_DIR[i];
                if (b->cell[q] != EMPTY) continue;
                if (cs_ln(O, pattern_of(O, key | (uint32_t)S << (2 * key_slot(o * flip)))) >= P_F3) continue;
                cs_add(out, &n, q);
                is[i][sd][k] = 1;
            }
    }
    cs_put(b, t, O);
    for (int i = 0; i < 4; i++) {
        if (pt[i] == P_F3 && cs_restricted(O)) {
            // 片側の受けの点に黒の本当の禁じ手があれば、反対側の外の空点 (受けの点の後に初めて出る、受けでない空点。4 マスまで) も受け
            for (int sd = 0; sd < 2; sd++) {
                int so = sd ? CS_DIR[i] : -CS_DIR[i], bad = 0, e = -1, seen = 0;
                for (int k = 1; k <= 4 && !bad; k++) bad = is[i][sd][k] && cs_forbidden(b, t + k * so);
                for (int k = 1; k <= 4 && bad; k++) {
                    if (is[i][!sd][k]) seen = 1;
                    else if (seen && b->cell[t - k * so] == EMPTY) e = t - k * so, seen = 0;
                }
                if (e >= 0) cs_add(out, &n, e);
            }
        } else if (pt[i] == P_B4) {
            for (int k = -4; k <= 4; k++) {
                int q = t + k * CS_DIR[i];
                if (k && b->cell[q] == EMPTY && b->pat[O][q][CS_DIDX[i]] == P_F5) { q0[nq++] = q; break; }
            }
        }
    }
    board_undo(b);
    // 四を止める点 q0。ここから先の自分の形は t を置く前の盤で見る
    for (int h = 0; h < nq; h++) {
        int q = q0[h], kq = cs_p4(b, S, q);
        if (kq >= P4_BLOCK4) { *empty = 1; return 0; }
        cs_add(out, &n, q);
        // q から 8 方向に、自分の石を越えながら、止め三以上を作れる空点が続く間 (q が禁じ手の形なら空点が続く間ずっと)
        for (int i = 0; i < 4; i++)
            for (int sg = -1; sg <= 1; sg += 2)
                for (int j = 1; j <= 4; j++) {
                    int r = q + j * sg * CS_DIR[i];
                    if (b->cell[r] == S) continue;
                    if (b->cell[r] != EMPTY || (kq != CS_P4_FBD && cs_shape(b, S, r, i) < P_B3)) break;
                    cs_add(out, &n, r);
                }
    }
    n = cs_drop_fours(b, S, out, n);
    *empty = n == 0;
    return n;
}

// ---------------------------------------------------------------- 並べ方と取り出し (§4)

static inline int cs_table_score(const Board *b, int S, int O, int x) {
    const uint8_t *ps = b->pat[S][x], *po = b->pat[O][x];
    int ls = cs_ot[S][ps[0]] + cs_ot[S][ps[1]] + cs_ot[S][ps[2]] + cs_ot[S][ps[3]];
    int lo = cs_ot[O][po[0]] + cs_ot[O][po[1]] + cs_ot[O][po[2]] + cs_ot[O][po[3]];
    return csp.ow_s * ls + csp.ow_o * lo;
}

enum { CS_ST_T5, CS_ST_F4, CS_ST_43, CS_ST_NORMAL };

static inline int cs_hval(const Board *b, int S, int x, int ps, int po);

typedef struct {
    int stage;      // CS_ST_*
    int tt;         // 最初に返す置換表の手 (-1 = なし)
    int ttdone, gen;
    int n, i;
    int key[CS_MAXMV];   // 点 << 10 | (1023 − 番地)
    int t43;        // 四三の点
    int prev;       // 直前の手 (応手の加点)
    int vcf;        // 1 = VCF の攻めの節点の取り出し (§4.5)
    int vthr;       // VCF: 四の等級の下限
} CsPicker;

static inline int cs_key(int score, int pos) {
    if (score > 32767) score = 32767;
    if (score < -32768) score = -32768;
    return score * 1024 + (1023 - pos);
}
static inline int cs_key_pos(int key) { return 1023 - (key & 1023); }

// 普通の節点の段を決める (§4.2)。T5 / T4 は呼び出し側が求めたもの
static void cs_pick_init(CsPicker *pk, Board *b, int ttm, int t5, int oppf4, int prev) {
    int S = board_side(b), O = opp_color(S);
    pk->vcf = 0, pk->ttdone = 0, pk->gen = 0, pk->n = pk->i = 0, pk->prev = prev, pk->t43 = -1;
    if (ttm >= 0 && b->cell[ttm] != EMPTY) ttm = -1;
    if (t5) {
        // 置換表の手が相手の五の点そのものなら置換表の手として先に返す (禁じ手は調べない、§4.2)
        pk->stage = CS_ST_T5;
        if (ttm >= 0 && ttm != find_unique_cell(b, O, P4_FIVE)) ttm = -1;
    }
    else if (oppf4) {
        pk->stage = CS_ST_F4;
        if (ttm >= 0 && !(cs_p4(b, BLACK, ttm) >= P4_BLOCK4 || cs_p4(b, WHITE, ttm) >= P4_BLOCK4 || cs_p4(b, BLACK, ttm) == CS_P4_FBD)) ttm = -1;
    } else if ((pk->t43 = cs_real43(b, O)) >= 0) pk->stage = CS_ST_43;
    else pk->stage = CS_ST_NORMAL;
    pk->tt = ttm;
}

static void cs_pick_gen(CsPicker *pk, Board *b) {
    int S = board_side(b), O = opp_color(S);
    int list[CS_MAXMV], n = 0;
    pk->gen = 1;
    if (pk->stage == CS_ST_T5) {
        int q = find_unique_cell(b, O, P4_FIVE);
        if (q == pk->tt) return;
        list[n++] = q;
    } else {
        int cmv = pk->prev >= 0 ? cs.cm[O][pk->prev] : -1;
        if (pk->stage == CS_ST_43) {
            int empty;
            n = cs_def_43(b, S, O, pk->t43, list, &empty);
            if (empty) pk->stage = CS_ST_NORMAL, n = 0;
        } else if (pk->stage == CS_ST_F4) {
            n = cs_def_f4(b, S, O, list);
        }
        if (pk->stage == CS_ST_NORMAL) {
            n = cs_candidates(b, list);
        } else {
            // 自分の四の手 (受けと重なる点は受けの側から除いてある)
            int cand[CS_MAXMV], nc = cs_candidates(b, cand);
            for (int i = 0; i < nc; i++)
                if (cs_fourish(b, S, cand[i])) list[n++] = cand[i];
        }
        int k = 0;
        for (int i = 0; i < n; i++) {
            int x = list[i];
            if (x == pk->tt) continue;
            int s = cs_table_score(b, S, O, x) + csp.ohist * cs_hval(b, S, x, cs_p4(b, S, x), cs_p4(b, O, x)) / csp.hrange;
            if (x == cmv) s += csp.ocm;
            pk->key[k++] = cs_key(s, x);
        }
        pk->n = k;
        return;
    }
    pk->key[0] = cs_key(0, list[0]);
    pk->n = 1;
}

// VCF の攻めの節点の取り出し (§4.5)
static void cs_pick_init_vcf(CsPicker *pk, Board *b, int ttm, double d, int s2p4, int s4p4) {
    int S = board_side(b), O = opp_color(S);
    pk->vcf = 1, pk->ttdone = 0, pk->gen = 0, pk->n = pk->i = 0, pk->prev = -1, pk->t43 = -1;
    if (b->p4cnt[O][P4_FIVE]) {
        pk->stage = CS_ST_T5;
        pk->tt = ttm >= 0 && ttm == find_unique_cell(b, O, P4_FIVE) ? ttm : -1;
        return;
    }
    pk->stage = CS_ST_NORMAL;
    if (ttm >= 0 && (b->cell[ttm] != EMPTY || cs_p4(b, S, ttm) < P4_BLOCK4)) ttm = -1;
    pk->tt = ttm;
    int plain = d >= -1 || (s2p4 >= P4_BLOCK4_PLUS && s4p4 >= P4_BLOCK4_PLUS);
    pk->vthr = plain ? P4_BLOCK4 : P4_BLOCK4_PLUS;
}

static void cs_pick_gen_vcf(CsPicker *pk, Board *b) {
    int S = board_side(b), O = opp_color(S);
    pk->gen = 1;
    if (pk->stage == CS_ST_T5) {
        int q = find_unique_cell(b, O, P4_FIVE);
        if (q != pk->tt) pk->key[0] = cs_key(0, q), pk->n = 1;
        return;
    }
    int have = 0;
    for (int k = pk->vthr; k <= P4_FLEX4; k++) have += cs_n(b, S, k);
    if (!have) return;
    int last = -1;
    for (int i = b->nmoves - 1; i >= 0; i--)
        if (b->cell[b->moves[i]] == S) { last = b->moves[i]; break; }
    if (last < 0) return;
    int k = 0;
    if (csp.vr > PAD) {
        for (int y = 0; y < b->size; y++)
            for (int x = to_pos(0, y), e = x + b->size; x < e; x++)
                if (b->cell[x] == EMPTY && cs_p4(b, S, x) >= pk->vthr && x != pk->tt) pk->key[k++] = cs_key(cs_table_score(b, S, O, x), x);
        pk->n = k;
        return;
    }
    for (int i = 0; i < cs_noffvcf; i++) {
        int x = last + cs_offvcf[i];
        if (b->cell[x] != EMPTY || cs_p4(b, S, x) < pk->vthr || x == pk->tt) continue;
        if (csp.vq && cs_p4(b, S, x) == P4_BLOCK4 && (abs(pos_x(x) - pos_x(last)) > csp.vr || abs(pos_y(x) - pos_y(last)) > csp.vr)) continue;
        pk->key[k++] = cs_key(cs_table_score(b, S, O, x), x);
    }
    pk->n = k;
}

// 次の手 (-1 = 終わり)。黒番は本当の禁じ手を除く (置換表の手と VCF の攻めは除かない)
static int cs_next(CsPicker *pk, Board *b) {
    if (!pk->ttdone) {
        pk->ttdone = 1;
        if (pk->tt >= 0) return pk->tt;
    }
    if (!pk->gen) {
        if (pk->vcf) cs_pick_gen_vcf(pk, b);
        else cs_pick_gen(pk, b);
    }
    int S = board_side(b);
    while (pk->i < pk->n) {
        int bi = pk->i, bk = pk->key[bi];
        for (int j = pk->i + 1; j < pk->n; j++)
            if (pk->key[j] > bk) bk = pk->key[j], bi = j;
        pk->key[bi] = pk->key[pk->i];
        pk->key[pk->i++] = bk;
        int x = cs_key_pos(bk);
        if (!pk->vcf && cs_restricted(S) && cs_forbidden(b, x)) continue;
        if (pk->vcf && pk->stage == CS_ST_T5 && cs_restricted(S) && cs_forbidden(b, x)) continue;
        return x;
    }
    return -1;
}

// 根: 取り出しの順に根の候補だけを返し、取り出しが生成しなかった根の候補は最後に根の並びの順に返す
static int cs_next_root(CsPicker *pk, Board *b) {
    int m;
    while ((m = cs_next(pk, b)) >= 0)
        if (cs.rootidx[m] >= 0 && !cs.tried[m]) { cs.tried[m] = 1; return m; }
    for (int i = 0; i < cs.nroot; i++)
        if (!cs.tried[cs.root[i].pos]) { cs.tried[cs.root[i].pos] = 1; return cs.root[i].pos; }
    return -1;
}

// ---------------------------------------------------------------- 手の成績 (THINKING_LOG 16.145 案 RH・RP、16.146 案 RQ)
//
// 成績 = 手が 2 番目以降に読まれたとき、beta を超えて切った割合。先頭の手は数えない (置換表の手などが先頭に来るので、並べ方の良し悪しが混ざるため)。
// 升ごとの割合を、その升に打つと両者にできる形の組ごとの割合で直し、さらに直前の 2 手からの位置のずれ × 形の組ごとの割合で直す。
// 数えが少ない間は、それぞれ 1 段粗い見積もりに寄せる。1 手の読みの間だけ数え、保存しない。

static inline int cs_shape2(int ps, int po) { return (ps & 15) << 4 | (po & 15); }   // 自分と相手の形の等級の組

// 手 y から升 x へのずれの組 (対称をまとめて 14 通り、4 を超えて離れていれば 15)
static uint8_t cs_relt[2 * NCELL];     // 番地の差で引く (行の長さが 30 あるので、4 以内のずれは差から 1 通りに決まる)
static void cs_rel_init(void) {
    for (int k = -NCELL + 1; k < NCELL; k++) {
        int best = 15;
        for (int dy = -4; dy <= 4; dy++) {
            int dx = k - dy * STRIDE, a = abs(dx) > abs(dy) ? abs(dx) : abs(dy), c = abs(dx) > abs(dy) ? abs(dy) : abs(dx);
            if (abs(dx) <= 4 && a) best = a * (a + 1) / 2 + c - 1;
        }
        cs_relt[k + NCELL] = (uint8_t)best;
    }
}

// 直前の手 (j = 0) と 2 手前の手 (j = 1) からのずれの成績の置き場所
static inline CsRec *cs_rel(const Board *b, int j, int S, int x, int q) { return &cs.rel[j][S][cs_relt[x - b->moves[b->nmoves - 1 - j] + NCELL]][q]; }

// 升 x・形の組 q の手が切れる割合と、全体の割合 all との差: 升と形からの見積もり
static inline float cs_rate(int S, int x, int q, float all) {
    const CsRec *s = &cs.sq[S][x], *h = &cs.sh[S][x][q];
    float r = (s->d + 64 * all) / (s->n + 64) - all;
    return (h->d + csp.rp * r) / (h->n + csp.rp);
}
// それに足す、直前の 2 手からのずれの分
static inline float cs_rate_rel(const Board *b, int S, int x, int q) {
    float r = 0;
    for (int j = 0; csp.rq && j < 2 && j < b->nmoves; j++) {
        const CsRec *k = cs_rel(b, j, S, x, q);
        r += k->d / (k->n + 64);
    }
    return r;
}

// 成績の点 (−hrange〜hrange): 全体の割合からの差を、上は 1 まで、下は 0 までの幅で割る
static inline int cs_hval(const Board *b, int S, int x, int ps, int po) {
    int q = cs_shape2(ps, po);
    float all = cs.allR[S], r = cs_rate(S, x, q, all) + cs_rate_rel(b, S, x, q);
    r = csp.hrange * r / (r > 0 ? 1.0001f - all : all + 1e-4f);
    return r > csp.hrange ? csp.hrange : r < -csp.hrange ? -csp.hrange : (int)r;
}

// 切れた節点で、読んだ手 tried の n 手 (最後が切った手) を重み w で数える
static void cs_record(const Board *b, int S, int O, const int16_t *tried, int n, float w) {
    float all = (cs.allC[S] + 1) / (cs.allN[S] + 4);
    for (int i = 1; i < n; i++) {
        int x = tried[i], q = cs_shape2(cs_p4(b, S, x), cs_p4(b, O, x));
        float hit = i == n - 1 ? w : 0;
        if (csp.rq) {
            float t = hit - w * (all + cs_rate(S, x, q, all) + cs_rate_rel(b, S, x, q));
            for (int j = 0; j < 2 && j < b->nmoves; j++) {
                CsRec *k = cs_rel(b, j, S, x, q);
                k->d += t, k->n += w;
            }
        }
        cs.sq[S][x].n += w, cs.sq[S][x].d += hit;
        cs.sh[S][x][q].n += w, cs.sh[S][x][q].d += hit - w * all;
    }
    cs.allN[S] += w * (n - 1), cs.allC[S] += w;
    cs.allR[S] = cs.allC[S] / (cs.allN[S] + 1e-6f);
}

// ---------------------------------------------------------------- 読み筋

static inline void cs_pv_update(int ply, int m) {
    cs.pv[ply][0] = m;
    int n = cs.pvlen[ply + 1];
    if (n > CS_MAXPLY - ply) n = CS_MAXPLY - ply;
    memcpy(&cs.pv[ply][1], cs.pv[ply + 1], sizeof(int) * n);
    cs.pvlen[ply] = n + 1;
}

// ---------------------------------------------------------------- VCF の読み (§7)

// ---------------------------------------------------------------- 評価の補正 (案 EC)

static inline int ec_b4(int x) { return x > 5 ? 3 : (x + 1) / 2; }
// 3 つの組の番地 (使わない組は触らない)
static inline void ec_keys(const Board *b, const CsStack *ss, uint32_t *k) {
    int S = board_side(b), O = opp_color(S);
    const __typeof__(b->p4cnt[0][0]) *s = b->p4cnt[S], *o = b->p4cnt[O];
    int m1 = ss[-1].move > 0 ? ss[-1].move : 0, m2 = ss[-2].move > 0 ? ss[-2].move : 0;
    uint32_t sd = S == WHITE;
#define EC3(p) (p[P4_FLEX3] + p[P4_FLEX3_PLUS] + p[P4_FLEX3_2X])
#define EC4(p) (p[P4_BLOCK4] + p[P4_BLOCK4_PLUS])
#define EC43(p) (p[P4_BLOCK4_FLEX3] > 3 ? 3 : p[P4_BLOCK4_FLEX3])
    k[0] = sd | ec_b4(EC3(s)) << 1 | ec_b4(EC3(o)) << 3 | ec_b4(EC4(s)) << 5 | ec_b4(EC4(o)) << 7 | EC43(s) << 9 | EC43(o) << 11;
    k[1] = sd | (uint32_t)cs_relt[m1 - m2 + NCELL] << 1 | (uint32_t)(ss[-1].p4[O] & 15) << 5 | (uint32_t)(ss[-1].p4[S] & 15) << 9;
    if (csp.ec & 4) {
        uint32_t g = 0;
        for (int dy = -STRIDE; dy <= STRIDE; dy += STRIDE)
            for (int dx = -1; dx <= 1; dx++) g = g << 2 | (m1 + dy + dx >= 0 && m1 + dy + dx < NCELL ? b->cell[m1 + dy + dx] & 3 : 3);
        k[2] = (uint32_t)((((uint64_t)g << 11 | (uint32_t)m1 << 1 | sd) * 0x9E3779B97F4A7C15ull) >> 48);
    }
}
static inline float ec_sum(const uint32_t *k, float *part) {
    float c = 0;
    const CsRec *r;
    if (csp.ec & 1) r = &cs.ec_th[k[0]], c += r->d / (r->n + csp.eck);
    part[0] = c;
    if (csp.ec & 2) r = &cs.ec_rl[k[1]], c += r->d / (r->n + csp.eck);
    part[1] = c;
    if (csp.ec & 4) r = &cs.ec_lo[k[2]], c += r->d / (r->n + csp.eck);
    return c;
}
// 評価 se に足す補正。相手に達四の点がある節点では数えていないので足さない
static inline int ec_corr(const Board *b, const CsStack *ss, int se) {
    if (!csp.ec || cs_n(b, opp_color(board_side(b)), P4_FLEX4)) return se;
    uint32_t k[3] = {0};
    float part[2];
    ec_keys(b, ss, k);
    float c = ec_sum(k, part);
    se += (int)(c > csp.ecm ? csp.ecm : c < -csp.ecm ? -csp.ecm : c);
    return se > CS_EV_MAX ? CS_EV_MAX : se < -CS_EV_MAX ? -CS_EV_MAX : se;
}
static void ec_learn(const Board *b, const CsStack *ss, int raw, int v, int bound, float w) {
    if (cs_is_mate(v) || (bound == CS_B_LOWER && v <= raw) || (bound == CS_B_UPPER && v >= raw)) return;
    uint32_t k[3] = {0};
    float part[2], x = v - raw;
    x = x > 4000 ? 4000 : x < -4000 ? -4000 : x;
    ec_keys(b, ss, k);
    ec_sum(k, part);
    if (csp.ec & 1) cs.ec_th[k[0]].d += w * x, cs.ec_th[k[0]].n += w;
    if (csp.ec & 2) cs.ec_rl[k[1]].d += w * (x - part[0]), cs.ec_rl[k[1]].n += w;
    if (csp.ec & 4) cs.ec_lo[k[2]].d += w * (x - part[1]), cs.ec_lo[k[2]].n += w;
}

#ifdef CS_RSTAT
// 範囲の測定: 手を「いちばん近い石までの距離」と「直線でいちばん近い石までの距離」で分けて数える
static struct { long gen, tried, up, cut, nodes; } rs_main[4][3][7][6][2], rs_vcf[2][16][2][4];
static long rs_nodes[4][3];
static int rs_cheb(const Board *b, int p) {
    for (int r = 1; r <= PAD; r++)
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx += (dy == -r || dy == r) ? 1 : 2 * r) {
                int c = b->cell[p + dy * STRIDE + dx];
                if (c == BLACK || c == WHITE) return r;
            }
    return 6;
}
static int rs_line(const Board *b, int p) {
    static const int D[8] = {1, -1, STRIDE, -STRIDE, STRIDE + 1, -STRIDE - 1, STRIDE - 1, 1 - STRIDE};
    for (int r = 1; r <= PAD; r++)
        for (int k = 0; k < 8; k++) {
            int c = b->cell[p + r * D[k]];
            if (c == BLACK || c == WHITE) return r;
        }
    return 0;
}
static int rs_out(const Board *b, int p) {   // 石を囲む長方形を 3 マス広げた範囲の外か
    int x0, x1, y0, y1;
    board_area(b, 3, &x0, &x1, &y0, &y1);
    int x = pos_x(p), y = pos_y(p);
    return x < x0 || x > x1 || y < y0 || y > y1;
}
static int rs_ph(const Board *b) { return b->nmoves < 12 ? 0 : b->nmoves < 20 ? 1 : b->nmoves < 32 ? 2 : 3; }
static int rs_db(double d) { return d < 4 ? 0 : d < 8 ? 1 : 2; }
static void rs_dump(void) {
    const char *f = getenv("G2_CS_RSTAT");
    FILE *o = f ? fopen(f, "a") : NULL;
    if (!o) return;
    for (int a = 0; a < 4; a++)
        for (int d = 0; d < 3; d++) {
            fprintf(o, "N,%d,%d,%ld\n", a, d, rs_nodes[a][d]);
            for (int c = 0; c < 7; c++)
                for (int l = 0; l < 6; l++)
                    for (int u = 0; u < 2; u++)
                        if (rs_main[a][d][c][l][u].gen || rs_main[a][d][c][l][u].tried)
                            fprintf(o, "M,%d,%d,%d,%d,%d,%ld,%ld,%ld,%ld,%ld\n", a, d, c, l, u, rs_main[a][d][c][l][u].gen, rs_main[a][d][c][l][u].tried, rs_main[a][d][c][l][u].up, rs_main[a][d][c][l][u].cut, rs_main[a][d][c][l][u].nodes);
        }
    for (int k = 0; k < 2; k++)
        for (int c = 0; c < 16; c++)
            for (int l = 0; l < 2; l++)
                for (int q = 0; q < 4; q++)
                    if (rs_vcf[k][c][l][q].tried) fprintf(o, "V,%d,%d,%d,%d,%ld,%ld,%ld\n", k, c, l, q, rs_vcf[k][c][l][q].tried, rs_vcf[k][c][l][q].up, rs_vcf[k][c][l][q].nodes);
    fclose(o);
}
#endif

static int cs_vcf_atk(int alpha, int beta, double d, int ply, int pvNode);

static inline void cs_rec_move(CsStack *ss, const Board *b, int m) {
    ss->move = m;
    ss->p4[BLACK] = (int8_t)cs_p4(b, BLACK, m);
    ss->p4[WHITE] = (int8_t)cs_p4(b, WHITE, m);
}

static int cs_vcf_def(int alpha, int beta, double d, int ply, int pvNode) {
    Board *b = cs.b;
    Ctx *c = cs.c;
    CsStack *ss = &cs.stack[ply + 4];
    int S = board_side(b), A = opp_color(S);
    if (pvNode) cs.pvlen[ply] = 0;
    c->nodes++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > cs.seldepth) cs.seldepth = ply;
    if (!b->p4cnt[A][P4_FIVE]) return cs_eval(b);
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= CS_MAXPLY) return cs_eval(b);
    int q = -1, last = ss[-1].move;
    if (last >= 0) q = find_on_lines(b, last, A, P4_FIVE, 0);
    if (q < 0) q = find_unique_cell(b, A, P4_FIVE);
    if (cs_restricted(S) && cs_forbidden(b, q)) return cs_mated_in(ply + 2);
    cs_rec_move(ss, b, q);
    cs_tt_prefetch(b->hash ^ board_zobrist(S, q));
    cs_do_move(b, q);
    int v = -cs_vcf_atk(-beta, -alpha, d, ply + 1, pvNode);
    cs_undo_move(b);
    if (c->stop) return 0;
    if (pvNode) cs_pv_update(ply, q);
    return v;
}

static int cs_vcf_atk(int alpha, int beta, double d, int ply, int pvNode) {
    Board *b = cs.b;
    Ctx *c = cs.c;
    CsStack *ss = &cs.stack[ply + 4];
    if (pvNode) cs.pvlen[ply] = 0;
    c->nodes++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > cs.seldepth) cs.seldepth = ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= CS_MAXPLY) return cs_eval(b);
    int qv = cs_quick(b, ply, beta);
    if (qv) return qv;
    if (alpha < cs_mated_in(ply)) alpha = cs_mated_in(ply);
    if (beta > cs_mate_in(ply + 1)) beta = cs_mate_in(ply + 1);
    if (alpha >= beta) return alpha;
    int oldAlpha = alpha;
    CsTTE e;
    int hit = cs_tt_probe(b->hash, ply, &e);
    if (!pvNode && hit && e.depth >= d && e.value != CS_NONE) {   // PV の節点では打ち切りにも窓にも使わない
        if (e.bound & CS_B_LOWER) alpha = alpha > e.value ? alpha : e.value;
        if (e.bound & CS_B_UPPER) beta = beta < e.value ? beta : e.value;
        if (alpha >= beta) return e.value;
    }
    int se, best;
    if (hit) {
        se = e.eval != CS_NONE ? e.eval : cs_eval(b);
        best = ec_corr(b, ss, se);
        if (e.value != CS_NONE && (e.bound & (e.value > best ? CS_B_LOWER : CS_B_UPPER))) best = e.value;
    } else {
        se = cs_eval(b);
        best = ec_corr(b, ss, se);
    }
    if (best >= beta) {
        if (!hit) cs_tt_store(b->hash, best, se, CS_B_LOWER, -1, CS_DEPTH_EVAL, ply);
        return best;
    }
    if (pvNode && best > alpha) alpha = best;
    int S = board_side(b);
    CsPicker pk;
    cs_pick_init_vcf(&pk, b, e.move, d, ss[-2].p4[S], ss[-4].p4[S]);
    if (pk.stage == CS_ST_T5 && pk.tt < 0 && cs_restricted(S)) {
        int q = find_unique_cell(b, opp_color(S), P4_FIVE);
        if (cs_forbidden(b, q)) return cs_mated_in(ply + 2);
    }
    int bestMove = -1, m;
    while ((m = cs_next(&pk, b)) >= 0) {
        cs_rec_move(ss, b, m);
#ifdef CS_RSTAT
        int rc = 0, rl = 0, rq = 0;
        long rn = c->nodes;
        if (pk.stage != CS_ST_T5)
            for (int i = b->nmoves - 1; i >= 0; i--)
                if (b->cell[b->moves[i]] == S) {
                    int ax = abs(pos_x(b->moves[i]) - pos_x(m)), ay = abs(pos_y(b->moves[i]) - pos_y(m));
                    rc = ax > ay ? ax : ay, rl = !ax || !ay || ax == ay;
                    rq = cs_p4(b, S, m) == P4_BLOCK4 ? 0 : cs_p4(b, S, m) == P4_BLOCK4_PLUS ? 1 : cs_p4(b, S, m) == P4_BLOCK4_FLEX3 ? 2 : 3;
                    break;
                }
#endif
        cs_tt_prefetch(b->hash ^ board_zobrist(S, m));
        cs_do_move(b, m);
        int v = -cs_vcf_def(-beta, -alpha, d - 1, ply + 1, pvNode);
        cs_undo_move(b);
#ifdef CS_RSTAT
        if (rc) rs_vcf[d < -1][rc][rl][rq].tried++, rs_vcf[d < -1][rc][rl][rq].up += v > alpha, rs_vcf[d < -1][rc][rl][rq].nodes += c->nodes - rn;
#endif
        if (c->stop) return 0;
        if (v > best) {
            best = v;
            if (v > alpha) {
                bestMove = m;
                if (pvNode) cs_pv_update(ply, m);
                if (pvNode && v < beta) alpha = v;
                else break;
            }
        }
    }
    int bound = best >= beta ? CS_B_LOWER : (pvNode && best > oldAlpha) ? CS_B_EXACT : CS_B_UPPER;
    cs_tt_store(b->hash, best, se, bound, bestMove, cs_floor(d > -2 ? d : -2), ply);
    return best;
}

// 深さが尽きた節点 (§3.0)
static int cs_leaf(int alpha, int beta, int ply, int pvNode) {
    Board *b = cs.b;
    if (b->p4cnt[opp_color(board_side(b))][P4_FIVE]) return cs_vcf_def(alpha, beta, 0, ply, pvNode);
    return cs_vcf_atk(alpha, beta, 0, ply, pvNode);
}

// ---------------------------------------------------------------- 節点 (§3)

static int cs_search(int alpha, int beta, double d, int ply, int pvNode) {
    Board *b = cs.b;
    Ctx *c = cs.c;
    CsStack *ss = &cs.stack[ply + 4];
    int rootNode = ply == 0, nofut = cs.nofut, redin = cs.redin;
    cs.nofut = cs.redin = 0;
    if (d <= 0) return cs_leaf(alpha, beta, ply, pvNode);
    if (pvNode) cs.pvlen[ply] = 0;
    c->nodes++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > cs.seldepth) cs.seldepth = ply;
    int S = board_side(b), O = opp_color(S);
    if (!rootNode) {
        if (b->nmoves >= b->size * b->size) return 0;
        if (ply >= CS_MAXPLY) return cs_eval(b);
        int qv = cs_quick(b, ply, beta);
        if (qv) return qv;
        if (alpha < cs_mated_in(ply)) alpha = cs_mated_in(ply);
        if (beta > cs_mate_in(ply + 1)) beta = cs_mate_in(ply + 1);
        if (alpha >= beta) return alpha;
    }
    int t5 = b->p4cnt[O][P4_FIVE] > 0;
    int t4 = t5 || cs_n(b, O, P4_FLEX4) > 0;

    // §3.2 置換表
    CsTTE e;
    int tthit = cs_tt_probe(b->hash, ply, &e);
    int ttValue = e.value, ttMove = rootNode && cs.rootDone ? cs.root[0].pos : e.move;
    if (!pvNode && tthit && e.depth >= d && ttValue != CS_NONE && (e.bound & (ttValue >= beta ? CS_B_LOWER : CS_B_UPPER))) return ttValue;

    // §3.3 静的評価 (T4 の節点は評価がない)
    int noTtMove = ttMove < 0;
    ss->staticEval = CS_NONE;
    if (!t4) {
        int se = tthit && e.eval != CS_NONE ? e.eval : csp.r_ja && cs.pe_hash == b->hash ? cs.pe_val : cs_eval(b);
        ss->staticEval = se;
        if (!tthit && !rootNode) cs_tt_store(b->hash, CS_NONE, se, CS_B_NONE, -1, CS_DEPTH_EVAL, ply);
        // §3.4 高いほうの見切り
        if (!pvNode && !nofut && (d <= csp.fut_d || (csp.fv && d <= csp.fvd)) && !cs_is_mate(beta)) {
            int sc = ec_corr(b, ss, se), eval = tthit && ttValue != CS_NONE && (e.bound & (ttValue > sc ? CS_B_LOWER : CS_B_UPPER)) ? ttValue : sc;
            if (d <= csp.fut_d) {
                if (eval - csp.fut_c - (csp.fut_n && !redin ? csp.fut_n : csp.fut) * d >= beta) return eval;
            } else if (eval - csp.fv * d >= beta) {
                cs.nofut = 1;
                int v = cs_search(beta - 1, beta, d - csp.fvr < 1 ? 1 : d - csp.fvr, ply, 0);
                cs.nofut = 0;
                if (c->stop) return 0;
                if (v >= beta) return v;
                ss->staticEval = se;
                CsTTE e2;
                if (cs_tt_probe(b->hash, ply, &e2) && e2.move >= 0) ttMove = e2.move;
            }
        }
    }

    // §3.5 手の回し
    int prevMove = ss[-1].move;
    CsPicker pk;
    cs_pick_init(&pk, b, ttMove, t5, t4 && !t5, prevMove);
    // T5 の延長: 1 つ前の節点で延長していたらしない
    ss->ext5 = t5 && !ss[-1].ext5;
    double newDepth = d - 1 + (ss->ext5 ? csp.ext5 / 100.0 : 0);
    int lim = !rootNode ? (int)((csp.mc_a + csp.mc_b * d) / 10) : CS_MAXMV;   // 手数の上限 (§5.1)
    int doLmr = d >= 2;
    double lnd = doLmr ? ln_(d) : 0;
    double rcx = 0;
    if (csp.r_cx && !pvNode) {
        if (t4) rcx = csp.r_cx;
        else {
            if (ss[-2].staticEval != CS_NONE && ss->staticEval > ss[-2].staticEval) rcx -= csp.r_cx;
            int q = beta - ec_corr(b, ss, ss->staticEval);
            if (!cs_is_mate(beta) && q >= 0) rcx += q < csp.r_cq * d ? -csp.r_cx : csp.r_cx;
        }
    }

    if (csp.r_hx && !pvNode && d >= csp.r_hd && (t4 || noTtMove || (!cs_is_mate(beta) && beta - ec_corr(b, ss, ss->staticEval) >= csp.r_hq * d))) rcx += csp.r_hx;

    int n = 0, bestMove = -1, bestValue = -CS_INF, m;
    int16_t tried[CS_MAXMV];    // 読んだ手 (最後が今の手)
    if (rootNode) memset(cs.tried, 0, sizeof cs.tried);
    while ((m = rootNode ? cs_next_root(&pk, b) : cs_next(&pk, b)) >= 0) {
        if (n >= lim && bestValue > -SCORE_WIN_MIN) break;   // この手から後ろを全部捨てる
        tried[n++] = (int16_t)m;
        ss->move = m;
        ss->p4[BLACK] = (int8_t)cs_p4(b, BLACK, m);
        ss->p4[WHITE] = (int8_t)cs_p4(b, WHITE, m);
        double r = 0, r0 = 0;
        if (doLmr && n >= 2 + rootNode) {   // §5.3 削り
            r = (csp.lmr_a + csp.lmr_b * lnd * cs_lnn[n] + rcx) / 100.0;
            if (pvNode) r -= csp.r_pv / 100.0;
            r -= (double)cs_hval(b, S, m, ss->p4[S], ss->p4[O]) / csp.r_hist;
            r0 = r;
            if (r > d - 1) r = d - 1;
            if (r < 0) r = 0;
        }
#ifdef CS_RSTAT
        long rn = c->nodes;
        int rc = 0, rl = 0, ro = 0, rp = rs_ph(b), rd = rs_db(d);
        if (pk.stage == CS_ST_NORMAL) rc = rs_cheb(b, m), rl = rs_line(b, m), ro = rs_out(b, m), rs_main[rp][rd][rc][rl][ro].tried++;
#endif
        cs_tt_prefetch(b->hash ^ board_zobrist(S, m));
        cs_do_move(b, m);
        int v = 0, full = n == 1;
        cs.pvlen[ply + 1] = 0;
        if (csp.r_ja && !full && !pvNode && !rootNode && d >= csp.r_jd && !cs_is_mate(alpha) && !b->p4cnt[S][P4_FIVE] && !cs_n(b, S, P4_FLEX4)) {
            CsTTE e1;
            int h1 = cs_tt_probe(b->hash, ply + 1, &e1), se1 = h1 && e1.eval != CS_NONE ? e1.eval : cs_eval(b);
            cs.pe_hash = b->hash, cs.pe_val = se1;
            int ev1 = ec_corr(b, ss + 1, se1);
            if (h1 && e1.value != CS_NONE && (e1.bound & (e1.value > ev1 ? CS_B_LOWER : CS_B_UPPER))) ev1 = e1.value;
            if (ev1 + alpha >= csp.r_jq * (d - 1)) {
                r = r0 + csp.r_ja / 100.0;
                if (r > d - 1) r = d - 1;
                if (r < 0) r = 0;
            }
        }
        if (!full) {
            cs.redin = r > 0;
            v = -cs_search(-alpha - 1, -alpha, newDepth - r, ply + 1, 0);
            if (!c->stop && v > alpha && r > 0) v = -cs_search(-alpha - 1, -alpha, newDepth, ply + 1, 0);
            full = pvNode && v > alpha && v < beta;
        }
        if (!c->stop && full) v = -cs_search(-beta, -alpha, newDepth, ply + 1, pvNode);
        cs_undo_move(b);
        if (c->stop) return 0;
#ifdef CS_RSTAT
        if (rc) {
            rs_main[rp][rd][rc][rl][ro].nodes += c->nodes - rn;
            if (v > alpha) rs_main[rp][rd][rc][rl][ro].up++;
            if (v >= beta) rs_main[rp][rd][rc][rl][ro].cut++;
        }
#endif
        // §2.1 根の手の結果
        if (rootNode) {
            CsRootMove *rm = &cs.root[cs.rootidx[m]];
            rm->ub = v < beta ? v : CS_INF;
            rm->pass = cs.rootPass;
            if (n == 1 || v > alpha) {
                rm->score = v;
                rm->pv[0] = m;
                int k = cs.pvlen[1] < 63 ? cs.pvlen[1] : 63;
                memcpy(&rm->pv[1], cs.pv[1], sizeof(int) * k);
                rm->pvlen = k + 1;
            } else rm->score = CS_NONE;
        }
        // §6.1 最善の更新
        if (v > bestValue) {
            bestValue = v;
            if (v > alpha) {
                bestMove = m;
                if (pvNode) cs_pv_update(ply, m);
                if (v >= beta) break;
                alpha = v;
            }
        }
    }

#ifdef CS_RSTAT
    if (pk.stage == CS_ST_NORMAL && pk.gen) {
        int rp = rs_ph(b), rd = rs_db(d);
        rs_nodes[rp][rd]++;
        for (int i = 0; i < pk.n; i++) { int x = cs_key_pos(pk.key[i]); rs_main[rp][rd][rs_cheb(b, x)][rs_line(b, x)][rs_out(b, x)].gen++; }
    }
#endif
    // §3.6 回し終わった後
    if (n == 0) {
        bestValue = t5 ? cs_mated_in(ply + 2) : cs_mated_in(ply + 4);
        if (rootNode)
            for (int i = 0; i < cs.nroot; i++) cs.root[i].score = bestValue;
    } else if (bestValue >= beta) {
        // §6.2 読んだ手の成績を数え、応手に切った手を覚える
        if (n > 1) cs_record(b, S, O, tried, n, (float)d);
        if (prevMove >= 0) cs.cm[O][prevMove] = (int16_t)bestMove;
    }
    int bound = bestValue >= beta ? CS_B_LOWER : pvNode && bestMove >= 0 ? CS_B_EXACT : CS_B_UPPER;
    if (csp.ec && !rootNode && !t4 && n) ec_learn(b, ss, ss->staticEval, bestValue, bound, (float)d);
    cs_tt_store(b->hash, bestValue, ss->staticEval, bound, bestMove, cs_floor(d), ply);
    return bestValue;
}

// ---------------------------------------------------------------- 根 (§2)

static void cs_root_candidates(Board *b) {
    int S = board_side(b), O = opp_color(S);
    int list[CS_MAXMV], n = 0;
    cs.nroot = 0;
    int q;
    if (b->p4cnt[S][P4_FIVE] && (q = find_unique_cell(b, S, P4_FIVE)) >= 0) list[n++] = q;
    else if (b->p4cnt[O][P4_FIVE]) {
        q = find_unique_cell(b, O, P4_FIVE);
        if (!(cs_restricted(S) && cs_forbidden(b, q))) list[n++] = q;
    } else if (cs_n(b, S, P4_FLEX4)) {
        int cand[CS_MAXMV], nc = cs_candidates(b, cand);
        for (int i = 0; i < nc && n == 0; i++)
            if (cs_p4(b, S, cand[i]) == P4_FLEX4) list[n++] = cand[i];
    }
    else {
        CsPicker pk;
        int oppf4 = cs_n(b, O, P4_FLEX4) > 0;
        cs_pick_init(&pk, b, -1, 0, oppf4, -1);
        pk.tt = -1;
        cs_pick_gen(&pk, b);
        for (int i = 0; i < pk.n; i++) {
            int x = cs_key_pos(pk.key[i]);
            if (!(cs_restricted(S) && cs_forbidden(b, x))) list[n++] = x;
        }
    }
    if (n == 0) {
        // 候補がない (止める点が禁じ手など): 打てる候補すべて、なければ盤の空点
        int cand[CS_MAXMV], nc = cs_candidates(b, cand);
        for (int i = 0; i < nc; i++)
            if (!(cs_restricted(S) && cs_forbidden(b, cand[i]))) list[n++] = cand[i];
        for (int y = 0; y < b->size && n == 0; y++)
            for (int x = 0; x < b->size && n == 0; x++)
                if (b->cell[to_pos(x, y)] == EMPTY && !(cs_restricted(S) && cs_forbidden(b, to_pos(x, y)))) list[n++] = to_pos(x, y);
    }
    for (int i = 0; i < n; i++) {
        CsRootMove *rm = &cs.root[cs.nroot++];
        rm->pos = list[i], rm->score = CS_NONE, rm->ub = CS_INF, rm->pass = 0, rm->pvlen = 1, rm->pv[0] = list[i];
    }
}

// 1 つのスレッドの読み (反復深化)。補助スレッド (c->id > 0) は深さを飛ばしながら、主スレッドが止めるまで読む
static void cs_iterate(Ctx *c, Board *b, const SearchLimits *lim, SearchResult *res) {
    cs_cur = c->id ? cs_helper_state[c->id] : &cs_main_state;
    cs.c = c;
    cs.b = b;
    c->hard_ms = lim->hard_ms > 0 ? lim->hard_ms : 1 << 30;
    c->max_nodes = lim->max_nodes;
    memset(cs.allC, 0, sizeof cs.allC), memset(cs.allN, 0, sizeof cs.allN), memset(cs.allR, 0, sizeof cs.allR);
    memset(cs.sq, 0, sizeof cs.sq), memset(cs.sh, 0, sizeof cs.sh), memset(cs.rel, 0, sizeof cs.rel);
    memset(cs.cm, -1, sizeof cs.cm);
    if (csp.ec) memset(cs.ec_th, 0, sizeof cs.ec_th), memset(cs.ec_rl, 0, sizeof cs.ec_rl), memset(cs.ec_lo, 0, sizeof cs.ec_lo);
    cs_cnt_rebuild(b);
    cs.seldepth = 0;
    memset(cs.stack, 0, sizeof cs.stack);
    for (int i = 0; i < CS_MAXPLY + 12; i++) {
        cs.stack[i].move = -1;
        cs.stack[i].staticEval = CS_NONE;
    }
    cs.rootDone = 0;
    cs.rootPass = 0;
    for (int p = 0; p < NCELL; p++) cs.rootidx[p] = -1;
    cs.rootgen = 1;
    cs_root_candidates(b);
    cs.rootgen = 0;
    if (cs.nroot == 0) {
        // 禁じ手でない空点もない (黒番で残りがすべて本当の禁じ手): 番地の昇順で最初の空点。どれでも負けなので読まない
        for (int y = 0; y < b->size; y++)
            for (int x = 0; x < b->size; x++)
                if (b->cell[to_pos(x, y)] == EMPTY) {
                    res->move = res->pv[0] = to_pos(x, y);
                    res->pvlen = 1;
                    res->score = cs_mated_in(2);
                    res->ms = (int)(now_ms() - c->t0);
                    return;
                }
        res->reason = "no-move";    // 満局 (res->move は −1 のまま)
        return;
    }
    for (int i = 0; i < cs.nroot; i++) cs.rootidx[cs.root[i].pos] = i;
    res->move = cs.root[0].pos;
    res->score = 0;

    // 五を作る手・五を防げる手が 1 つだけ: 読まずに指す
    int S = board_side(b), O = opp_color(S);
    if (cs.nroot == 1 && (b->p4cnt[S][P4_FIVE] || b->p4cnt[O][P4_FIVE])) {
        res->pv[0] = res->move;
        res->pvlen = 1;
        res->score = b->p4cnt[S][P4_FIVE] ? cs_mate_in(1) : b->p4cnt[O][P4_FIVE] == 1 && board_is_five(b, res->move, O) ? cs_eval(b) : cs_mated_in(2);
        res->ms = (int)(now_ms() - c->t0);
        return;
    }

    int prevValue = CS_NONE, decided = 0;
    int maxd = lim->max_depth > 0 ? lim->max_depth : csp.max_depth;
    if (maxd > csp.max_depth) maxd = csp.max_depth;
    for (int D = 2; D <= maxd; D++) {
        if (D > 2 && lim->soft_ms > 0 && now_ms() - c->t0 >= lim->soft_ms) break;
        if (c->id > 0 && D > 2) {
            int i = (c->id - 1) % 20;
            if (((D + SKIP_PHASE[i]) / SKIP_SIZE[i]) % 2) continue;
        }
        // 根の窓: 前の値から下へ wl、上へ wh (CS_INF = 無限)
        int wl = CS_INF, wh = CS_INF, v = 0;
        if (D >= csp.asp_d && prevValue != CS_NONE && !cs_is_mate(prevValue)) wl = wh = csp.asp_w < csp.asp_inf ? csp.asp_w : CS_INF;
        for (;;) {
            int alpha = wl == CS_INF ? -CS_INF : prevValue - wl, beta = wh == CS_INF ? CS_INF : prevValue + wh;
            if (alpha < -CS_INF) alpha = -CS_INF;
            if (beta > CS_INF) beta = CS_INF;
            cs.rootPass++;
            v = cs_search(alpha, beta, D, 0, 1);
            if (c->stop) {
                // 途中で止まった: この読みで 1 手でも終えていれば、まだ読んでいない手の値は「なし」。1 手も終えていなければ前の値のまま
                int any = 0;
                for (int i = 0; i < cs.nroot; i++) any |= cs.root[i].pass == cs.rootPass;
                for (int i = 0; i < cs.nroot && any; i++)
                    if (cs.root[i].pass != cs.rootPass) cs.root[i].score = CS_NONE;
            }
            // 並べ直し: 値の高い順の安定な並べ替え (「なし」は一番下)
            for (int i = 1; i < cs.nroot; i++) {
                CsRootMove t = cs.root[i];
                int j = i - 1;
                while (j >= 0 && cs.root[j].score < t.score) { cs.root[j + 1] = cs.root[j]; j--; }
                cs.root[j + 1] = t;
            }
            for (int i = 0; i < cs.nroot; i++) cs.rootidx[cs.root[i].pos] = i;
            if (c->stop) break;
            // 外れた側だけ半幅を 2 倍 (asp_inf 以上か、詰みの値なら無限)
            if (v <= alpha && alpha > -CS_INF) wl = wl * 2 >= csp.asp_inf || cs_is_mate(v) ? CS_INF : wl * 2;
            else if (v >= beta && beta < CS_INF) wh = wh * 2 >= csp.asp_inf || cs_is_mate(v) ? CS_INF : wh * 2;
            else break;
        }
        if (c->stop) {
            // 終えた手の値を使う (§2.2)。先頭に値がなければ前の反復の結果のまま
            const CsRootMove *r0 = &cs.root[0];
            if (r0->score != CS_NONE) {
                res->move = r0->pos;
                res->score = r0->score;
                res->pvlen = r0->pvlen;
                memcpy(res->pv, r0->pv, sizeof(int) * r0->pvlen);
            }
            break;
        }
        CsRootMove *best = &cs.root[0];
        prevValue = best->score;
        cs.rootDone = 1;
        res->move = best->pos;
        res->score = best->score;
        res->depth = D;
        res->pvlen = best->pvlen < MAX_PLY ? best->pvlen : MAX_PLY;
        memcpy(res->pv, best->pv, sizeof(int) * res->pvlen);
        int nonlosing = 0;
        for (int i = 0; i < cs.nroot; i++)
            nonlosing += cs.root[i].ub > -SCORE_WIN_MIN;
        if (lim->verbose) {
            double ms = now_ms() - c->t0;
            fprintf(stderr, "cs depth %2d sel %2d score %6d nodes %9ld nps %8.0f time %6.0f pv", D, cs.seldepth, best->score, c->nodes,
                    ms > 0 ? c->nodes / ms * 1000 : 0, ms);
            for (int i = 0; i < best->pvlen && i < 12; i++) fprintf(stderr, " %d,%d", pos_x(best->pv[i]), pos_y(best->pv[i]));
            fprintf(stderr, "\n");
        }
        // 詰み、または負けない手が 1 つだけの反復が続いたら、あと stop_it 回で止める (崩れたら数え直す)
        decided = cs_is_mate(best->score) || nonlosing == 1 ? decided + 1 : 0;
        if (decided > csp.stop_it) break;
    }
    res->nodes = c->nodes;
    res->seldepth = cs.seldepth;
    res->ms = (int)(now_ms() - c->t0);
}

static void *cs_helper_main(void *arg) {
    Helper *h = arg;
    cs_iterate(h->c, h->c->b, &h->lim, &h->res);
    return NULL;
}

static void cs_root(Board *b, const SearchLimits *lim, SearchResult *res) {
    Ctx *c = &ctxs[0];
    cs_init_tables(b);
    cs_offsets_init();
    cs_rel_init();
    cs_tt_gen++;
    int nt = lim->ponder || b->p4cnt[BLACK][P4_FIVE] || b->p4cnt[WHITE][P4_FIVE] ? 1 : n_threads;
    pthread_t th[MAX_THREADS];
    int started[MAX_THREADS] = {0};
    for (int t = 1; t < nt; t++) {
        if (!cs_helper_state[t] && !(cs_helper_state[t] = calloc(1, sizeof(CsState)))) break;   // 取れなければ少ないスレッドで読む
        Helper *h = &helpers[t];
        boards[t] = *b;
        h->c = &ctxs[t];
        ctx_reset(h->c, &boards[t], t, c->t0);
        h->lim = *lim;
        h->lim.soft_ms = 0;
        h->lim.max_nodes = 0;
        h->lim.verbose = 0;
        memset(&h->res, 0, sizeof h->res);
        h->res.move = -1;
        started[t] = pthread_create(&th[t], NULL, cs_helper_main, h) == 0;
    }
    cs_iterate(c, b, lim, res);
    __atomic_store_n(&g_stop, 1, __ATOMIC_RELAXED);
    for (int t = 1; t < nt; t++) {
        if (!started[t]) continue;
        pthread_join(th[t], NULL);
        res->nodes += ctxs[t].nodes;
        // 補助スレッドの結果は、勝ちを読み切ったか、より深い反復を終えて点が下がらないときに使う (前の芯と同じ決まり)
        const SearchResult *hr = &helpers[t].res;
        if (hr->depth <= 0 || hr->move < 0) continue;
        int win = hr->score > SCORE_WIN_MIN && res->score <= SCORE_WIN_MIN;
        int deeper = hr->depth > res->depth && hr->score >= res->score && res->score <= SCORE_WIN_MIN;
        if (!win && !deeper) continue;
        res->move = hr->move;
        res->score = hr->score;
        res->depth = hr->depth;
        res->pvlen = hr->pvlen;
        memcpy(res->pv, hr->pv, sizeof(int) * hr->pvlen);
    }
    res->ms = (int)(now_ms() - c->t0);
}
