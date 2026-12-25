// cs.inc: 新しく独立した α-β 探索の芯 cs (p_cs = 1、既定は 0 = 使わない)。search.c が rc.inc の後に #include する。
//
// 仕様は docs/CORE_SPEC.md (THINKING_LOG 15.88)。この仕様と G2 のソースだけから書いた (外部のエンジンのコードは見ていない)。
// 節の番号 (§3.4 など) は CORE_SPEC.md の節。仕様があいまいな所の決め方は CORE_SPEC.md §11 に書いた。
//
// 使う G2 の部品: 盤 (board_move/board_undo/board_pass、pat/pat4/p4cnt/vsum/sums_before、board_is_forbidden、hash)、
// 時間とノードの止め (check_time と Ctx の nodes/stop/max_nodes/hard_ms)、find_on_lines / find_unique_cell / legal。
// 評価・置換表・履歴・手の生成と並べ方・反復深化はすべて cs のもの。1 スレッドだけ。

// ---------------------------------------------------------------- 調整値 (§9、§10)

static struct {
    int on;         // p_cs: 1 = 根の下の探索をすべて cs で行う
    int off;        // p_cs_off: 段を切るビット (§10)
    // 評価 (§1): (ev_n·今 + ev_n·1 手前) / ev_d
    int ev_n, ev_d, ev_max;
    // 窓 (§2.3)
    int asp_d, asp_delta, asp_fh, asp_add;
    // 打ち切り (§2.2)
    int mate_it, one_it, max_depth;
    // VCF での見切り (§3.4): d < raz_d/10 で max(⌊raz_a·d⌋ + raz_b, 0)
    int raz_a, raz_b, raz_d;
    // 子の見切り (§3.5): (fut_a − fut_b·[cut かつ 置換表なし])·(d − 1 − improving)
    int fut_a, fut_b;
    // null (§3.6): d ≥ nm_d、余裕 nm_a − min(nm_b·⌊d⌋, nm_c)、削り nm_r + d/nm_rd
    int nm_d, nm_a, nm_b, nm_c, nm_r, nm_rd;
    // PV の深さの加減 (§3.7): 置換表の手なし −pv_tt/100、遅れ clamp(pv_lag/100·(d − 置換表の深さ), 0, pv_lagmax)、
    // d ≥ iid_d で −iid_r/100 と深さ d − (iid_a + d/2) の先読み
    int pv_tt, pv_lag, pv_lagmax, iid_d, iid_r, iid_a;
    // fail high しそうな印 (§3.8): eval ≥ β + lfh_a·⌊d⌋ + lfh_b·[T4]
    int lfh_a, lfh_b;
    // 手数の枝刈り (§5.1): MC(i) = mc_a + ⌊i^(mc_e/100)⌋
    int mc_a, mc_e;
    // 形のない手・遠い受けの枝刈り (§5.1): d < triv_d/10
    int triv_d;
    // 延長 (§5.2): 相手の五 ext5/100
    int ext5;
    // 一手だけの延長 (§5.2): d ≥ se_d、置換表の深さ ≥ d − se_tt、2 手の延長 sβ − (se_dbl − min(⌊d/2⌋, se_dblm)) かつ extraExt < se_xx、負の延長 −se_neg/100
    int se_d, se_tt, se_dbl, se_dblm, se_xx, se_neg;
    // 置換表の手の延長 (§5.2): PV tte_pv/10000、PV でない tte/10000、近い四 (≤ tte4d) +tte4/10000
    int tte_pv, tte, tte4, tte4d;
    // 削り (§5.3): L(i) = lmr/100·ln(i)
    int lmr;
    // 削りの項 (§5.3、/100)
    int r_ttpv, r_noalpha, r_cut, r_far1, r_far2, r_cont, r_fbd;
    // 形の数の係数 (/100)
    int cx1, cx2, cx3, cx4;
    // 履歴から削り: stat/(hr_a + hr_b·[d > hr_d/10])、stat = Ha + ⌊Hq·3/4⌋ − hr_c
    int hr_a, hr_b, hr_c, hr_d;
    // 読み直しの深さ (§5.4): 閾値 rr_a + rr_b·Δ、rr_a + rr_c + rr_d·Δ、extraExt の上限 rr_x
    int rr_a, rr_b, rr_c, rr_d, rr_x;
    // alpha が上がった後 (§6.1): ad_lo < d < ad_hi、|v| < ad_v
    int ad_lo, ad_hi, ad_v;
    // 履歴の加点 (§6.3): min(⌊hb_a·d² + hb_b·d − hb_c⌋, hb_max)、範囲 hrange
    int hb_a, hb_b, hb_c, hb_max, hrange;
    // 並べ方の重み (§4.4)
    int oatk, oq, ocm, ow_s, ow_o;
    int ot[P_COUNT];   // 線の形ごとの点 (DEAD..F5)
    // VCF の差の見切り (§7.1): max(vf_a + vf_b·⌊d⌋, vf_c)
    int vf_a, vf_b, vf_c;
    // 記録した手の表の大きさ (§6.2)
    int natk, nquiet;
} csp = {
    .on = 0, .off = 0,
    .ev_n = 3, .ev_d = 64, .ev_max = 6000,
    .asp_d = 6, .asp_delta = 16, .asp_fh = 3, .asp_add = 8,
    .mate_it = 6, .one_it = 4, .max_depth = 99,
    .raz_a = 16, .raz_b = 8, .raz_d = 25,
    .fut_a = 64, .fut_b = 16,
    .nm_d = 10, .nm_a = 640, .nm_b = 24, .nm_c = 240, .nm_r = 4, .nm_rd = 6,
    .pv_tt = 50, .pv_lag = 20, .pv_lagmax = 3, .iid_d = 15, .iid_r = 75, .iid_a = 10,
    .lfh_a = 16, .lfh_b = 80,
    .mc_a = 3, .mc_e = 130,
    .triv_d = 45,
    .ext5 = 100,
    .se_d = 7, .se_tt = 2, .se_dbl = 24, .se_dblm = 8, .se_xx = 10, .se_neg = 150,
    .tte_pv = 1250, .tte = 625, .tte4 = 2500, .tte4d = 4,
    .lmr = 80,
    .r_ttpv = 75, .r_noalpha = 100, .r_cut = 200, .r_far1 = 200, .r_far2 = 100, .r_cont = 50, .r_fbd = 100,
    .cx1 = 6, .cx2 = 3, .cx3 = 2, .cx4 = 1,
    .hr_a = 12288, .hr_b = 4096, .hr_c = 3200, .hr_d = 55,
    .rr_a = 16, .rr_b = 4, .rr_c = 256, .rr_d = 32, .rr_x = 5,
    .ad_lo = 2, .ad_hi = 12, .ad_v = 2000,
    .hb_a = 24, .hb_b = 96, .hb_c = 160, .hb_max = 9000, .hrange = 10240,
    .oatk = 128, .oq = 256, .ocm = 32, .ow_s = 2, .ow_o = 1,
    .ot = {-1, 0, 0, 1, 1, 3, 6, 12, 24, 96, 96, 384},
    .vf_a = 2048, .vf_b = 64, .vf_c = 768,
    .natk = 48, .nquiet = 192,
};

