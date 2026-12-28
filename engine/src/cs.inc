// cs.inc: 新しく独立した α-β 探索の芯 cs (p_cs = 1、既定は 0 = 使わない)。search.c が rc.inc の後に #include する。
//
// 骨組みは docs/CORE_SPEC.md、係数と部品ごとの式は docs/CORE_COEF.md (G2 の測定から決めた値。食い違えばこちらを取る)。
// この 2 つと G2 のソースだけから書いた (外部のエンジンのコードは見ていない)。
// 節の番号 (§3.4 など) は CORE_SPEC.md の節。仕様があいまいな所の決め方は CORE_SPEC.md §11 に書いた。
//
// 使う G2 の部品: 盤 (board_move/board_undo、pat/pat4/p4cnt/vsum/sums_before、board_is_forbidden、hash)、
// 時間とノードの止め (check_time と Ctx の nodes/stop/max_nodes/hard_ms)、find_on_lines / find_unique_cell / legal。
// 評価・置換表・履歴・手の生成と並べ方・反復深化はすべて cs のもの。1 スレッドだけ。

// ---------------------------------------------------------------- 調整値 (CORE_COEF.md §2)

static struct {
    int on;         // p_cs: 1 = 根の下の探索をすべて cs で行う
    int off;        // p_cs_off: 段を切るビット (CORE_SPEC §10)
    // 手数の上限: N = ⌊(mc_a + mc_b·d) / 10⌋
    int mc_a, mc_b;
    int mc_na, mc_nb;   // PV・T4 でなく improving でない節点だけの上限 (両方 0 = 使わない、THINKING_LOG 15.95 の L-2)
    int r_ni;           // 同じ節点の削りに足す量 (/100、R-2)
    // 削り (/100): r = lmr_a + lmr_b·ln(d)·ln(n)、T4 でなく自分の側の等級 < r_wkg なら + r_weak、PV なら − r_pv。履歴は − h / r_hist
    int lmr_a, lmr_b, r_weak, r_wkg, r_pv, r_hist;
    int hmean;      // 1 = 削りの履歴 h から、節点の先頭 min(手の数, floor(8 + 2·d)) 手の平均を引く
    // 高いほうの見切り: d ≤ fut_d で F = fut_a·d (improving なら fut_b·d)
    int fut_a, fut_b, fut_d;
    // 根の窓: 深さ asp_d から、半幅 asp_w、広げた半幅が asp_inf 以上なら無限
    int asp_d, asp_w, asp_inf;
    // 根の読み方の候補 (THINKING_LOG 15.97、0 = 使わない)
    int asp_wl;         // > 0: 下の半幅の初めの値 (0 = asp_w と同じ、15.98 の Y-3)
    int asp_g;          // 外れた側の広げ方 (%)
    int asp_sh;         // 上に外れた回数 (この値まで) だけ、読み直しを浅くする。下に外れたら元の深さ (Y-1)
    int asp_lb;         // 1 = 下に外れたら beta を前の値まで下げる (1 反復に 1 回、Y-1)
    int rt_half;        // 1 = 根の 3 番目以降の削りを半分 (X-2)
    int rt_last;        // > 0: 残りが直前の反復の rt_last % より少なければ、深くせず同じ深さで残りの手を広く読む (X-3、深さ 10 以上)
    int rt_drop;        // > 0: 先頭の手の値が前の反復より rt_drop 以上落ちた読みだけ、削りを半分 (X-4)
    int rt_sort;        // 1 = 根の 2 番目以降を、前の反復で使ったノードの多い順に並べる (X-5)
    int asp_up;         // 1 = 上に外れたら読み直さず次の深さへ進み、次の半幅を 2 倍 (THINKING_LOG 15.96 の W-1)
    int asp_lo;         // 1 = 根の先頭の手が下に外れたら、残りの手より先にその手だけ読み直す (W-2)
    int asp_dyn;        // > 0 なら半幅 = asp_dyn + 直前 2 回の値の動きの大きいほう (W-3、asp_up と一緒に使う)
    // 履歴: b = min(hb_a·d + hb_q·d², hb_max)、範囲 hrange、並べ方に ohist·h / hrange
    int hb_a, hb_q, hb_max, hrange, ohist;
    // 並べ方: 応手の加点、自分の側と相手の側の表の点の重み (重みを変えるときは ohist と ocm も比例して直す)
    int ocm, ow_s, ow_o;
    int ot[P_COUNT];   // 線の形ごとの点 (DEAD..F5、CORE_SPEC §4.4)
    // T5 の節点の延長 (/100)
    int ext5;
    // 反証の筋 (THINKING_LOG 16.145 案 CF、既定は 0): ビット 1 = 筋の升の手は n·10/cf_div 番目として削る、2 = 手数の上限も同じ順番で数える、
    // 4 = 筋に触らない弱い手を n·cf_mul/10 番目として削る
    int cf, cf_div, cf_mul;
    // 後ろの順番での成績 (案 RH、既定は 0): 並べ方と削りの履歴を、2 番目以降で読んで切れた割合 (全体との差) に置き換える
    int rh;
    // 16.146 (並べ方の外の形ごとの成績): sn = 高いほうの見切りの幅を、盤の脅威の組ごとに外れの割合が sn% になるよう動かす
    // rr = 削った読みが上に出た割合を形ごとに数え、削りを rr/100·ln(割合の比) 直す。ws = 手数の上限を、手の成績で ±ws% 動かす
    int sn, rr, ws;
    int rq;       // RQ: 直前の相手の手 (1)、2 手前の自分の手 (2) からの位置のずれ × 形の成績を、RP の見積もりとの差で数えて足す
    int rk;       // 案 RK: 攻めの手 (三以上) と静かな手を分けて数える (1)。攻めの手で切れた節点では、静かな手の外れを数えない (2)
    int rs, rp;   // 案 RS: 期待との差で数える (1 = 順番、2 = 静的な点の開き)。案 RP: 形ごとに数える (値 = 升の成績を信じる重み)
    // 筋から履歴へ (16.145 3 巡目、既定は 0、%): la = 節点を切った筋で同じ側が後から打つ手に、手順ごとに la% ずつ減らして加点する。
    // df = 全部の手が負けた節点で、相手の筋の升を負けた側の履歴に、df% から同じように減らして加点する
    int la, df;
    // 占めた升の値打ち (既定は 0): 葉の評価の「黒が占めたとき − 白が占めたとき」の平均の差 (葉の評価の標準偏差が単位) × oc を並べ方に足す (±oc で切る)
    int oc;
    // 詰み・負けない手 1 つの反復の後、あと何回で止めるか。反復の最大の深さ
    int stop_it, max_depth, stop_one;
} csp = {
    .on = 0, .off = 0,
    .mc_a = 80, .mc_b = 20,
    .lmr_a = 50, .lmr_b = 60, .r_weak = 50, .r_wkg = 5, .r_pv = 100, .r_hist = 8192, .hmean = 0,
    .fut_a = 500, .fut_b = 200, .fut_d = 5,
    .asp_d = 4, .asp_w = 400, .asp_inf = 3200, .asp_g = 200,
    .hb_a = 128, .hb_q = 0, .hb_max = 1024, .hrange = 8192, .ohist = 60,
    .ocm = 30, .ow_s = 2, .ow_o = 1,
    .ot = {-1, 0, 0, 1, 1, 3, 6, 12, 24, 96, 96, 384},
    .ext5 = 100,
    .cf = 0, .cf_div = 25, .cf_mul = 13, .sn = 0, .rr = 0, .ws = 0, .rq = 0, .rh = 0, .rk = 0, .rs = 0, .rp = 0, .la = 0, .df = 0, .oc = 0,
    .stop_it = 1, .stop_one = 1, .max_depth = 99,
};

// 段を切るビット (CORE_SPEC §10)
enum { CS_OFF_LEAFVCF = 1, CS_OFF_FUT = 4, CS_OFF_MCP = 8, CS_OFF_EXT5 = 16, CS_OFF_LMR = 512, CS_OFF_HIST = 262144 };
#define CS_ON(bit) (!(csp.off & (bit)))

static int cs_set_param(const char *name, long v) {
    int x = (int)v;
#define CSP(n) else if (!strcmp(name, "cs_" #n)) csp.n = x
    if (!strcmp(name, "cs")) csp.on = x;
    CSP(off);
    CSP(mc_a); CSP(mc_b); CSP(mc_na); CSP(mc_nb); CSP(r_ni);
    CSP(lmr_a); CSP(lmr_b); CSP(r_weak); CSP(r_wkg); CSP(r_pv); CSP(r_hist); CSP(hmean);
    CSP(fut_a); CSP(fut_b); CSP(fut_d);
    CSP(asp_d); CSP(asp_w); CSP(asp_inf); CSP(asp_wl); CSP(asp_g); CSP(asp_sh); CSP(asp_lb); CSP(rt_half); CSP(rt_last); CSP(rt_drop); CSP(rt_sort); CSP(asp_up); CSP(asp_lo); CSP(asp_dyn);
    CSP(hb_a); CSP(hb_q); CSP(hb_max); CSP(hrange); CSP(ohist);
    CSP(ocm); CSP(ow_s); CSP(ow_o);
    CSP(ext5);
    CSP(cf); CSP(cf_div); CSP(cf_mul); CSP(sn); CSP(rr); CSP(ws); CSP(rq); CSP(rh); CSP(rk); CSP(rs); CSP(rp); CSP(la); CSP(df); CSP(oc);
    CSP(stop_it); CSP(stop_one); CSP(max_depth);
    else if (!strncmp(name, "cs_ot", 5) && name[5] >= '0' && name[5] <= '9' && atoi(name + 5) < P_COUNT) csp.ot[atoi(name + 5)] = x;
    else return 0;
#undef CSP
    // 履歴の表は int16、0 で割らない。根の窓は必ず開く
    if (csp.hrange < 1) csp.hrange = 1;
    if (csp.hrange > 32767) csp.hrange = 32767;
    if (csp.hb_max > csp.hrange) csp.hb_max = csp.hrange;
    if (csp.r_hist < 1) csp.r_hist = 1;
    if (csp.asp_w < 1) csp.asp_w = 1;
    if (csp.cf_div < 10) csp.cf_div = 10;
    if (csp.cf_mul < 10) csp.cf_mul = 10;
    return 1;
}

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
        o->depth = (int)e->depth - 20;
        return 1;
    }
    o->hit = 0, o->value = CS_NONE, o->eval = CS_NONE, o->move = -1, o->bound = CS_B_NONE, o->depth = CS_DEPTH_MISS;
    return 0;
}