// 段を切るビット (§10)
enum {
    CS_OFF_LEAFVCF = 1, CS_OFF_RAZOR = 2, CS_OFF_FUT = 4, CS_OFF_MCP = 8, CS_OFF_SE = 32, CS_OFF_NULL = 64, CS_OFF_LFH = 128,
    CS_OFF_LMR = 512, CS_OFF_PVD = 16384, CS_OFF_ADEC = 32768, CS_OFF_TTEXT = 65536, CS_OFF_TRIV = 131072, CS_OFF_HIST = 262144,
};
#define CS_ON(bit) (!(csp.off & (bit)))

static int cs_tables_ok;
static int cs_set_param(const char *name, long v) {
    int x = (int)v;
#define CSP(n) else if (!strcmp(name, "cs_" #n)) csp.n = x
    if (!strcmp(name, "cs")) csp.on = x;
    CSP(off);
    CSP(ev_n); CSP(ev_d); CSP(ev_max);
    CSP(asp_d); CSP(asp_delta); CSP(asp_fh); CSP(asp_add);
    CSP(mate_it); CSP(one_it); CSP(max_depth);
    CSP(raz_a); CSP(raz_b); CSP(raz_d);
    CSP(fut_a); CSP(fut_b);
    CSP(nm_d); CSP(nm_a); CSP(nm_b); CSP(nm_c); CSP(nm_r); CSP(nm_rd);
    CSP(pv_tt); CSP(pv_lag); CSP(pv_lagmax); CSP(iid_d); CSP(iid_r); CSP(iid_a);
    CSP(lfh_a); CSP(lfh_b);
    CSP(mc_a); CSP(mc_e);
    CSP(triv_d); CSP(ext5);
    CSP(se_d); CSP(se_tt); CSP(se_dbl); CSP(se_dblm); CSP(se_xx); CSP(se_neg);
    CSP(tte_pv); CSP(tte); CSP(tte4); CSP(tte4d);
    CSP(lmr);
    CSP(r_ttpv); CSP(r_noalpha); CSP(r_cut); CSP(r_far1); CSP(r_far2); CSP(r_cont); CSP(r_fbd);
    CSP(cx1); CSP(cx2); CSP(cx3); CSP(cx4);
    CSP(hr_a); CSP(hr_b); CSP(hr_c); CSP(hr_d);
    CSP(rr_a); CSP(rr_b); CSP(rr_c); CSP(rr_d); CSP(rr_x);
    CSP(ad_lo); CSP(ad_hi); CSP(ad_v);
    CSP(hb_a); CSP(hb_b); CSP(hb_c); CSP(hb_max); CSP(hrange);
    CSP(oatk); CSP(oq); CSP(ocm); CSP(ow_s); CSP(ow_o);
    CSP(vf_a); CSP(vf_b); CSP(vf_c);
    CSP(natk); CSP(nquiet);
    else if (!strncmp(name, "cs_ot", 5) && name[5] >= '0' && name[5] <= '9' && atoi(name + 5) < P_COUNT) csp.ot[atoi(name + 5)] = x;
    else return 0;
#undef CSP
    if (csp.natk > 64) csp.natk = 64;
    if (csp.nquiet > 256) csp.nquiet = 256;
    cs_tables_ok = 0;
    return 1;
}

// ---------------------------------------------------------------- 定数・表

#define CS_MAXPLY (MAX_PLY - 8)
#define CS_NONE (-SCORE_WIN - 2)        // 値「なし」(§3.3): いちばん低い本当の値 (−SCORE_WIN) のすぐ下
#define CS_INF (SCORE_WIN + 1)          // 根の窓の無限大
#define CS_PASS (-2)                    // 積み重ねの currentMove: パス (-1 = 手なし・根の前)
#define CS_DEPTH_MISS (-20)             // 置換表に当たらなかったときの深さ
#define CS_DEPTH_EVAL (-3)              // 置換表の「静的評価だけ」の深さの印 (§3.3、§7.1)
#define CS_MAXMV 512
#define CS_P4_FBD (-1)                  // 等級 P4' の「禁じ手の形」(§0): どの比較でも NONE より下、NONE とは等しくない
enum { CS_B_NONE = 0, CS_B_UPPER = 1, CS_B_LOWER = 2, CS_B_EXACT = 3 };

static inline int cs_mate_in(int n) { return SCORE_WIN - n; }
static inline int cs_mated_in(int n) { return -SCORE_WIN + n; }
static inline int cs_is_mate(int v) { return v >= SCORE_WIN_MIN || v <= -SCORE_WIN_MIN; }
static inline int cs_floor(double x) { int i = (int)x; return (double)i > x ? i - 1 : i; }

static double cs_L[1024];        // L(i) = lmr·ln(i)
static double cs_lnc[2048];      // ln(1 + i) (complexity)
static int cs_mc[1024];          // MC(i)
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
    if (cs_tables_ok) return;
    for (int i = 0; i < 1024; i++) cs_L[i] = i ? csp.lmr / 100.0 * ln_(i) : 0;
    for (int i = 0; i < 2048; i++) cs_lnc[i] = ln_(1 + i);
    for (int i = 0; i < 1024; i++) cs_mc[i] = i ? csp.mc_a + (int)(exp_(csp.mc_e / 100.0 * ln_(i)) + 1e-9) : 0;
    cs_tables_ok = 1;
}

// ---------------------------------------------------------------- 置換表 (§8.3、cs 専用)

typedef struct {
    uint32_t key;    // ハッシュの上位 32 ビット | 1 (0 = 空)
    int16_t value;   // INT16_MIN = なし
    int16_t eval;    // INT16_MIN = なし
    uint16_t mvf;    // (手 + 1) | 境界 << 10 | PV << 12
    uint8_t depth;   // ⌊d⌋ + 20 (−20〜235)
    uint8_t gen;
} CsTTEntry;
typedef struct { CsTTEntry e[5]; uint32_t pad; } CsTTBucket;   // 64 バイト

static CsTTBucket *cs_tt;
static size_t cs_tt_mask;
static int cs_tt_mb;
static uint8_t cs_tt_gen;

typedef struct { int hit, value, eval, move, depth, bound, pv; } CsTTE;

static void cs_tt_alloc(void) {
    if (cs_tt && cs_tt_mb == tt_mb) return;
    free(cs_tt);
    cs_tt = NULL;
    size_t n = 1;
    while (n * 2 * sizeof(CsTTBucket) <= (size_t)tt_mb << 20) n *= 2;
    void *p = NULL;
    if (posix_memalign(&p, 64, n * sizeof(CsTTBucket))) p = NULL;
    if (!p) p = malloc(n * sizeof(CsTTBucket));
    memset(p, 0, n * sizeof(CsTTBucket));
    cs_tt = p;
    cs_tt_mask = n - 1;
    cs_tt_mb = tt_mb;
}

static void cs_tt_clear(void) {
    if (cs_tt) memset(cs_tt, 0, (cs_tt_mask + 1) * sizeof(CsTTBucket));
    cs_tt_gen = 0;
}

static inline void cs_tt_prefetch(uint64_t key) { if (cs_tt) __builtin_prefetch(&cs_tt[key & cs_tt_mask]); }

static int cs_tt_probe(uint64_t key, int ply, CsTTE *o) {
    CsTTBucket *bk = &cs_tt[key & cs_tt_mask];
    uint32_t k32 = (uint32_t)(key >> 32) | 1u;
    for (int i = 0; i < 5; i++) {
        CsTTEntry *e = &bk->e[i];
        if (e->key != k32) continue;
        e->gen = cs_tt_gen;
        o->hit = 1;
        o->value = e->value == INT16_MIN ? CS_NONE : value_from_tt(e->value, ply);
        o->eval = e->eval == INT16_MIN ? CS_NONE : e->eval;
        o->move = (int)(e->mvf & 0x3FF) - 1;
        o->bound = e->mvf >> 10 & 3;
        o->pv = e->mvf >> 12 & 1;
        o->depth = (int)e->depth - 20;
        return 1;
    }
    o->hit = 0, o->value = CS_NONE, o->eval = CS_NONE, o->move = -1, o->bound = CS_B_NONE, o->pv = 0, o->depth = CS_DEPTH_MISS;
    return 0;
}

static void cs_tt_store(uint64_t key, int value, int eval, int pv, int bound, int move, int depth, int ply) {
    CsTTBucket *bk = &cs_tt[key & cs_tt_mask];
    uint32_t k32 = (uint32_t)(key >> 32) | 1u;
    CsTTEntry *e = NULL;
    for (int i = 0; i < 5; i++)
        if (bk->e[i].key == k32) { e = &bk->e[i]; break; }
    if (depth < -20) depth = -20;
    if (depth > 235) depth = 235;
    if (e) {
        if (bound != CS_B_EXACT && depth + 2 < (int)e->depth - 20) return;
        if (move < 0) move = (int)(e->mvf & 0x3FF) - 1;
    } else {
        int best = 1 << 30;
        for (int i = 0; i < 5; i++) {
            CsTTEntry *x = &bk->e[i];
            int s = ((int)x->depth - 20) - (int)(uint8_t)(cs_tt_gen - x->gen);
            if (s < best) best = s, e = x;
        }
    }
    e->key = k32;
    e->value = value == CS_NONE ? INT16_MIN : (int16_t)value_to_tt(value, ply);
    e->eval = eval == CS_NONE ? INT16_MIN : (int16_t)eval;
    e->mvf = (uint16_t)(((move + 1) & 0x3FF) | bound << 10 | (pv ? 1 : 0) << 12);
    e->depth = (uint8_t)(depth + 20);
    e->gen = cs_tt_gen;
}

// ---------------------------------------------------------------- 状態

typedef struct {
    int move;           // currentMove (-1 = なし、CS_PASS = パス)
    int8_t p4[3];       // moveP4[黒]、moveP4[白] (等級 P4')
    int moveCount;
    int staticEval;
    int killer[2];
    int ttPv;
    int skip;           // 除外する手 (-1 = なし)
    double extraExt;
    int statScore;
} CsStack;

typedef struct {
    int pos, score;
    int pass;           // 値を書いた根の読みの番号 (途中で止まった反復用)
    int last;           // その手の読みが返した値 (窓の外の境界も、「根の手は 1 つ」用)
    int pv[64], pvlen;
} CsRootMove;

static struct {
    Ctx *c;
    Board *b;
    CsStack stack[CS_MAXPLY + 12];
    int16_t hatk[3][NCELL], hq[3][NCELL];
    int16_t cm_move[3][NCELL];
    int8_t cm_p4[3][NCELL];
    int pv[CS_MAXPLY + 2][CS_MAXPLY + 2], pvlen[CS_MAXPLY + 2];
    // 候補の範囲 (§4.1): 各石の周り 7x7 + 直線 4 マスに入る石の数 (差分で持つ)
    uint16_t cnt[NCELL];
    int16_t fb[MAX_MOVES + 16][P4_COUNT];   // [石の数] 禁じ手の形の黒の空点を pat4 の等級ごとに数えた数 (P4' の数 = p4cnt − これ)
    int16_t p43[MAX_MOVES + 16][3];         // [石の数][色] いちばん新しく確かめられた四三の点 (-1 = なし、§4.2)
    int nonedge;            // 端から 3 マス以上離れた石の数
    uint32_t mark[NCELL], markgen;
    // 根
    CsRootMove root[MAX_MOVES];
    int nroot;
    int rootidx[NCELL];     // -1 = 根の候補でない
    uint8_t tried[NCELL];   // 根で読んだ手
    int rootAlpha, rootDelta;
    int rootPass;           // 根の読みの番号 (窓の読み直しごとに 1 進む)
    int rootDone;           // 1 回以上の反復を終えた (根の置換表の手に、いま並んでいる根の手の先頭を使う)
    int rootEval;
    uint64_t excl_rand[NCELL];
    int excl_ok;
    int seldepth;
} cs;

// 4 方向の並びと向き (§4.2・§4.3): 右、下、右上、右下。+ が「前」、− が「後ろ」。CS_DIDX は線の形の番号 (DIR_OFFSET の番号)
static const int CS_DIR[4] = {1, STRIDE, 1 - STRIDE, 1 + STRIDE};
static const int CS_DIDX[4] = {0, 1, 3, 2};

static int cs_off56[56];
static int cs_offvcf[40], cs_noffvcf;
static int cs_offs_ok;

// 数える物 (§10、G2_CS_STAT=1)
static int cs_stat_on;
static long cs_st[3][32][5];    // [PV/cut/all][⌊d⌋][入った, 手を回した, 読んだ手, beta 切り, 1 手目で beta 切り]
static long cs_st_vcf[2];       // 葉: VCF の攻め、受け