static void cs_tt_store(uint64_t key, int value, int eval, int bound, int move, int depth, int ply) {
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
    e->mvf = (uint16_t)(((move + 1) & 0x3FF) | bound << 10);
    e->depth = (uint8_t)(depth + 20);
    e->gen = cs_tt_gen;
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

// その節点の値を決めた手の並び (両者の手、先の手から)
#define CS_LINE 12
typedef struct { int n; int16_t m[CS_LINE]; } CsLine;

static struct {
    Ctx *c;
    Board *b;
    CsStack stack[CS_MAXPLY + 12];
    int16_t hist[3][NCELL];     // 履歴 [手番の色][升]
    int16_t cm[3][NCELL];       // 応手 [相手の色][相手の直前の升] (-1 = なし)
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
    int rootidx[NCELL];
    unsigned snTick;     // -1 = 根の候補でない
    uint8_t tried[NCELL];   // 根で読んだ手
    int rootWide;           // rt_last の広げる読み: 1 = 削り半分、2 = 削りなし (先頭の手は読まない)
    int rootDrop;           // この読みで先頭の手が rt_drop 以上落ちた
    long rootN[NCELL], rootNprev[NCELL];   // 根の手に使ったノード (今の反復、前の反復)
    int16_t rootOrd[NCELL]; // rt_sort の順
    int rootOrdN, rootOrdNew, rootOrdI;
    int rootC, rootWl;      // 根の窓の中心と下の半幅 (asp_lo が根の中で広げる)
    int rootPass;           // 根の読みの番号 (窓の読み直しごとに 1 進む)
    int rootDone;           // 1 回以上の反復を終えた (根の置換表の手に、いま並んでいる根の手の先頭を使う)
    int seldepth;
    CsLine line[CS_MAXPLY + 12];    // [根からの手数] その節点の値を決めた筋 (案 CF)
    float rhA[3], snM[2][36], rrn[8][256], rrh[8][256], rrN[8], rrH[8], rhC[3], rhN[3], rkc[2][3][NCELL], rkn[2][3][NCELL], rkC[2][3], rkN[2][3], rhe[3][NCELL], rsC[64], rsN[64];
    struct { float d, n; } rh2[3][NCELL], rp2[3][256][NCELL], rq2[2][3][16][256];   // 案 RP: 期待との差の重み・読んだ重み (形ごと)     // 案 RH: 2 番目以降で読んで切れた重み・読んだ重み (升ごと、全体)
    float ocs[3][NCELL], ocn[3][NCELL], ocS, ocQ, ocN;      // 案 OC: 葉の評価 (黒から見た値) の和と数 (占めた色と升ごと、全体。ocQ は 2 乗の和)
    unsigned ocTick;
    int rootn;              // 根の石の数
} cs;

// 4 方向の並びと向き (§4.2・§4.3): 右、下、右上、右下。+ が「前」、− が「後ろ」。CS_DIDX は線の形の番号 (DIR_OFFSET の番号)
static const int CS_DIR[4] = {1, STRIDE, 1 - STRIDE, 1 + STRIDE};
static const int CS_DIDX[4] = {0, 1, 3, 2};

static int cs_off56[56];
static int cs_offvcf[40], cs_noffvcf;
static int cs_offs_ok;

// 数える物 (§10、G2_CS_STAT=1)
static int cs_stat_on;
static long cs_st[2][32][5];    // [PV/PV でない][⌊d⌋][入った, 手を回した, 読んだ手, beta 切り, 1 手目で beta 切り]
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

static inline int cs_hval(int S, int x, int ps, int po);
static int cs_oc(int x);
static void cs_hval_all(const Board *b, int S, int O, const int *list, int n, int *out);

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
        int hist = CS_ON(CS_OFF_HIST), cmv = hist && pk->prev >= 0 ? cs.cm[O][pk->prev] : -1;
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
        int k = 0, hs[CS_MAXMV];
        if (hist) cs_hval_all(b, S, O, list, n, hs);
        for (int i = 0; i < n; i++) {
            int x = list[i];
            if (x == pk->tt) continue;
            int s = cs_table_score(b, S, O, x);
            if (hist) s += hs[i];
            if (x == cmv) s += csp.ocm;
            if (csp.oc) s += cs_oc(x);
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

// 根: 取り出しの順に根の候補だけを返し、取り出しが生成しなかった根の候補は最後に根の並びの順に返す
static int cs_next_root0(CsPicker *pk, Board *b) {
    int m;
    while ((m = cs_next(pk, b)) >= 0)
        if (cs.rootidx[m] >= 0 && !cs.tried[m]) { cs.tried[m] = 1; return m; }
    for (int i = 0; i < cs.nroot; i++)
        if (!cs.tried[cs.root[i].pos]) { cs.tried[cs.root[i].pos] = 1; return cs.root[i].pos; }
    return -1;
}

static int cs_next_root(CsPicker *pk, Board *b) {
    if (!csp.rt_sort) return cs_next_root0(pk, b);
    if (cs.rootOrdNew) {   // 反復の最初の読みで、今の順を取り出してから、前の反復のノードの多い順に (同じなら今の順)
        cs.rootOrdNew = 0;
        int m, k = 0;
        while ((m = cs_next_root0(pk, b)) >= 0) cs.rootOrd[k++] = (int16_t)m;
        cs.rootOrdN = k;
        for (int i = 1; i < k; i++) {
            int16_t t = cs.rootOrd[i];
            int j = i - 1;
            while (j >= 0 && cs.rootNprev[cs.rootOrd[j]] < cs.rootNprev[t]) { cs.rootOrd[j + 1] = cs.rootOrd[j]; j--; }
            cs.rootOrd[j + 1] = t;
        }
        memset(cs.tried, 0, sizeof cs.tried);
        cs.rootOrdI = 0;
    }
    if (cs.rootDone && !cs.tried[cs.root[0].pos]) { cs.tried[cs.root[0].pos] = 1; return cs.root[0].pos; }
    while (cs.rootOrdI < cs.rootOrdN) {
        int m = cs.rootOrd[cs.rootOrdI++];
        if (!cs.tried[m]) { cs.tried[m] = 1; return m; }
    }
    return -1;
}

// ---------------------------------------------------------------- 履歴 (§6.2)

static inline int cs_hbonus(double d) {
    double v = csp.hb_a * d + csp.hb_q * d * d;
    return v < csp.hb_max ? (int)v : csp.hb_max;
}
static inline void cs_hupd(int16_t *h, int b) { *h = (int16_t)(*h + b - *h * (b < 0 ? -b : b) / csp.hrange); }

// 履歴の点 (−hrange〜hrange)。rh なら後ろの順番での成績
// 升 x の、手 y からのずれの組 (対称をまとめて 14 通り、4 を超えて離れていれば 15)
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
static inline int cs_rel(int x, int y) { return cs_relt[x - y + NCELL]; }
static float cs_rq_val(const Board *b, int S, int x, int q) {
    float r = 0;
    for (int i = 0; i < 2; i++)
        if ((csp.rq >> i & 1) && b->nmoves > i) {
            int y = b->moves[b->nmoves - 1 - i], k = cs_rel(x, y);
            r += cs.rq2[i][S][k][q].d / (cs.rq2[i][S][k][q].n + 64);
        }
    return r;
}
static inline float cs_rp_rate(int S, int x, int q, float all) {
    float r = (cs.rh2[S][x].d + 64 * all) / (cs.rh2[S][x].n + 64) - all;
    return csp.rp ? (cs.rp2[S][q][x].d + csp.rp * r) / (cs.rp2[S][q][x].n + csp.rp) : r;
}
static inline int cs_hval(int S, int x, int ps, int po) {
    if (!csp.rh) return cs.hist[S][x];
    float all = cs.rhA[S], k = 64;     // k = 全体の割合を信じる重み
    if (csp.rk) {
        int a = (csp.rk & 1) && ps >= P4_FLEX3;
        all = cs.rkC[a][S] / (cs.rkN[a][S] + 1e-6f);
        float r = (cs.rkc[a][S][x] + k * all) / (cs.rkn[a][S][x] + k) - all;
        return (int)(csp.hrange * r / (r > 0 ? 1.0001f - all : all + 1e-4f));
    }
    float r = (cs.rh2[S][x].d + k * all) / (cs.rh2[S][x].n + k) - all;
    if (csp.rs) r = (cs.rh2[S][x].d - cs.rhe[S][x]) / (cs.rh2[S][x].n + k);
    if (csp.rp) r = (cs.rp2[S][(ps & 15) << 4 | (po & 15)][x].d + csp.rp * r) / (cs.rp2[S][(ps & 15) << 4 | (po & 15)][x].n + csp.rp);
    if (csp.rq) r += cs_rq_val(cs.b, S, x, (ps & 15) << 4 | (po & 15));
    r = csp.hrange * r / (r > 0 ? 1.0001f - all : all + 1e-4f);
    return r > csp.hrange ? csp.hrange : r < -csp.hrange ? -csp.hrange : (int)r;
}
// 並べ方の履歴の点 (ohist·h / hrange) を候補の全部についてまとめて求める。値は cs_hval を 1 手ずつ呼ぶのと同じ
static void cs_hval_all(const Board *b, int S, int O, const int *list, int n, int *out) {
    if (!csp.rh || csp.rk || csp.rs || csp.rq) {
        for (int i = 0; i < n; i++) out[i] = cs_hval(S, list[i], cs_p4(b, S, list[i]), cs_p4(b, O, list[i]));
    } else {
        float d0[CS_MAXMV], n0[CS_MAXMV], d1[CS_MAXMV], n1[CS_MAXMV];
        const float all = cs.rhA[S], up = 1.0001f - all, dn = all + 1e-4f, k = 64, rp = csp.rp, hr = csp.hrange;
        for (int i = 0; i < n; i++) {
            int x = list[i];
            d0[i] = cs.rh2[S][x].d, n0[i] = cs.rh2[S][x].n;
            if (csp.rp) {
                int q = (cs_p4(b, S, x) & 15) << 4 | (cs_p4(b, O, x) & 15);
                d1[i] = cs.rp2[S][q][x].d, n1[i] = cs.rp2[S][q][x].n;
            }
        }
        for (int i = 0; i < n; i++) d0[i] = (d0[i] + k * all) / (n0[i] + k) - all;
        if (csp.rp)
            for (int i = 0; i < n; i++) d0[i] = (d1[i] + rp * d0[i]) / (n1[i] + rp);
        for (int i = 0; i < n; i++) {
            float r = hr * d0[i] / (d0[i] > 0 ? up : dn);
            r = r > hr ? hr : r;
            r = r < -hr ? -hr : r;
            out[i] = (int)r;
        }
    }
    if (csp.hrange == 8192)
        for (int i = 0; i < n; i++) out[i] = csp.ohist * out[i] / 8192;
    else
        for (int i = 0; i < n; i++) out[i] = csp.ohist * out[i] / csp.hrange;
}
static void cs_rh_record(const Board *b, int S, int O, const int16_t *tried, int n, float w) {
    if (csp.rk) {
        int best = cs_p4(b, S, tried[n - 1]) >= P4_FLEX3;
        for (int i = 1; i < n; i++) {
            int x = tried[i], q = cs_p4(b, S, x) >= P4_FLEX3, a = (csp.rk & 1) && q;
            if ((csp.rk & 2) && best && !q) continue;
            cs.rkn[a][S][x] += w, cs.rkN[a][S] += w;
            if (i == n - 1) cs.rkc[a][S][x] += w, cs.rkC[a][S] += w;
        }
        return;
    }
    float all = (cs.rhC[S] + 1) / (cs.rhN[S] + 4);
    int top = 0, sc[CS_MAXMV];
    if (csp.rs & 2)
        for (int i = 0; i < n; i++) { sc[i] = cs_table_score(b, S, O, tried[i]); if (!i || sc[i] > top) top = sc[i]; }
    for (int i = 1; i < n; i++) {
        int x = tried[i], bin = 0;
        float hit = i == n - 1 ? w : 0, e = all;
        if (csp.rs) {
            if (csp.rs & 1) bin = i < 4 ? i - 1 : i < 6 ? 3 : i < 10 ? 4 : i < 16 ? 5 : 6;
            if (csp.rs & 2) { int g = top - sc[i]; bin |= (g < 4 ? 0 : g < 8 ? 1 : g < 16 ? 2 : g < 32 ? 3 : g < 48 ? 4 : g < 64 ? 5 : g < 96 ? 6 : 7) << 3; }
            e = (cs.rsC[bin] + 64 * all) / (cs.rsN[bin] + 64);
            cs.rsC[bin] += hit, cs.rsN[bin] += w;
            cs.rhe[S][x] += w * e;
        }
        if (csp.rq) {
            int q = (cs_p4(b, S, x) & 15) << 4 | (cs_p4(b, O, x) & 15);
            float t = hit - w * (all + cs_rp_rate(S, x, q, all) + cs_rq_val(b, S, x, q));
            for (int j = 0; j < 2; j++)
                if ((csp.rq >> j & 1) && b->nmoves > j) {
                    int k = cs_rel(x, b->moves[b->nmoves - 1 - j]);
                    cs.rq2[j][S][k][q].d += t, cs.rq2[j][S][k][q].n += w;
                }
        }
        cs.rh2[S][x].n += w, cs.rh2[S][x].d += hit;
        if (csp.rp) {
            int q = (cs_p4(b, S, x) & 15) << 4 | (cs_p4(b, O, x) & 15);
            cs.rp2[S][q][x].d += hit - w * e, cs.rp2[S][q][x].n += w;
        }
    }
    cs.rhN[S] += w * (n - 1), cs.rhC[S] += w;
    cs.rhA[S] = cs.rhC[S] / (cs.rhN[S] + 1e-6f);
}

// ---------------------------------------------------------------- 占めた升の値打ち (案 OC)

static void cs_oc_leaf(const Board *b, int S, int v) {
    if (cs.ocTick++ & 3) return;    // 葉の 4 つに 1 つ
    float e = (float)(S == BLACK ? v : -v);
    cs.ocS += e, cs.ocQ += e * e, cs.ocN += 1;
    for (int i = cs.rootn; i < b->nmoves; i++) {
        int q = b->moves[i], c = b->cell[q];
        cs.ocs[c][q] += e, cs.ocn[c][q] += 1;
    }
}
static int cs_oc(int x) {
    if (cs.ocN < 256) return 0;
    float g = cs.ocS / cs.ocN, var = cs.ocQ / cs.ocN - g * g + 1, sd = CS_EV_MAX, k = 256;
    for (int i = 0; i < 12; i++) sd = (sd + var / sd) / 2;   // 平方根 (libm を使わない)
    float z = ((cs.ocs[BLACK][x] + k * g) / (cs.ocn[BLACK][x] + k) - (cs.ocs[WHITE][x] + k * g) / (cs.ocn[WHITE][x] + k)) / sd;
    return (int)(csp.oc * (z > 1 ? 1 : z < -1 ? -1 : z));
}

// ---------------------------------------------------------------- 反証の筋 (案 CF)

#define CS_LINES (csp.cf | csp.la | csp.df)
static inline void cs_line_set(CsLine *a, int m, const CsLine *k) {
    CsLine t;
    t.n = 1, t.m[0] = (int16_t)m;
    for (int i = 0; i < k->n && t.n < CS_LINE; i++) t.m[t.n++] = k->m[i];
    *a = t;
}
// 履歴に筋の手を貸す: k 番目の手から 1 つおき (同じ側) に、b の pct% ずつ減らして足す
static void cs_line_credit(int S, const CsLine *a, int k, int b, int pct) {
    double f = pct / 100.0;
    for (int i = k; i < a->n; i += 2, f *= pct / 100.0) {
        int w = (int)(b * f);
        if (w < 1) break;
        cs_hupd(&cs.hist[S][a->m[i]], w);
        if (csp.rh) {
            float u = (float)w / csp.hb_a;
            cs.rh2[S][a->m[i]].d += u, cs.rh2[S][a->m[i]].n += u, cs.rhC[S] += u, cs.rhN[S] += u, cs.rhA[S] = cs.rhC[S] / (cs.rhN[S] + 1e-6f);
        }
    }
}
static inline int cs_line_has(const CsLine *a, int x) {
    for (int i = 0; i < a->n; i++)
        if (a->m[i] == x) return 1;
    return 0;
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
    cs.line[ply].n = 0;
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
    if (CS_LINES) cs_line_set(&cs.line[ply], q, &cs.line[ply + 1]);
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
    cs.line[ply].n = 0;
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
        se = best = cs_eval(b);
    }
    if (csp.oc && d == 0) cs_oc_leaf(b, board_side(b), se);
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
        cs_tt_prefetch(b->hash ^ board_zobrist(S, m));
        cs_do_move(b, m);
        int v = -cs_vcf_def(-beta, -alpha, d - 1, ply + 1, pvNode);
        cs_undo_move(b);
        if (c->stop) return 0;
        if (v > best) {
            best = v;
            if (CS_LINES) cs_line_set(&cs.line[ply], m, &cs.line[ply + 1]);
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

// 節点の履歴の平均: 読んだ手 (tried の n 手、今の手を含む) と、残りの上位を合わせて先頭 k 手。初めて削る手の所で 1 回だけ呼ぶ。
// 残りの上位は、取り出しと同じ順になるように並べておく (鍵に番地が入っていて同点がないので、後の取り出しの順は変わらない)
static double cs_hist_mean(CsPicker *pk, int S, const int16_t *tried, int n, int k) {
    long s = 0;
    int c = 0;
    for (; c < n && c < k; c++) s += cs.hist[S][tried[c]];
    for (int i = pk->i; i < pk->n && c < k; i++, c++) {
        int bi = i;
        for (int j = i + 1; j < pk->n; j++)
            if (pk->key[j] > pk->key[bi]) bi = j;
        int t = pk->key[bi];
        pk->key[bi] = pk->key[i];
        pk->key[i] = t;
        s += cs.hist[S][cs_key_pos(t)];
    }
    return c ? (double)s / c : 0;
}

// 見切りの幅の鍵: 両方の側の、三以上を作れる升の数 (0、1〜2、3 以上) と、四と三を兼ねる升の有無
static inline int cs_sn_side(const Board *b, int s) {
    int n = 0, hi = 0;
    for (int k = P4_FLEX3; k <= P4_FLEX3_2X; k++) n += cs_n(b, s, k);
    for (int k = P4_BLOCK4_PLUS; k <= P4_FLEX4; k++) hi += cs_n(b, s, k);
    return (n > 2 ? 2 : n > 0) + 3 * (hi > 0);
}
static int cs_sn_key(const Board *b, int S, int O) { return cs_sn_side(b, S) * 6 + cs_sn_side(b, O); }

// ---------------------------------------------------------------- 節点 (§3)

static int cs_search(int alpha, int beta, double d, int ply, int pvNode) {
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
    cs.line[ply].n = 0;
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
    int di = (int)d > 31 ? 31 : (int)d;
    long *st = cs_st[!pvNode][di];
    if (cs_stat_on) st[0]++;

    // §3.2 置換表
    CsTTE e;
    int tthit = cs_tt_probe(b->hash, ply, &e);
    int ttValue = e.value, ttMove = rootNode && cs.rootDone ? cs.root[0].pos : e.move;
    if (!pvNode && tthit && e.depth >= d && ttValue != CS_NONE && (e.bound & (ttValue >= beta ? CS_B_LOWER : CS_B_UPPER))) {
        if (e.move >= 0) cs.line[ply].n = 1, cs.line[ply].m[0] = (int16_t)e.move;
        return ttValue;
    }

    // §3.3 静的評価 (T4 の節点は評価がない)
    float *snk = 0, snw = 0;
    ss->staticEval = CS_NONE;
    if (!t4) {
        int se = tthit && e.eval != CS_NONE ? e.eval : cs_eval(b);
        ss->staticEval = se;
        if (!tthit && !rootNode) cs_tt_store(b->hash, CS_NONE, se, CS_B_NONE, -1, CS_DEPTH_EVAL, ply);
        // §3.4 高いほうの見切り
        if (CS_ON(CS_OFF_FUT) && !pvNode && d <= csp.fut_d && !cs_is_mate(beta)) {
            int improving = ss[-2].staticEval != CS_NONE && se > ss[-2].staticEval;
            int eval = tthit && ttValue != CS_NONE && (e.bound & (ttValue > se ? CS_B_LOWER : CS_B_UPPER)) ? ttValue : se;
            if (csp.sn && se >= beta && eval == se) {
                snk = &cs.snM[improving][cs_sn_key(b, S, O)];
                double u = (se - beta) / d;
                if (u >= *snk) {
                    if (u > *snk + 75 || (++cs.snTick & 7)) return eval;   // 境目のすぐ外は 8 回に 1 回だけ、見切らずに確かめる
                    snw = 8;
                } else if (u >= *snk - 75) snw = 1;
            } else if (eval - (improving ? csp.fut_b : csp.fut_a) * d >= beta) return eval;
        }
    }

    // §3.5 手の回し
    int prevMove = ss[-1].move;
    CsPicker pk;
    cs_pick_init(&pk, b, ttMove, t5, t4 && !t5, prevMove);
    // T5 の延長: 1 つ前の節点で延長していたらしない
    ss->ext5 = t5 && !ss[-1].ext5 && CS_ON(CS_OFF_EXT5);
    double newDepth = d - 1 + (ss->ext5 ? csp.ext5 / 100.0 : 0);
    int lim = CS_ON(CS_OFF_MCP) && !rootNode ? (int)((csp.mc_a + csp.mc_b * d) / 10) : CS_MAXMV;   // 手数の上限 (§5.1)
    int flat = !pvNode && !t4 && !(ss[-2].staticEval != CS_NONE && ss->staticEval > ss[-2].staticEval);   // improving でない節点
    if (flat && (csp.mc_na || csp.mc_nb) && lim < CS_MAXMV) lim = (int)((csp.mc_na + csp.mc_nb * d) / 10);
    int doLmr = CS_ON(CS_OFF_LMR) && d >= 2;
    double lnd = doLmr ? ln_(d) : 0;

    if (cs_stat_on) st[1]++;
    int n = 0, skipped = 0, bestMove = -1, bestValue = -CS_INF, m, hmDone = 0;
    double hm = 0;
    int16_t tried[CS_MAXMV];    // 読んだ手 (最後が今の手)
    CsLine mine, ref;           // この節点の筋、最初に読んだ手を負かした筋
    mine.n = ref.n = 0;
    int wide = rootNode ? cs.rootWide : 0;
    if (rootNode) memset(cs.tried, 0, sizeof cs.tried), cs.rootOrdI = 0, cs.rootDrop = 0;
    if (wide) cs.tried[cs.root[0].pos] = 1, tried[n++] = (int16_t)cs.root[0].pos, bestValue = alpha;   // 先頭の手は読んである
    while ((m = rootNode ? cs_next_root(&pk, b) : cs_next(&pk, b)) >= 0) {
        int inl = 0;
        if (csp.ws && lim < CS_MAXMV && bestValue > -SCORE_WIN_MIN) {
            if (n * 100 >= lim * (100 + csp.ws)) break;
            if (n * 100 >= lim * (100 + csp.ws * (double)cs_hval(S, m, cs_p4(b, S, m), cs_p4(b, O, m)) / csp.hrange)) continue;
        } else if (n >= lim && bestValue > -SCORE_WIN_MIN) {   // この手から後ろを全部捨てる (cf のビット 2: 筋の升の手だけは順番を割り引いて数える)
            if (!(csp.cf & 2) || !ref.n || (n + skipped + 1) * 10 / csp.cf_div >= lim) break;
            if (!cs_line_has(&ref, m)) { skipped++; continue; }
        }
        tried[n++] = (int16_t)m;
        ss->move = m;
        ss->p4[BLACK] = (int8_t)cs_p4(b, BLACK, m);
        ss->p4[WHITE] = (int8_t)cs_p4(b, WHITE, m);
        double r = 0;
        int rrd = -1, rrq = 0;
        if (doLmr && n >= 2 + rootNode) {   // §5.3 削り
            int k = n + skipped;
            if (csp.cf && ref.n) {
                inl = cs_line_has(&ref, m);
                if (inl) { k = k * 10 / csp.cf_div; if (k < 2) k = 2; }
                else if ((csp.cf & 4) && ss->p4[S] < csp.r_wkg) { k = k * csp.cf_mul / 10; if (k >= CS_MAXMV) k = CS_MAXMV - 1; }
            }
            r = (csp.lmr_a + csp.lmr_b * lnd * cs_lnn[k]) / 100.0;
            if (!t4 && ss->p4[S] < csp.r_wkg) r += csp.r_weak / 100.0;
            if (pvNode) r -= csp.r_pv / 100.0;
            if (flat) r += csp.r_ni / 100.0;
            if (csp.hmean && !hmDone) hm = cs_hist_mean(&pk, S, tried, n, (int)(8 + 2 * d)), hmDone = 1;
            r -= (cs_hval(S, m, ss->p4[S], ss->p4[O]) - hm) / csp.r_hist;
            if (csp.rr) {
                rrd = (int)d / 2 > 7 ? 7 : (int)d / 2, rrq = (ss->p4[S] & 15) << 4 | (ss->p4[O] & 15);
                double all = (cs.rrH[rrd] + 1) / (cs.rrN[rrd] + 16), q = (cs.rrh[rrd][rrq] + 64 * all) / (cs.rrn[rrd][rrq] + 64);
                double a = csp.rr / 100.0 * ln_(q / all);
                r -= a > 1 ? 1 : a < -1 ? -1 : a;
            }
            if (rootNode && (csp.rt_half || cs.rootDrop || wide == 1)) r *= 0.5;
            if (wide == 2) r = 0;
            if (r > d - 1) r = d - 1;
            if (r < 0) r = 0;
        }
        long rn0 = c->nodes;
        cs_tt_prefetch(b->hash ^ board_zobrist(S, m));
        cs_do_move(b, m);
        if (cs_stat_on) st[2]++;
        int v = 0, full = n == 1;
        cs.pvlen[ply + 1] = 0;
        if (!full) {
            v = -cs_search(-alpha - 1, -alpha, newDepth - r, ply + 1, 0);
            if (rrd >= 0 && r > 0 && !c->stop) cs.rrn[rrd][rrq] += 1, cs.rrN[rrd] += 1, cs.rrh[rrd][rrq] += v > alpha, cs.rrH[rrd] += v > alpha;
            if (!c->stop && v > alpha && r > 0) v = -cs_search(-alpha - 1, -alpha, newDepth, ply + 1, 0);
            full = pvNode && v > alpha && v < beta;
        }
        if (!c->stop && full) v = -cs_search(-beta, -alpha, newDepth, ply + 1, pvNode);
        while (rootNode && csp.asp_lo && n == 1 && !c->stop && v <= alpha && cs.rootWl < CS_INF) {   // 先頭の手だけ、下を広げて読み直す
            cs.rootWl = cs.rootWl * 2 >= csp.asp_inf || cs_is_mate(v) ? CS_INF : cs.rootWl * 2;
            alpha = cs.rootWl == CS_INF || cs.rootC - cs.rootWl < -CS_INF ? -CS_INF : cs.rootC - cs.rootWl;
            cs.pvlen[ply + 1] = 0;
            v = -cs_search(-beta, -alpha, newDepth, ply + 1, pvNode);
        }
        cs_undo_move(b);
        if (rootNode) cs.rootN[m] += c->nodes - rn0;
        if (c->stop) return 0;
        if (rootNode && n == 1 && csp.rt_drop > 0 && d >= 4 && cs.rootC != CS_NONE && v <= cs.rootC - csp.rt_drop) cs.rootDrop = 1;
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
        if (csp.cf && n == 1 && v <= alpha) ref = cs.line[ply + 1];
        // §6.1 最善の更新
        if (v > bestValue) {
            bestValue = v;
            if (CS_LINES) cs_line_set(&mine, m, &cs.line[ply + 1]);
            if (v > alpha) {
                bestMove = m;
                if (pvNode) cs_pv_update(ply, m);
                if (v >= beta) break;
                alpha = v;
            }
        }
    }

    // §3.6 回し終わった後
    if (wide) return bestValue;
    if (CS_LINES) cs.line[ply] = mine;
    if (n == 0) {
        bestValue = t5 ? cs_mated_in(ply + 2) : cs_mated_in(ply + 4);
        if (rootNode)
            for (int i = 0; i < cs.nroot; i++) cs.root[i].score = bestValue;
    } else if (bestValue >= beta) {
        // §6.2 切った手は +b、その前に読んだ手は −b、応手に切った手を覚える
        int bonus = cs_hbonus(d);
        for (int i = 0; i < n - 1; i++) cs_hupd(&cs.hist[S][tried[i]], -bonus);
        cs_hupd(&cs.hist[S][bestMove], bonus);
        if (csp.rh && n > 1) cs_rh_record(b, S, O, tried, n, (float)d);
        if (csp.la) cs_line_credit(S, &mine, 2, bonus, csp.la);
        if (prevMove >= 0) cs.cm[O][prevMove] = (int16_t)bestMove;
        if (cs_stat_on) st[3]++, st[4] += n == 1;
    }
    else if (csp.df && bestMove < 0 && !t4) cs_line_credit(S, &mine, 1, cs_hbonus(d), csp.df);
    if (snw > 0) {   // 外れなら幅を広げ、当たりなら狭める。つり合うのは外れの割合が sn% のとき
        float m = *snk + snw * (bestValue < beta ? (100 - csp.sn) : -csp.sn) / 100.0f;
        *snk = m < 50 ? 50 : m > 500 ? 500 : m;
    }
    int bound = bestValue >= beta ? CS_B_LOWER : pvNode && bestMove >= 0 ? CS_B_EXACT : CS_B_UPPER;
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

static void cs_stat_dump(void) {
    static const char *nt[2] = {"pv", "npv"};
    fprintf(stderr, "cs_stat leaf vcf_atk %ld vcf_def %ld\n", cs_st_vcf[0], cs_st_vcf[1]);
    for (int t = 0; t < 2; t++)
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
    cs.c = c;
    cs.b = b;
    c->hard_ms = lim->hard_ms > 0 ? lim->hard_ms : 1 << 30;
    c->max_nodes = lim->max_nodes;
    cs_stat_on = getenv("G2_CS_STAT") && atoi(getenv("G2_CS_STAT")) > 0;
    memset(cs_st, 0, sizeof cs_st);
    memset(cs_st_vcf, 0, sizeof cs_st_vcf);
    memset(cs.hist, 0, sizeof cs.hist);
    if (csp.rq) cs_rel_init();
    for (int i = 0; i < 36; i++) cs.snM[0][i] = csp.fut_a, cs.snM[1][i] = csp.fut_b;
    memset(cs.rrn, 0, sizeof cs.rrn), memset(cs.rrh, 0, sizeof cs.rrh), memset(cs.rrN, 0, sizeof cs.rrN), memset(cs.rrH, 0, sizeof cs.rrH), cs.snTick = 0;
    memset(cs.ocs, 0, sizeof cs.ocs), memset(cs.ocn, 0, sizeof cs.ocn), cs.ocS = cs.ocQ = cs.ocN = 0, cs.ocTick = 0, cs.rootn = b->nmoves;
    memset(cs.rkc, 0, sizeof cs.rkc), memset(cs.rkn, 0, sizeof cs.rkn), memset(cs.rkC, 0, sizeof cs.rkC), memset(cs.rkN, 0, sizeof cs.rkN);
    memset(cs.rhe, 0, sizeof cs.rhe), memset(cs.rsC, 0, sizeof cs.rsC), memset(cs.rsN, 0, sizeof cs.rsN), memset(cs.rp2, 0, sizeof cs.rp2), memset(cs.rq2, 0, sizeof cs.rq2);
    memset(cs.rh2, 0, sizeof cs.rh2), memset(cs.rhA, 0, sizeof cs.rhA), memset(cs.rhC, 0, sizeof cs.rhC), memset(cs.rhN, 0, sizeof cs.rhN);
    memset(cs.cm, -1, sizeof cs.cm);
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
    int upW = 0, v1 = CS_NONE, v2 = CS_NONE;   // 上に外れた後の次の半幅 (0 = なし)、2 回前と 3 回前の値
    int maxd = lim->max_depth > 0 ? lim->max_depth : csp.max_depth;
    if (maxd > csp.max_depth) maxd = csp.max_depth;
    memset(cs.rootN, 0, sizeof cs.rootN);
    cs.rootWide = 0;
    for (int D = 2; D <= maxd; D++) {
        long itN = c->nodes;
        double itT = now_ms();
        memcpy(cs.rootNprev, cs.rootN, sizeof cs.rootN);
        memset(cs.rootN, 0, sizeof cs.rootN);
        cs.rootOrdNew = 1;
        if (D > 2 && lim->soft_ms > 0 && now_ms() - c->t0 >= lim->soft_ms) break;
        // 根の窓: 前の値から下へ wl、上へ wh (CS_INF = 無限)
        int wl = CS_INF, wh = CS_INF, v = 0;
        if (D >= csp.asp_d && prevValue != CS_NONE && !cs_is_mate(prevValue)) {
            int w = csp.asp_w;
            if (csp.asp_dyn > 0) {
                int m1 = v1 == CS_NONE ? 0 : abs(prevValue - v1), m2 = v1 == CS_NONE || v2 == CS_NONE ? 0 : abs(v1 - v2);
                w = (v1 != CS_NONE && cs_is_mate(v1)) || (v2 != CS_NONE && cs_is_mate(v2)) ? csp.asp_inf : csp.asp_dyn + (m1 > m2 ? m1 : m2);
            }
            if (upW > w) w = upW;
            wl = wh = w < csp.asp_inf ? w : CS_INF;
            if (csp.asp_wl > 0) wl = csp.asp_wl;
        }
        int wh0 = wh, upN = 0, lbUsed = 0;
        upW = 0;
        for (;;) {
            int alpha = wl == CS_INF ? -CS_INF : prevValue - wl, beta = wh == CS_INF ? CS_INF : prevValue + wh;
            if (alpha < -CS_INF) alpha = -CS_INF;
            if (beta > CS_INF) beta = CS_INF;
            cs.rootPass++;
            cs.rootC = prevValue;
            cs.rootWl = wl;
            int rD = D - (upN < csp.asp_sh ? upN : csp.asp_sh);
            if (rD < 4) rD = D < 4 ? D : 4;
            v = cs_search(alpha, beta, rD, 0, 1);
            if (cs.rootWl != wl) {   // 根の中で下を広げた
                wl = cs.rootWl;
                alpha = wl == CS_INF || prevValue - wl < -CS_INF ? -CS_INF : prevValue - wl;
            }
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
            if (v <= alpha && alpha > -CS_INF) {
                wl = wl * csp.asp_g / 100 >= csp.asp_inf || cs_is_mate(v) ? CS_INF : wl * csp.asp_g / 100;
                upN = 0;
                if (csp.asp_lb && !lbUsed) wh = 0, lbUsed = 1;
            } else if (csp.asp_up && v >= beta && beta < CS_INF && !cs_is_mate(v)) { upW = wh * 2; break; }
            else if (v >= beta && beta < CS_INF) {
                if (cs_is_mate(v)) wh = CS_INF, upN = 0;
                else {
                    wh = wh == 0 ? wh0 : wh * csp.asp_g / 100;
                    if (wh >= csp.asp_inf) wh = CS_INF;
                    upN++;
                }
            } else break;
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
        v2 = v1, v1 = prevValue;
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
        if (cs_stat_on) fprintf(stderr, "cs_stat iter depth %d nodes %ld score %d move %d,%d\n", D, c->nodes, best->score, pos_x(best->pos), pos_y(best->pos));
        if (lim->verbose) {
            double ms = now_ms() - c->t0;
            fprintf(stderr, "cs depth %2d sel %2d score %6d nodes %9ld nps %8.0f time %6.0f pv", D, cs.seldepth, best->score, c->nodes,
                    ms > 0 ? c->nodes / ms * 1000 : 0, ms);
            for (int i = 0; i < best->pvlen && i < 12; i++) fprintf(stderr, " %d,%d", pos_x(best->pv[i]), pos_y(best->pv[i]));
            fprintf(stderr, "\n");
        }
        // 詰み、または負けない手が 1 つだけの反復が続いたら、あと stop_it 回で止める (崩れたら数え直す)
        decided = cs_is_mate(best->score) || (csp.stop_one && nonlosing == 1) ? decided + 1 : 0;
        if (decided > csp.stop_it) break;
        // X-3: 次の反復が終わりそうになければ、同じ深さで残りの手を広く読んで止める
        if (csp.rt_last > 0 && D >= 10 && cs.nroot > 1 && !cs_is_mate(best->score)) {
            double left, used;
            if (c->max_nodes) left = (double)(c->max_nodes - c->nodes), used = (double)(c->nodes - itN);
            else left = c->hard_ms - (now_ms() - c->t0), used = now_ms() - itT;
            if (left >= csp.rt_last / 100.0 * used || (lim->soft_ms > 0 && now_ms() - c->t0 >= lim->soft_ms)) continue;
            for (int w = 1; w <= 2 && !c->stop; w++) {
                cs.rootWide = w;
                cs.rootPass++;
                cs.rootC = CS_NONE;
                cs_search(cs.root[0].score, CS_INF, D, 0, 1);
                for (int i = 1; i < cs.nroot; i++) {   // 値の高い順の安定な並べ替え
                    CsRootMove t = cs.root[i];
                    if (t.pass != cs.rootPass) t.score = CS_NONE;
                    int j = i - 1;
                    while (j >= 0 && cs.root[j].score < t.score) { cs.root[j + 1] = cs.root[j]; j--; }
                    cs.root[j + 1] = t;
                }
                for (int i = 0; i < cs.nroot; i++) cs.rootidx[cs.root[i].pos] = i;
            }
            cs.rootWide = 0;
            best = &cs.root[0];
            res->move = best->pos;
            res->score = best->score;
            res->pvlen = best->pvlen < MAX_PLY ? best->pvlen : MAX_PLY;
            memcpy(res->pv, best->pv, sizeof(int) * res->pvlen);
            break;
        }
    }
    res->nodes = c->nodes;
    res->seldepth = cs.seldepth;
    res->ms = (int)(now_ms() - c->t0);
    if (cs_stat_on) cs_stat_dump();
}