static void cs_offsets_init(void) {
    if (cs_offs_ok) return;
    int n = 0;
    for (int dy = -3; dy <= 3; dy++)
        for (int dx = -3; dx <= 3; dx++)
            if (dx || dy) cs_off56[n++] = dy * STRIDE + dx;
    static const int D8[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};
    for (int k = 0; k < 8; k++) cs_off56[n++] = 4 * D8[k][1] * STRIDE + 4 * D8[k][0];
    // VCF の攻めの手の範囲 (§4.5): 5x5 + 直線 4 マス。dy の昇順、同じ dy は dx の昇順
    n = 0;
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            if (!dx && !dy) continue;
            int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int in5 = ax <= 2 && ay <= 2, line = (dx == 0 || dy == 0 || ax == ay);
            if (in5 || line) cs_offvcf[n++] = dy * STRIDE + dx;
        }
    cs_noffvcf = n;
    cs_offs_ok = 1;
}

static inline int cs_edge_far(const Board *b, int p) {
    int x = pos_x(p), y = pos_y(p);
    return x > 2 && y > 2 && x < b->size - 3 && y < b->size - 3;
}

static inline void cs_cnt_add(int p, int delta) {
    for (int i = 0; i < 56; i++) cs.cnt[p + cs_off56[i]] += (uint16_t)delta;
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
        static Board t;
        t = *b;
        while (t.nmoves > 0) board_undo(&t);
        for (int i = 0; i < b->nmoves; i++) cs_put(&t, b->moves[i], b->cell[b->moves[i]]);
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
    board_area(b, 3, &x0, &x1, &y0, &y1);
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

// 葉の評価 (§1)
static inline int cs_eval(const Board *b) {
    int S = board_side(b), O = opp_color(S);
    int64_t cur = (int64_t)b->vsum[S] - b->vsum[O], prev = cur;
    if (b->nmoves > 0) {
        const int32_t *v = b->sums_before[b->nmoves - 1].vsum;
        prev = (int64_t)v[S] - v[O];
    }
    int64_t v = ((int64_t)csp.ev_n * cur + (int64_t)csp.ev_n * prev) / csp.ev_d;
    if (v > csp.ev_max) v = csp.ev_max;
    if (v < -csp.ev_max) v = -csp.ev_max;
    return (int)v;
}

static inline int cs_dist(int a, int b) {
    if (a < 0 || b < 0) return -1;
    int dx = pos_x(a) - pos_x(b), dy = pos_y(a) - pos_y(b);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx > dy ? dx : dy;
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
        // 連珠: 白は相手に四の手がなければ勝ち、黒はいつも仮に打って確かめる。禁じ手のないルールは §8.1 のとおり
        if (cs_renju ? S == WHITE && ofours == 0 : S == WHITE || ofours == 0) return cs_mate_in(ply + 5);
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
        int hist = CS_ON(CS_OFF_HIST), cm = 0;
        if (pk->stage == CS_ST_43) {
            int empty;
            n = cs_def_43(b, S, O, pk->t43, list, &empty);
            if (empty) pk->stage = CS_ST_NORMAL, n = 0;
        } else if (pk->stage == CS_ST_F4) {
            n = cs_def_f4(b, S, O, list);
        }
        if (pk->stage == CS_ST_NORMAL) {
            n = cs_candidates(b, list);
            cm = hist && pk->prev >= 0;
        } else {
            // 自分の四の手 (受けと重なる点は受けの側から除いてある)
            int cand[CS_MAXMV], nc = cs_candidates(b, cand);
            for (int i = 0; i < nc; i++)
                if (cs_fourish(b, S, cand[i])) list[n++] = cand[i];
        }
        int cmv = cm ? cs.cm_move[O][pk->prev] : -1, cmk = cm ? cs.cm_p4[O][pk->prev] : 0;
        int k = 0;
        for (int i = 0; i < n; i++) {
            int x = list[i];
            if (x == pk->tt) continue;
            int s = cs_table_score(b, S, O, x), px = cs_p4(b, S, x);
            if (hist) s += px >= P4_FLEX3 ? cs.hatk[S][x] / csp.oatk : cs.hq[S][x] / csp.oq;
            if (cm && cmv == x && cmk <= px) s += csp.ocm;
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
    for (int i = 0; i < cs_noffvcf; i++) {
        int x = last + cs_offvcf[i];
        if (b->cell[x] != EMPTY || cs_p4(b, S, x) < pk->vthr || x == pk->tt) continue;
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

// 手数の枝刈りで回しをやめたとき: 残りの手を取り出し続けたときの σ[0] の moveCount と moveP4 (最後に取り出される手) を求める
static void cs_pick_finish(CsPicker *pk, Board *b, int skip, CsStack *ss, int moveCount) {
    int S = board_side(b), last = -1, lastkey = 0;
    for (int j = pk->i; j < pk->n; j++) {
        int x = cs_key_pos(pk->key[j]);
        if (x == skip || (cs_restricted(S) && cs_forbidden(b, x))) continue;
        moveCount++;
        if (last < 0 || pk->key[j] < lastkey) last = x, lastkey = pk->key[j];
    }
    pk->i = pk->n;
    if (last < 0) return;
    ss->moveCount = moveCount;
    ss->p4[BLACK] = (int8_t)cs_p4(b, BLACK, last);
    ss->p4[WHITE] = (int8_t)cs_p4(b, WHITE, last);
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

// ---------------------------------------------------------------- 履歴 (§6.3)

static inline int cs_hbonus(double d) {
    int v = (int)(csp.hb_a * d * d + csp.hb_b * d - csp.hb_c);   // 負のときも 0 の向きに切る
    return v > csp.hb_max ? csp.hb_max : v;
}
static inline void cs_hupd(int16_t *h, int bonus) {
    int ab = bonus < 0 ? -bonus : bonus;
    int v = *h + bonus - (*h * ab) / csp.hrange;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    *h = (int16_t)v;
}
static inline void cs_killer(CsStack *ss, int x) {
    if (ss->killer[0] != x) ss->killer[1] = ss->killer[0], ss->killer[0] = x;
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
    if (cs_stat_on) cs_st_vcf[1]++;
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
    ss->staticEval = -ss[-1].staticEval;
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
    if (cs_stat_on) cs_st_vcf[0]++;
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
        best = se;
        if (e.value != CS_NONE && (e.bound & (e.value > se ? CS_B_LOWER : CS_B_UPPER))) best = e.value;
    } else {
        se = best = ss[-1].move == CS_PASS ? -ss[-1].staticEval : cs_eval(b);
    }
    ss->staticEval = se;
    if (best >= beta) {
        if (!hit) cs_tt_store(b->hash, best, se, 0, CS_B_LOWER, -1, CS_DEPTH_EVAL, ply);
        return best;
    }
    if (pvNode && best > alpha) alpha = best;
    if (!pvNode) {
        int m = csp.vf_a + csp.vf_b * cs_floor(d);
        if (m < csp.vf_c) m = csp.vf_c;
        if (best + m < alpha) {
            if (!hit) cs_tt_store(b->hash, alpha, se, 0, CS_B_UPPER, -1, CS_DEPTH_EVAL, ply);
            return alpha;
        }
    }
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
        cs_tt_prefetch(b->hash ^ board_zobrist(S, m));
        cs_do_move(b, m);
        int v = -cs_vcf_def(-beta, -alpha, d - 1, ply + 1, pvNode);
        cs_undo_move(b);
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
    cs_tt_store(b->hash, best, se, pvNode, bound, bestMove, cs_floor(d > -2 ? d : -2), ply);
    return best;
}

// 深さが尽きた節点 (§3.0、§7.1 のビット 1)
static int cs_leaf(int alpha, int beta, int ply, int pvNode) {
    Board *b = cs.b;
    if (!CS_ON(CS_OFF_LEAFVCF)) {
        if (pvNode) cs.pvlen[ply] = 0;
        int q = cs_quick(b, ply, beta);
        return q ? q : cs_eval(b);
    }
    int S = board_side(b);
    if (b->p4cnt[opp_color(S)][P4_FIVE]) return cs_vcf_def(alpha, beta, 0, ply, pvNode);
    return cs_vcf_atk(alpha, beta, 0, ply, pvNode);
}
static int cs_leaf_atk(int alpha, int beta, int ply, int pvNode) {
    if (!CS_ON(CS_OFF_LEAFVCF)) {
        if (pvNode) cs.pvlen[ply] = 0;
        int q = cs_quick(cs.b, ply, beta);
        return q ? q : cs_eval(cs.b);
    }
    return cs_vcf_atk(alpha, beta, 0, ply, pvNode);
}

// ---------------------------------------------------------------- 節点 (§3)

static int cs_search(int alpha, int beta, double d, int ply, int pvNode, int cutNode) {
    Board *b = cs.b;
    Ctx *c = cs.c;
    CsStack *ss = &cs.stack[ply + 4];
    int rootNode = ply == 0;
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
    int ntype = pvNode ? 0 : cutNode ? 1 : 2;
    int di = (int)d > 31 ? 31 : (int)d;
    if (cs_stat_on) cs_st[ntype][di][0]++;

    // §3.2 置換表
    int skip = ss->skip;
    uint64_t key = b->hash ^ (skip >= 0 ? cs.excl_rand[skip] : 0);
    CsTTE e;
    int tthit = cs_tt_probe(key, ply, &e);
    int ttValue = e.value, ttMove = e.move;
    if (rootNode && cs.rootDone) ttMove = cs.root[0].pos;
    if (skip < 0) ss->ttPv = pvNode || (tthit && e.pv);
    ss[1].ttPv = 0;
    if (!pvNode && tthit && e.depth >= d && ttValue != CS_NONE && (e.bound & (ttValue >= beta ? CS_B_LOWER : CS_B_UPPER))) {
        if (ttMove >= 0 && b->cell[ttMove] == EMPTY && !t4 && cs_p4(b, S, ttMove) < P4_FLEX3) {
            int bonus = cs_hbonus(d);
            if (ttValue >= beta) cs_hupd(&cs.hq[S][ttMove], bonus), cs_killer(ss, ttMove);
            else cs_hupd(&cs.hq[S][ttMove], -bonus);
        }
        return ttValue;
    }

    // §3.3 静的評価
    ss[2].killer[0] = ss[2].killer[1] = -1;
    int eval = CS_NONE, improvement = 0;
    if (t4) {
        ss->staticEval = -ss[-1].staticEval;
    } else if (!rootNode) {
        if (tthit) {
            int se = e.eval != CS_NONE ? e.eval : cs_eval(b);
            ss->staticEval = se;
            eval = (ttValue != CS_NONE && (e.bound & (ttValue > se ? CS_B_LOWER : CS_B_UPPER))) ? ttValue : se;
        } else {
            ss->staticEval = eval = cs_eval(b);
            if (skip < 0) cs_tt_store(key, CS_NONE, eval, ss->ttPv, CS_B_NONE, -1, CS_DEPTH_EVAL, ply);
        }
        improvement = ss->staticEval - ss[-2].staticEval;
    } else {
        ss->staticEval = cs.rootEval;
    }
    int improving = improvement > 0;

    if (!t5) {
        // §3.4 VCF での見切り
        if (CS_ON(CS_OFF_RAZOR) && !pvNode && (alpha < SCORE_WIN_MIN || !tthit)) {
            int r = d * 10 < csp.raz_d ? cs_floor(csp.raz_a * d) + csp.raz_b : 32767;   // 深い節点の差は 32767 (eval が「なし」のときに当たる)
            if (r < 0) r = 0;
            if (eval + r < alpha) return cs_leaf_atk(alpha, alpha + 1, ply, 0);
        }
        // §3.5 子の見切り
        if (CS_ON(CS_OFF_FUT) && !pvNode && eval < SCORE_WIN_MIN && beta > -SCORE_WIN_MIN &&
            !(ss[-2].p4[S] >= P4_BLOCK4 && ss[-4].p4[S] >= P4_BLOCK4)) {
            int F = cs_floor((csp.fut_a - csp.fut_b * (cutNode && !tthit)) * ((d - 1) - improving));
            if (F < 0) F = 0;
            if (eval - F >= beta) return eval;
        }
        // §3.6 null の読み
        if (CS_ON(CS_OFF_NULL) && !pvNode && !t4 && skip < 0 && eval >= beta && ss[-1].move != CS_PASS && d >= csp.nm_d) {
            int fd = cs_floor(d), nm = csp.nm_a - (csp.nm_b * fd < csp.nm_c ? csp.nm_b * fd : csp.nm_c);
            if (ss->staticEval >= beta + nm) {
                double r = csp.nm_r + d / csp.nm_rd;
                ss->move = CS_PASS;
                board_pass(b);
                int v = -cs_search(-beta, -beta + 1, d - r, ply + 1, 0, !cutNode);
                board_pass(b);
                if (c->stop) return 0;
                if (v >= beta) {
                    if (cs_is_mate(v)) v = beta;
                    if (beta < SCORE_WIN_MIN && beta > -SCORE_WIN_MIN) return v;
                    int v2 = cs_search(beta - 1, beta, d - r, ply, 0, 0);
                    if (c->stop) return 0;
                    if (v2 >= beta) return v;
                }
            }
        }
        // §3.7 PV の深さの加減
        if (CS_ON(CS_OFF_PVD)) {
            if (!rootNode && pvNode && ttMove < 0) d -= csp.pv_tt / 100.0;
            if (pvNode && d > 1 && ttMove >= 0 && tthit) {
                double r = (d - e.depth) * csp.pv_lag / 100.0;
                if (r < 0) r = 0;
                if (r > csp.pv_lagmax) r = csp.pv_lagmax;
                d -= r;
            }
            if (d <= 0) return cs_leaf_atk(alpha, beta, ply, pvNode);
            if (d >= csp.iid_d && ttMove < 0) {
                d -= csp.iid_r / 100.0;
                cs_search(alpha, beta, d - (csp.iid_a + d / 2), ply, pvNode, cutNode);
                if (c->stop) return 0;
                CsTTE e2;
                tthit = cs_tt_probe(key, ply, &e2);   // 引き直しで変えるのは 当たり・値・手だけ (深さ・境界・静的評価は前のまま)
                ttValue = e2.value, ttMove = e2.move;
            }
        }
    }

    // §3.8 手を回す前
    double complexity;
    {
        int sum = 0;
        for (int k = P4_FLEX2; k <= P4_BLOCK4_PLUS; k++) sum += cs_n(b, S, k) + cs_n(b, O, k);
        complexity = cs_lnc[sum < 2047 ? sum : 2047];
    }
    int lfh = CS_ON(CS_OFF_LFH) && !pvNode && cutNode && eval >= beta + csp.lfh_a * cs_floor(d) + csp.lfh_b * t4;
    int prevMove = ss[-1].move;
    int prevOnBoard = prevMove >= 0;
    CsPicker pk;
    cs_pick_init(&pk, b, ttMove, t5, t4 && !t5, prevOnBoard ? prevMove : -1);   // 応手の加点は積み重ねの直前の手だけ

    if (cs_stat_on) cs_st[ntype][di][1]++;
    int moveCount = 0, bestMove = -1, bestValue = -CS_INF, m;
    int atkList[64], natk = 0, quietList[256], nquiet = 0;
    int fhIdx = 0;
    if (rootNode) memset(cs.tried, 0, sizeof cs.tried);
    while ((m = rootNode ? cs_next_root(&pk, b) : cs_next(&pk, b)) >= 0) {
        if (m == skip) continue;
        moveCount++;
        ss->moveCount = moveCount;
        ss->p4[BLACK] = (int8_t)cs_p4(b, BLACK, m);
        ss->p4[WHITE] = (int8_t)cs_p4(b, WHITE, m);
        int p4s = ss->p4[S], p4o = ss->p4[O];
        // §8.2 手の性質
        int fbd = ss->p4[BLACK] == CS_P4_FBD;
        int important = p4s >= P4_FLEX2_2X || p4o >= P4_FLEX3 || fbd;
        int trivial = ss->p4[BLACK] == P4_NONE && ss->p4[WHITE] == P4_NONE;
        int distOppo = cs_dist(m, ss[-1].move), distSelf = cs_dist(m, ss[-2].move);
        int distract = distSelf > 5 && distOppo > 4;
        // §5.1 浅い所の枝刈り
        if (!rootNode && bestValue > -SCORE_WIN_MIN) {
            int fd = cs_floor(d);
            // 手数の枝刈り: 刈った手は bestValue も d も変えないので、以後の手もすべて刈られる (回しをやめても同じ木。速さ)
            // σ[0] の moveCount・moveP4 は、回しを続けたときの最後の手の状態にしておく (§5.2 の除外の読みの後の参照を同じにする)
            if (CS_ON(CS_OFF_MCP) && moveCount >= cs_mc[fd < 1023 ? (fd > 0 ? fd : 0) : 1023] / (2 - improving)) {
                cs_pick_finish(&pk, b, skip, ss, moveCount);
                break;
            }
            if (CS_ON(CS_OFF_TRIV) && d * 10 < csp.triv_d) {
                if (trivial) continue;
                if (t4 && p4o < P4_BLOCK4 && distract) continue;
            }
        }
        // §5.2 延長
        double ext = 0;
        if (t5) ext = csp.ext5 / 100.0;
        else if (CS_ON(CS_OFF_SE) && !rootNode && d >= csp.se_d && m == ttMove && skip < 0 && ttValue != CS_NONE &&
                 ttValue < SCORE_WIN_MIN && ttValue > -SCORE_WIN_MIN && (e.bound & CS_B_LOWER) && e.depth >= d - csp.se_tt) {
            int formerPv = !pvNode && ss->ttPv;
            int sb = ttValue - cs_floor((1 + formerPv) * d);
            if (sb < -SCORE_WIN) sb = -SCORE_WIN;
            ss->skip = m;
            int v = cs_search(sb - 1, sb, d / 2 + formerPv, ply, 0, cutNode);
            ss->skip = -1;
            if (c->stop) return 0;
            if (v < sb) {
                int fd2 = cs_floor(d / 2);
                ext = (!pvNode && v < sb - (csp.se_dbl - (fd2 < csp.se_dblm ? fd2 : csp.se_dblm)) && ss->extraExt < csp.se_xx) ? 2 : 1;
            } else if (sb >= beta) {
                return beta;
            } else if (ttValue >= beta) {
                ext = -csp.se_neg / 100.0;
            }
        } else if (CS_ON(CS_OFF_TTEXT) && m == ttMove) {
            ext = (pvNode ? csp.tte_pv : csp.tte) / 10000.0;
            if (p4s >= P4_BLOCK4 && distSelf <= csp.tte4d) ext += csp.tte4 / 10000.0;
        }
        // ここから先の形の参照は σ[0].moveP4 (一手だけの延長の除外の読みで上書きされていればその値、§5.2)
        int sp4s = ss->p4[S], sp4o = ss->p4[O];
        if (lfh) {
            if (sp4s >= P4_BLOCK4) {
                if (ss[-2].p4[S] >= P4_BLOCK4) ext += 1;
            } else ext -= 1;
        }
        double newDepth = d - 1 + ext;
        ss->move = m;
        ss->extraExt = ss[-1].extraExt + (ext - 1 > 0 ? ext - 1 : 0);
        cs_tt_prefetch(b->hash ^ board_zobrist(S, m));
        cs_do_move(b, m);
        if (cs_stat_on) cs_st[ntype][di][2]++;
        int v = -CS_INF;
        int doLmr = CS_ON(CS_OFF_LMR) && d >= 2 && moveCount > 1 + rootNode;
        if (doLmr) {
            int fd = cs_floor(d);
            double r0 = cs_L[fd < 1023 ? fd : 1023] * cs_L[moveCount < 1023 ? moveCount : 1023], r;
            if (pvNode) {
                r = r0 - (double)(beta - alpha) / (cs.rootDelta > 0 ? cs.rootDelta : 1);
                if (r < 0) r = 0;
            } else r = r0 + (improvement <= 0 && r0 > 1);
            double cx = trivial && distract ? csp.cx1 : trivial ? csp.cx2 : !important ? csp.cx3 : csp.cx4;
            r += complexity * cx / 100.0;
            if (ss->ttPv) r -= csp.r_ttpv / 100.0;
            if (!rootNode && (ply & 1) && bestValue >= -cs.rootAlpha) r += csp.r_noalpha / 100.0;
            if (cutNode && !(!t4 && (m == ss->killer[0] || m == ss->killer[1]) && sp4s < P4_FLEX3)) r += csp.r_cut / 100.0;
            if (t4 && sp4o < P4_BLOCK4) {
                if (distOppo > 4) r += csp.r_far1 / 100.0;
                if (distSelf > 4) r += csp.r_far2 / 100.0;
            }
            if (!t4 && ss[-2].p4[S] >= P4_FLEX3 && (sp4s >= P4_FLEX3 || (distSelf <= 4 && sp4s >= P4_FLEX2_2X))) r -= csp.r_cont / 100.0;
            if (ss->p4[BLACK] == CS_P4_FBD) r -= csp.r_fbd / 100.0;
            int stat = cs.hatk[S][m] + cs.hq[S][m] * 3 / 4 - csp.hr_c;
            ss->statScore = stat;
            r -= (double)stat / (csp.hr_a + csp.hr_b * (d * 10 > csp.hr_d));
            double dr = newDepth - r;
            if (dr > newDepth + 1) dr = newDepth + 1;
            if (dr < 1) dr = 1;
            v = -cs_search(-alpha - 1, -alpha, dr, ply + 1, 0, 1);
            if (!c->stop && v > alpha && dr < newDepth) {
                double D = newDepth - dr;
                int ee = (v > alpha + csp.rr_a + cs_floor(csp.rr_b * D)) + (v > alpha + csp.rr_a + csp.rr_c + cs_floor(csp.rr_d * D)) -
                         (v < bestValue + cs_floor(newDepth));
                if (ss->extraExt >= csp.rr_x) ee = ee < 1 ? ee : 1;
                else ss->extraExt += ee - 1 > 0 ? ee - 1 : 0;
                newDepth += ee;
                if (dr < newDepth) v = -cs_search(-alpha - 1, -alpha, newDepth, ply + 1, 0, !cutNode);
            }
        } else if (!pvNode || moveCount > 1) {
            v = -cs_search(-alpha - 1, -alpha, newDepth, ply + 1, 0, !cutNode);
        }
        if (!c->stop && pvNode && (moveCount == 1 || (v > alpha && (rootNode || v < beta)))) {
            cs.pvlen[ply + 1] = 0;
            v = -cs_search(-beta, -alpha, newDepth, ply + 1, 1, 0);
        }
        cs_undo_move(b);
        if (c->stop) return 0;
        // §2.1 根の手の結果
        if (rootNode) {
            CsRootMove *rm = &cs.root[cs.rootidx[m]];
            rm->last = v;
            rm->pass = cs.rootPass;
            if (moveCount == 1 || v > alpha) {
                rm->score = v;
                rm->pv[0] = m;
                int n = cs.pvlen[1] < 63 ? cs.pvlen[1] : 63;
                memcpy(&rm->pv[1], cs.pv[1], sizeof(int) * n);
                rm->pvlen = n + 1;
            } else rm->score = CS_NONE;
        }
        // §6.1 最善の更新
        if (v > bestValue) {
            bestValue = v;
            if (v > alpha) {
                bestMove = m;
                if (pvNode) cs_pv_update(ply, m);
                if (v >= beta) {
                    fhIdx = moveCount;
                    break;
                }
                alpha = v;
                if (rootNode) cs.rootAlpha = v;
                if (CS_ON(CS_OFF_ADEC) && d > csp.ad_lo && d < csp.ad_hi && v < csp.ad_v && v > -csp.ad_v) d -= 1.0;
            }
        }
        // §6.2 読んだ手の記録
        if (m != bestMove) {
            if (ss->p4[S] >= P4_FLEX3) {
                if (natk < csp.natk) atkList[natk++] = m;
            } else if (!t4) {
                if (nquiet < csp.nquiet) quietList[nquiet++] = m;
            }
        }
    }
    if (cs_stat_on && fhIdx) {
        cs_st[ntype][di][3]++;
        if (fhIdx == 1) cs_st[ntype][di][4]++;
    }

    // §3.10 回し終わった後
    if (moveCount == 0) {
        if (skip >= 0) return alpha;
        int v = t5 ? cs_mated_in(ply + 2) : cs_mated_in(ply + 4);
        if (rootNode)
            for (int i = 0; i < cs.nroot; i++) cs.root[i].score = v;
        cs_tt_store(key, v, ss->staticEval, ss->ttPv, v >= beta ? CS_B_LOWER : CS_B_UPPER, -1, cs_floor(d), ply);
        return v;
    }
    if (bestMove >= 0) {
        int x = bestMove, bonus = cs_hbonus(d), p4x = cs_p4(b, S, x);
        if (p4x >= P4_FLEX3) cs_hupd(&cs.hatk[S][x], bonus);
        else if (!t4) {
            cs_hupd(&cs.hq[S][x], bonus);
            cs_killer(ss, x);
            for (int i = 0; i < nquiet; i++) cs_hupd(&cs.hq[S][quietList[i]], -bonus);
        }
        for (int i = 0; i < natk; i++) cs_hupd(&cs.hatk[S][atkList[i]], -bonus);
        if (!t5 && prevOnBoard) cs.cm_move[O][prevMove] = (int16_t)x, cs.cm_p4[O][prevMove] = (int8_t)p4x;
    }
    int bound = bestValue >= beta ? CS_B_LOWER : (pvNode && bestMove >= 0) ? CS_B_EXACT : CS_B_UPPER;
    if (bestValue <= alpha) ss->ttPv = ss->ttPv || (ss[-1].ttPv && d > 3);
    else if (d > 3) ss->ttPv = ss->ttPv && ss[1].ttPv;
    if (skip < 0) cs_tt_store(key, bestValue, ss->staticEval, ss->ttPv, bound, bestMove, cs_floor(d), ply);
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
        rm->pos = list[i], rm->score = CS_NONE, rm->last = CS_NONE, rm->pass = 0, rm->pvlen = 1, rm->pv[0] = list[i];
    }
}

static void cs_stat_dump(void) {
    static const char *nt[3] = {"pv", "cut", "all"};
    fprintf(stderr, "cs_stat leaf vcf_atk %ld vcf_def %ld\n", cs_st_vcf[0], cs_st_vcf[1]);
    for (int t = 0; t < 3; t++)
        for (int d = 0; d < 32; d++) {
            long *s = cs_st[t][d];
            if (!s[0]) continue;
            fprintf(stderr, "cs_stat %s d %2d enter %ld loop %ld moves %ld cut %ld cut1 %ld\n", nt[t], d, s[0], s[1], s[2], s[3], s[4]);
        }
}

static void cs_root(Board *b, const SearchLimits *lim, SearchResult *res) {
    Ctx *c = &ctxs[0];
    cs_init_tables(b);
    cs_offsets_init();
    cs_tt_alloc();
    cs_tt_gen++;
    if (!cs.excl_ok) {
        uint64_t s = 0x6373202025ull;
        for (int i = 0; i < NCELL; i++) {
            uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            cs.excl_rand[i] = z ^ (z >> 31);
        }
        cs.excl_ok = 1;
    }
    cs.c = c;
    cs.b = b;
    c->hard_ms = lim->hard_ms > 0 ? lim->hard_ms : 1 << 30;
    c->max_nodes = lim->max_nodes;
    cs_stat_on = getenv("G2_CS_STAT") && atoi(getenv("G2_CS_STAT")) > 0;
    memset(cs_st, 0, sizeof cs_st);
    memset(cs_st_vcf, 0, sizeof cs_st_vcf);
    memset(cs.hatk, 0, sizeof cs.hatk);
    memset(cs.hq, 0, sizeof cs.hq);
    for (int i = 0; i < 3; i++)
        for (int p = 0; p < NCELL; p++) cs.cm_move[i][p] = -1;
    memset(cs.cm_p4, 0, sizeof cs.cm_p4);
    cs_cnt_rebuild(b);
    cs.seldepth = 0;
    cs.rootEval = cs_eval(b);
    memset(cs.stack, 0, sizeof cs.stack);
    for (int i = 0; i < CS_MAXPLY + 12; i++) {
        cs.stack[i].move = -1;
        cs.stack[i].skip = -1;
        cs.stack[i].killer[0] = cs.stack[i].killer[1] = -1;
    }
    for (int k = 1; k <= 4; k++) cs.stack[4 - k].staticEval = (k & 1) ? -cs.rootEval : cs.rootEval;
    cs.rootDone = 0;
    cs.rootPass = 0;
    for (int p = 0; p < NCELL; p++) cs.rootidx[p] = -1;
    cs_root_candidates(b);
    if (cs.nroot == 0) {
        // 禁じ手でない空点もない (黒番で残りがすべて本当の禁じ手): 番地の昇順で最初の空点。どれでも負けなので読まない
        for (int y = 0; y < b->size; y++)
            for (int x = 0; x < b->size; x++)
                if (b->cell[to_pos(x, y)] == EMPTY) {
                    res->move = res->pv[0] = to_pos(x, y);
                    res->pvlen = 1;
                    res->score = cs_mated_in(2);
                    res->reason = "cs";
                    res->ms = (int)(now_ms() - c->t0);
                    return;
                }
    }
    for (int i = 0; i < cs.nroot; i++) cs.rootidx[cs.root[i].pos] = i;
    res->move = cs.root[0].pos;
    res->score = 0;
    res->reason = "cs";

    int prevValue = CS_NONE, mateIt = -1, oneIt = -1;
    int maxd = lim->max_depth > 0 ? lim->max_depth : csp.max_depth;
    if (maxd > csp.max_depth) maxd = csp.max_depth;
    for (int D = 2; D <= maxd; D++) {
        if (D > 2 && lim->soft_ms > 0 && now_ms() - c->t0 >= lim->soft_ms) break;
        int delta = csp.asp_delta, alpha = -CS_INF, beta = CS_INF, fh = 0, v = 0;
        if (D >= csp.asp_d && prevValue != CS_NONE) {
            alpha = prevValue - delta, beta = prevValue + delta;
            if (alpha < -CS_INF) alpha = -CS_INF;
            if (beta > CS_INF) beta = CS_INF;
        }
        for (;;) {
            int adj = D - fh / csp.asp_fh;
            if (adj < 1) adj = 1;
            cs.rootDelta = beta - alpha;
            cs.rootAlpha = alpha;
            cs.rootPass++;
            v = cs_search(alpha, beta, adj, 0, 1, 0);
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
            if (v <= alpha) {
                beta = (alpha + beta) / 2;
                alpha = v - delta;
                fh = 0;
            } else if (v >= beta) {
                beta = v + delta;
                fh++;
            } else break;
            if (alpha < -CS_INF) alpha = -CS_INF;
            if (beta > CS_INF) beta = CS_INF;
            delta = delta * (3 + (v < 0 ? -v : v) / 1024) / 4 + csp.asp_add;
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
            if (cs.root[i].last > -SCORE_WIN_MIN) nonlosing++;
        if (cs_stat_on) fprintf(stderr, "cs_stat iter depth %d nodes %ld score %d move %d,%d\n", D, c->nodes, best->score, pos_x(best->pos), pos_y(best->pos));
        if (lim->verbose) {
            double ms = now_ms() - c->t0;
            fprintf(stderr, "cs depth %2d sel %2d score %6d nodes %9ld nps %8.0f time %6.0f pv", D, cs.seldepth, best->score, c->nodes,
                    ms > 0 ? c->nodes / ms * 1000 : 0, ms);
            for (int i = 0; i < best->pvlen && i < 12; i++) fprintf(stderr, " %d,%d", pos_x(best->pv[i]), pos_y(best->pv[i]));
            fprintf(stderr, "\n");
        }
        if (mateIt < 0 && cs_is_mate(best->score)) mateIt = D;
        if (oneIt < 0 && nonlosing == 1) oneIt = D;
        if (mateIt >= 0 && D >= mateIt + csp.mate_it) break;
        if (oneIt >= 0 && D >= oneIt + csp.one_it) break;
    }
    res->nodes = c->nodes;
    res->seldepth = cs.seldepth;
    res->ms = (int)(now_ms() - c->t0);
    if (cs_stat_on) cs_stat_dump();
}
