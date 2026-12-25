// 探索の組み直し (THINKING_LOG 14 章、仕様は docs/RS_SPEC.md)。search.c から #include する。2026-12-04 から既定で有効 (`p_rs=0` で前の探索)。
//
// 表なし Rapfi (G2 の評価と手の並べ方で動かした Rapfi) が同じノード数で G2 より強いことから、その探索の考え方を
// 言葉の仕様に書き起こし、G2 の盤・評価・手の生成の上に一から組んだもの。Rapfi のコードと定数は使っていない
// (定数はすべてここで決め、同じノード数の対局で合わせる)。
// 段階ごとに調整値で入り切りでき、各段階を同じノード数で表なし Rapfi と比べる:
//   S1 骨組み: 端数の深さ (1 手 = RSU)、置換表、全部の候補 (相手の活三・四には受けと自分の四)、葉は近くの四の静止探索 (ns_ql)
//   S2 手ごとの削り (rs_lmr)、S3 手数の枝刈り (rs_mcp)、S4 子の見切りと VCF での見切り (rs_fut / rs_raz)、
//   S5 履歴 (rs_hist: 主の履歴の加減と 1 手前への応手の履歴)、S6 PV の扱い (rs_iir / rs_aimp / rs_ttext)
#define RSU 4

#ifdef G2_TRACE
// 読み筋の追跡 (15.43): G2_TRPATH="x,y x,y ..." (根の手から) の筋に沿った節点で、筋の次の手の扱い (順位・削り・刈り) を stderr に出す
int tr_path[64], tr_len, tr_on[MAX_PLY + 4];
#define TRP(...) fprintf(stderr, __VA_ARGS__)
#define TR_HERE (ply <= tr_len && tr_on[ply])
#define TR_ON1 tr_on[ply + 1]
#define TR_NEXT(qq) (tr_on[ply + 1] = TR_HERE && ply < tr_len && (qq) == tr_path[ply])
#else
#define TR_HERE 0
#define TR_ON1 0
#define TR_NEXT(qq) ((void)0)
#define TRP(...) ((void)0)
#endif
long rs_stat[16];
long rs_etcs[8];   // 案 NF (16.133): 0 確かめた節点 1 切れる節点 2 その節点の下で読んだノード 3 そのうち実際に beta を超えた節点 4 引いた子 5 子が置換表にあった 6 確かめた節点の下のノード   // 13 = 読み直しで alpha を超えた、14 = IB で 1 段深く、15 = IB で 1 段浅く。12 = 案 IF の ProbCut で切った節点。10 = 案 QN の null の読み、11 = 案 QN の延長。0 = 節点、1 = 葉、2 = futility、3 = razoring、4 = 手数の枝刈り、5 = 削った手、6 = 読み直し
static int16_t rs_cmh[MAX_THREADS][NCELL][NCELL];   // [スレッド][1 手前の相手の手][この手] 応手の履歴
static int16_t rs_fuh[MAX_THREADS][NCELL][NCELL];   // [スレッド][2 手前の自分の手][この手] 続けの手の履歴 (rs_fu)
static int16_t rs_rcm[MAX_THREADS][3][P4_COUNT][P4_COUNT][82];   // rs_rcm: 位置によらない応手の履歴 [色][自分の形][相手の形][1 手前の相手の手からのずれ] (ずれを最後にすると、よく出る形の組の分が近くに集まりキャッシュに入りやすい。17 章)
static uint8_t rs_nmp[MAX_THREADS][MAX_PLY + 2];
#ifdef G2_RDUMP
double rs_eb[3][32][6];
double rs_hn[32][6];
// 診断 (16.131、木の形の比較): 根からの実際の手数ごと [SH_P] と、Knuth-Moore の種類 (PV/cut/all) x 手数の帯ごと [3][6] の数。
// rs_sh[p]: 0 入った (葉でない) 1 葉 (残り 0 で静止探索へ、または打たずに評価) 2 置換表で切れた 3 手を読まずに刈った (見切り・razoring・null move・ProbCut)
//   4 手を回した 5 読んだ手 6 beta 切り 7 alpha 以下 8 削った読み 9 削った読みの読み直し 10 PV の全幅の読み直し
//   11 同じ回 (根の窓 1 回) で既に入った局面 12 前の回に入った局面 13 1 手目で beta 切り 14 beta 切りまでに読んだ手の和 17 相手の五の点を止めるだけの節点
//   18 入ってすぐ手番側の勝ち (親が相手の活三を止めなかった) 19 相手に活三がある節点で手を回した 20 その節点で読んだ手 21 その節点が alpha 以下
// rs_km[種類][帯]: 0 入った 1 置換表で切れた 2 刈った 3 手を回した 4 beta 切り 5 alpha 以下 6 読んだ手
#define SH_P 48
double rs_sh[SH_P][24], rs_km[3][6][8];
int rs_kmt[MAX_PLY + 4];
// 子の終わり方 (16.131): sh_ek[ply] = 1 置換表 2 刈り 3 相手の五を止めるだけ 4 入ってすぐ終わり (手番側の勝ちなど) 5 beta 切り 6 alpha 以下 7 正確な値 8 葉。
// rs_ek[相手の活三あり][親の結果 0 alpha 以下 1 beta 切り][子の終わり方]: 読んだ子の数
uint8_t sh_ek[MAX_PLY + 4];
double rs_ek[2][2][9];
// rs_lf[非 PV][手 0 孤立した四 (四だけで他の線に二も作らず、相手の線もふさがない) 1 ほかの四 2 三・受け 3 静かな手][0 数 1 子のノード 2 alpha を超えた 3 子が葉]、
// rs_lfo = 一番外の孤立した四の下のノード (入れ子を数えない)、rs_lft = 全ノード (下調べ 16.132)
double rs_lf[2][4][4], rs_lfo, rs_lft;
static int rs_lfon[MAX_THREADS];
// 診断 (16.138): 案 SV・TR・RE の否定の試験 (計測版だけ。既定のビルドには入らない)。
// rd_sv[文脈][0 削った読みが alpha 以下で読み直しなし 1 元の深さで確かめた数 (抜き取りの割合で重みを戻した数) 2 確かめで alpha を超えた (削りの外れ、同じ重み) 3 確かめた数 (重みなし)]
//   文脈 = cut 2 × 相手の脅威 2 × 根の側の手番か 2 × 残りの深さの帯 3 × 順位の帯 4 × 手の種類 4 (四・三・受け・静か) × 削りの帯 3 (rd_sv_idx)。
//   確かめは環境変数 G2_SV=K のとき K 手に 1 手 (値は使わず数えるだけ。確かめのノードは本探索のノード数と上限から外し、rd_svn に足す)
// rd_tr[文脈 cut 2 × 脅威 2 × 根の側 2 × 深さ 3][0 混ぜた順位 (生成した手の中の順) 4 以降の beta 切り 1 そのうち式だけの順位で 3 以内 2 表だけの順位で 3 以内
//   3 どちらかで 3 以内 4 削った手 (8 手に 1 手の抜き取り) 5 そのうち 2 つの順位の小さい方が今の順位より前 6 そのとき削りの基本が減る量の和 (手)]
// rd_re[0 前の反復の all 節点で手間の手を覚えた局面に、後の反復で来て決着 (beta 切りか正確な値) した数 1 決着の手が 1 番目に読んだ手
//   2 1 番目以外で決着 3 そのうち決着の手が手間の手 4 そのうち決着の手が 2 番目に読んだ手 5 手間の手 = 2 番目に読んだ手 6 手間の手 = 1 番目に読んだ手 7 覚えた数]
double rd_sv[1152][4], rd_svn, rd_tr[24][7], rd_re[8];
static unsigned rd_svc[MAX_THREADS], rd_trc[MAX_THREADS];
static int rd_svon = -1;
#define RE_TB (1 << 20)
static uint64_t *re_key;
static int16_t *re_mv;
static int8_t *re_rd;
static inline int rd_sv_idx(int cut, int ot, int side, int depth, int rank, int mc, int r) {
    const int db = depth < 4 * RSU ? 0 : depth < 7 * RSU ? 1 : 2;
    const int rk = rank <= 3 ? 0 : rank <= 6 ? 1 : rank <= 12 ? 2 : 3;
    const int rb = r <= RSU ? 0 : r <= 2 * RSU ? 1 : 2;
    return ((((((cut ? 1 : 0) * 2 + (ot ? 1 : 0)) * 2 + (side & 1)) * 3 + db) * 4 + rk) * 4 + mc) * 3 + rb;
}
static inline int rd_tr_idx(int cut, int ot, int side, int depth) {
    return (((cut ? 1 : 0) * 2 + (ot ? 1 : 0)) * 2 + (side & 1)) * 3 + (depth < 4 * RSU ? 0 : depth < 7 * RSU ? 1 : 2);
}
// list[0..n-1] の中での list[i] の、式だけ (value) の順位と、表だけ (score - 16 value。履歴・応手・形 × ずれ・killer) の順位 (1 から)。
// 置換表の手など 2^26 以上の加点のある手は数えない
static void rd_ranks(const Move *list, int n, int i, int *sr, int *dr) {
    const int vi = list[i].value, di = list[i].score - 16 * list[i].value;
    int a = 1, d = 1;
    for (int k = 0; k < n; k++) {
        if (k == i) continue;
        const int dk = list[k].score - 16 * list[k].value;
        if (dk >= (1 << 26)) continue;
        if (list[k].value > vi) a++;
        if (dk > di) d++;
    }
    *sr = a, *dr = d;
}
// 診断 (16.139): 案 GL・EV・FB の否定の試験 (計測版だけ)。確かめた手の記録 (外れはすべて、外れでないものは 16 に 1 つ。w は抜き取りの重み) を
// スレッド 0 だけで集め、その節点が最後に alpha 以下で終わったか (out = 1 効く外れ、0 ほかの手で切れた、-1 分からない) を節点の終わりで書き込む。
// rd_ncm・rd_nh は応手の履歴 [1 手前の相手の手][この手] と主の履歴 [色][この手] を更新した回数 (スレッド 0)。
// rd_ce[帯][0 切れた 1 1 手目で切れた 2 切った手の順の和 3 4 手目以降で切れた 4 そのうち静的な点の順位 3 以内 5 履歴の順位 3 以内 6 FB の対象 (上の 2 手が切れず後で切れた)
//   7 そのうち切った手が残りの手の静的な点の 2 位以内 8 今の順で次の 2 手以内 9 alpha 以下で終わった 10 節点の数 11 4 手目以降で切れたうち静的か履歴の順位 3 以内]
//   帯 = 深さ 3 × 置換表の手 2 × 候補の更新回数の平均 4 × 根からの手数 3 × 根の反復 3 × cut 2 (rd_ce_idx)。4 つに 1 つの節点を数える。
// rd_cs[0 数えた節点 1〜5 静かな手の点の節点の中の標準偏差の和 (静的・主の履歴・応手の履歴・位置によらない応手の履歴・続けの手の履歴) 6 静的な点の絶対値の平均の和 7 履歴の点の絶対値の平均の和]
typedef struct { float w; int8_t miss, cut, ot, mc, out, side; int16_t dp, r, rank, sr, dr, srr, nrem, n, svx; int32_t gap, gaps, gaph, ncm, nh, nbar10; } RdRec;
RdRec *rd_rv;
int rd_rvn, rd_rvcap;
static int rd_pq[MAX_PLY + 4][16], rd_pqn[MAX_PLY + 4];
static unsigned rd_nmc, rd_cec, rd_csc;
static uint16_t rd_ncm[NCELL][NCELL], rd_nh[3][NCELL];
double rd_ce[432][12], rd_cs[8];
static inline int rd_ce_idx(int depth, int tt, double nbar, int ply, int rootd, int cut) {
    const int db = depth < 4 * RSU ? 0 : depth < 7 * RSU ? 1 : 2, nb = nbar < 2 ? 0 : nbar < 16 ? 1 : nbar < 64 ? 2 : 3;
    const int pb = ply <= 3 ? 0 : ply <= 8 ? 1 : 2, rb = rootd <= 8 ? 0 : rootd <= 12 ? 1 : 2;
    return ((((db * 2 + (tt ? 1 : 0)) * 4 + nb) * 3 + pb) * 3 + rb) * 2 + (cut ? 1 : 0);
}
static double rd_sqrt(double x) { if (x <= 0) return 0; double r = x > 1 ? x : 1; for (int i = 0; i < 60; i++) r = 0.5 * (r + x / r); return r; }   // (libm を使わない)
static inline int rd_ncount(int me, int prev, int q) { return rd_nh[me][q] + (prev >= 0 ? rd_ncm[prev][q] : 0); }
static inline void rd_ncnt_add(int me, int prev, int q) {
    if (rd_nh[me][q] < 65535) rd_nh[me][q]++;
    if (prev >= 0 && rd_ncm[prev][q] < 65535) rd_ncm[prev][q]++;
}
void rd16139_dump(FILE *f) {   // g2-test の計測版が 1 局面の終わりに呼ぶ (書いたら消す)
    for (int k = 0; k < rd_rvn; k++) {
        const RdRec *e = &rd_rv[k];
        fprintf(f, "RV %.0f %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", e->w, e->miss, e->out, e->cut, e->ot, e->side, e->mc, e->dp, e->r, e->rank,
                e->sr, e->dr, e->srr, e->nrem, e->n, e->svx, e->gap, e->gaps, e->gaph, e->ncm, e->nh, e->nbar10);
    }
    for (int k = 0; k < 432; k++)
        if (rd_ce[k][10] > 0) {
            fprintf(f, "CE %d", k);
            for (int j = 0; j < 12; j++) fprintf(f, " %.0f", rd_ce[k][j]);
            fprintf(f, "\n");
        }
    fprintf(f, "CS");
    for (int j = 0; j < 8; j++) fprintf(f, " %.1f", rd_cs[j]);
    fprintf(f, "\n");
    rd_rvn = 0, memset(rd_ce, 0, sizeof rd_ce), memset(rd_cs, 0, sizeof rd_cs);
}
#define SH_TB (1 << 22)
static uint64_t *sh_key;
static uint16_t *sh_st;
static uint16_t sh_pass = 1;
long sh_ps_nodes[256];
int sh_ps_depth[256], sh_np;
static inline int sh_band(int p) { return p <= 2 ? 0 : p <= 4 ? 1 : p <= 6 ? 2 : p <= 8 ? 3 : p <= 12 ? 4 : 5; }
static void sh_visit(uint64_t k, int p) {
    if (!sh_key) sh_key = calloc(SH_TB, sizeof(uint64_t)), sh_st = calloc(SH_TB, sizeof(uint16_t));
    uint64_t h = (k ^ (k >> 29)) & (SH_TB - 1);
    for (int g = 0; g < SH_TB; g++, h = (h + 1) & (SH_TB - 1)) {
        if (!sh_st[h]) { sh_key[h] = k, sh_st[h] = sh_pass; return; }
        if (sh_key[h] == k) {
            if (sh_st[h] == sh_pass) rs_sh[p][11]++;
            else rs_sh[p][12]++, sh_st[h] = sh_pass;
            return;
        }
    }
}
void rs_sh_newpass(int depth, long nodes) { sh_pass++; if (sh_np < 256) sh_ps_depth[sh_np] = depth, sh_ps_nodes[sh_np++] = nodes; }
void rs_sh_reset(void) {
    memset(rs_sh, 0, sizeof rs_sh), memset(rs_km, 0, sizeof rs_km), memset(rs_kmt, 0, sizeof rs_kmt);
    if (sh_key) memset(sh_key, 0, SH_TB * sizeof(uint64_t)), memset(sh_st, 0, SH_TB * sizeof(uint16_t));
    sh_pass = 1, sh_np = 0;
}
#define SH(k) (rs_sh[sh_p][k]++)
#define KM(k) (rs_km[kmt][kmb][k]++)
   // 診断 (16.58): all 節点 x 残りの深さ: 回した数・置換表あり・HN あり・読んだ手・HN の順位より後ろの手・置換表の深さの差の和   // 診断 (16.55): [PV/cut/all][残りの深さ][入った・手の回しに来た・読んだ手・最初の読みの深さの減り (手)・beta 切り・1 手目で切り]
#endif
static uint8_t rs_qth[MAX_THREADS][MAX_PLY + 2];      // 案 QN: その手数の節点で相手の 2 手目の脅威があった印
static int rs_qnin[MAX_THREADS];                      // 案 QN: null の読みの中 (入れ子にしない)      // その手数でパス (null move) をした印
static float rs_lmr_tab[64][64];
static int rs_lmr_ok;
static float rs_ln(float x) {
    // 自然対数 (libm を使わない): ln x = 2 atanh((x-1)/(x+1)) の級数
    float y = (x - 1) / (x + 1), y2 = y * y, t = y, s = 0;
    for (int k = 1; k < 60; k += 2) s += t / k, t *= y2;
    return 2 * s;
}
static void rs_lmr_init(void) {
    for (int d = 0; d < 64; d++)
        for (int m = 0; m < 64; m++) rs_lmr_tab[d][m] = (d && m) ? rs_ln((float)d) * rs_ln((float)m) : 0;
    rs_lmr_ok = 1;
}

// 速さ (17.14 案 TF): 置換表の手を先に読み、それで切れたら手を生成しない。切れずに 2 手目が要るときは、その間 (置換表の手の下の読み) に
// 履歴の表へ書いた値をこの記録から元に戻して生成し、また書き戻す。生成した時点の表と同じ値で点を付けるので、並びも読む手の順番も今と同じ (木は変わらない)。
// 記録するのは、置換表の手を読んでいる途中の節点がある間 (rs_jn_act > 0) だけ。入れ子の節点は同じ記録を使い、外の節点が終わるまで消さない
typedef struct { void *p; int32_t old, w; } RsJn;   // w: 4 = int (主の履歴), 2 = int16 (応手・BA・BD の表)
static _Thread_local RsJn *rs_jn;
static _Thread_local int rs_jn_top, rs_jn_cap, rs_jn_act;
static void rs_jn_grow(void) {
    int nc = rs_jn_cap ? rs_jn_cap * 2 : 4096;
    RsJn *p = realloc(rs_jn, sizeof(RsJn) * (size_t)nc);
    if (!p) abort();
    rs_jn = p, rs_jn_cap = nc;
}
static inline void rs_jn_push(void *p, int old, int w) {
    if (rs_jn_top == rs_jn_cap) rs_jn_grow();
    rs_jn[rs_jn_top++] = (RsJn){p, old, w};
}
static void rs_jn_swap(int k) {   // 表の値と記録の値を入れ替える (後ろから順に行うと元に戻り、前から順にもう一度行うと書き戻る)
    RsJn *e = &rs_jn[k];
    if (e->w == 4) { int *h = e->p, t = *h; *h = e->old; e->old = t; }
    else { int16_t *h = e->p; int t = *h; *h = (int16_t)e->old; e->old = t; }
}
static inline void rs_hist_add(int *h, int bonus) {
    // 上限に近いほど増えにくい加算 (値は ±2^14 程度に収まる)
    if (rs_jn_act) rs_jn_push(h, *h, 4);
    int a = bonus < 0 ? -bonus : bonus;
    *h += bonus - *h * a / 16384;
}
static inline void rs_cmh_add(int16_t *h, int bonus) {
    if (rs_jn_act) rs_jn_push(h, *h, 2);
    int a = bonus < 0 ? -bonus : bonus;
    int v = *h + bonus - *h * a / 16384;
    *h = (int16_t)(v > 32000 ? 32000 : v < -32000 ? -32000 : v);
}

// 1 次元の差 (q - prev) からずれの番号を引く表 (割り算を避ける。盤の端をまたぐ差は STRIDE が盤より広いので起きない)
static uint8_t rs_offtab[2 * NCELL];
static uint8_t rs_offtab_f[2 * NCELL];   // 案 BM: 8 通りの対称をたたんだずれ (|dy|,|dx| を小さい順に)
static int rs_offtab_ok;
static void rs_offtab_init(void) {
    for (int d = 0; d < 2 * NCELL; d++) rs_offtab[d] = rs_offtab_f[d] = 81;
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            rs_offtab[NCELL + dy * STRIDE + dx] = (uint8_t)((dy + 4) * 9 + dx + 4);
            int a = dy < 0 ? -dy : dy, e = dx < 0 ? -dx : dx;
            if (a > e) { int t = a; a = e; e = t; }
            rs_offtab_f[NCELL + dy * STRIDE + dx] = (uint8_t)(a * 9 + e);
        }
    rs_offtab_ok = 1;
}
static inline int rs_off(int q, int prev) { return (sp.rs_rfold ? rs_offtab_f : rs_offtab)[NCELL + q - prev]; }

// 案 LD (16.95): 支配された点 (Hex の劣った点の考えを五目並べの窓に当てる)。
// 空点 q の「関係する窓」= q を含む 5 マスの窓で、盤の外にかからず、片方の色の石だけを k 個以上含むもの (両方の色を含む窓は誰の五にもならない)。
// q の関係する窓がすべて 1 本の線 (方向 d) にあれば、それらの窓の共通部分にある別の空点 p は q の窓をすべて含む。p の関係する窓が q より多ければ、
// p に打つ方が q に打つより (自分の五の元にも、相手の窓をふさぐにも) 少なくとも同じだけ良い (窓のハイパーグラフの上の Maker-Breaker の支配)。
// 戻り値: 0 = 支配されない、1 = 支配される、2 = 関係する窓がない
static int rs_relwin(const Board *b, int q, int k, int *dmask, int *lo, int *hi) {
    int n = 0;
    *dmask = 0; *lo = -4; *hi = 4;
    for (int d = 0; d < 4; d++) {
        const int off = DIR_OFFSET[d];
        int c[9];
        for (int t = -4; t <= 4; t++) c[t + 4] = b->cell[q + t * off];
        for (int s = -4; s <= 0; s++) {
            int bk = 0, wh = 0, wall = 0;
            for (int i = 0; i < 5; i++) {
                int v = c[s + i + 4];
                bk += v == BLACK; wh += v == WHITE; wall += v == WALL;
            }
            if (wall || (bk && wh) || bk + wh < k) continue;
            n++;
            *dmask |= 1 << d;
            if (s > *lo) *lo = s;
            if (s + 4 < *hi) *hi = s + 4;
        }
    }
    return n;
}

// 案 LE (16.96): q と a が同じ関係する窓 (盤の中、片方の色の石だけを 1 個以上) に入っているか
static int rs_sharewin_k(const Board *b, int q, int a, int k) {
    if (a < 0) return 0;
    int dx = pos_x(a) - pos_x(q), dy = pos_y(a) - pos_y(q);
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    if (!(dx == 0 || dy == 0 || adx == ady) || (adx > ady ? adx : ady) > 4) return 0;
    int d = dy == 0 ? 0 : dx == 0 ? 1 : (dx > 0) == (dy > 0) ? 2 : 3;
    int t = d == 0 ? dx : dy;   // a = q + t * DIR_OFFSET[d] (d = 3 は x が減る向き)
    if (d == 3) t = dy;
    const int off = DIR_OFFSET[d];
    int lo = t < 0 ? t : 0, hi = t > 0 ? t : 0;
    for (int s = hi - 4; s <= lo; s++) {
        int bk = 0, wh = 0, wall = 0;
        for (int i = 0; i < 5; i++) {
            int v = b->cell[q + (s + i) * off];
            bk += v == BLACK; wh += v == WHITE; wall += v == WALL;
        }
        if (!wall && !(bk && wh) && bk + wh >= k) return 1;
    }
    return 0;
}
static int rs_sharewin(const Board *b, int q, int a) { return rs_sharewin_k(b, q, a, 1); }

static int rs_dominated(const Board *b, int q, int k) {
    int dm, lo, hi;
    int n = rs_relwin(b, q, k, &dm, &lo, &hi);
    if (!n) return 2;
    if (dm & (dm - 1)) return 0;
    int d = dm == 1 ? 0 : dm == 2 ? 1 : dm == 4 ? 2 : 3;
    for (int t = lo; t <= hi; t++) {
        if (!t) continue;
        int p = q + t * DIR_OFFSET[d];
        if (b->cell[p] != EMPTY) continue;
        int dm2, lo2, hi2;
        if (rs_relwin(b, p, k, &dm2, &lo2, &hi2) > n) return 1;
    }
    return 0;
}

static int16_t rs_rfu[MAX_THREADS][3][P4_COUNT][P4_COUNT][82];   // rs_rfu: 位置によらない続けの手の履歴 (2 手前の自分の手からのずれ)
static int16_t rs_rf3[MAX_THREADS][3][82][P4_COUNT][P4_COUNT];   // rs_rf3: 3 手前 (相手の前の手) からのずれ
static int16_t rs_rf4[MAX_THREADS][3][82][P4_COUNT][P4_COUNT];   // rs_rf4: 4 手前 (自分の前の前の手) からのずれ
// 案 DK: 盤が込み合ってから (石が rs_qlp 個以上) だけ、葉で近くの四の静止探索を rs_qlq 手まで読む (0 = 使わない)
#define RS_QL (sp.rs_qlp && b->nmoves >= sp.rs_qlp ? sp.rs_qlq : sp.rs_ql)

// 案 XQ (15.64): 葉の「その場の計算」。手番側から見た、熱い点 (自分の値 + 相手の値が最大の点) を交互に K 手打った後の静的評価。
// 静かな局面の小さな優劣は、次に誰が一番大きい点を取るかで決まることが多いので、静的評価の代わりに短い交換の先の値を見る
static int rs_xq_val(Board *b, int K) {
    int made = 0;
    for (int k = 0; k < K; k++) {
        int s = board_side(b), o = opp_color(s), bq = -1, bv = -1;
        if (b->p4cnt[s][P4_FIVE] || b->p4cnt[o][P4_FIVE] || b->p4cnt[s][P4_FLEX4]) break;
        int fb = s == BLACK && rule_has_forbidden(&b->rule);
        for (int q = 0; q < NCELL; q++) {
            if (b->cell[q] != EMPTY || !b->near[q]) continue;
            int v = g_cell_value[s][board_pidx(b, s, q)] + g_cell_value[o][board_pidx(b, o, q)];
            if (v > bv && !(fb && board_is_forbidden(b, q))) bv = v, bq = q;
        }
        if (bq < 0) break;
        board_move(b, bq);
        made++;
    }
    int v = evaluate(b);
    if (made & 1) v = -v;
    for (int k = 0; k < made; k++) board_undo(b);
    return v;
}
#define RS_COL (sp.rs_rcol ? 1 : me)   // 案 BQ: 黒白で表を共有する
#define RS_SH (sp.rs_rshare & 1 ? 0 : c->id)   // 案 BI: 位置によらない履歴をスレッド間で共有
#define RS_SHC (sp.rs_rshare & 2 ? 0 : c->id)  // 案 BI: 位置つきの応手の履歴も共有
#define RS_RF3(q) rs_rf3[RS_SH][me][rs_off((q), m3)][b->pat4[me][(q)]][b->pat4[op][(q)]]
#define RS_RF4(q) rs_rf4[RS_SH][me][rs_off((q), m4)][b->pat4[me][(q)]][b->pat4[op][(q)]]
// 案 BL: 直前の手の種類 (0 = 静か、1 = 受け、2 = 三、3 = 四、4 = 分からない (根)) で分けた表 (rs_rctx の 1 = 応手、2 = 続けの手)
static int16_t rs_rcx[MAX_THREADS][5][3][82][P4_COUNT][P4_COUNT];
static int16_t rs_rfx[MAX_THREADS][5][3][82][P4_COUNT][P4_COUNT];
#define RS_RFU(q) (*((sp.rs_rctx & 2) ? &rs_rfx[RS_SH][fty][RS_COL][rs_off((q), lastown0)][b->pat4[me][(q)]][b->pat4[op][(q)]] \
                                      : &rs_rfu[RS_SH][RS_COL][b->pat4[me][(q)]][b->pat4[op][(q)]][rs_off((q), lastown0)]))
#define RS_RCM(q) (*((sp.rs_rctx & 1) ? &rs_rcx[RS_SH][pty][RS_COL][rs_off((q), prev)][b->pat4[me][(q)]][b->pat4[op][(q)]] \
                                      : &rs_rcm[RS_SH][RS_COL][b->pat4[me][(q)]][b->pat4[op][(q)]][rs_off((q), prev)]))
// 案 BK: 根の探索のはじめに位置によらない履歴を rs_rage/4096 倍にする (0 = そのまま)
static void rs_age(int id) {
    if (!sp.rs_rage) return;
    int16_t *t[4] = {&rs_rcm[id][0][0][0][0], &rs_rfu[id][0][0][0][0], &rs_rcx[id][0][0][0][0][0], &rs_rfx[id][0][0][0][0][0]};
    long n[4] = {3L * 82 * P4_COUNT * P4_COUNT, 3L * 82 * P4_COUNT * P4_COUNT, 15L * 82 * P4_COUNT * P4_COUNT, 15L * 82 * P4_COUNT * P4_COUNT};
    for (int k = 0; k < 4; k++)
        for (long i = 0; i < n[k]; i++) t[k][i] = (int16_t)(t[k][i] * sp.rs_rage / 4096);
}

// 案 SV (16.138): 抜き取りの確かめで削りを較正する。削った読みが alpha を超えず読み直しもなかった手を、rs_svk 手に 1 手 (残り 6 手より深い節点では
// 1 手ごとに割合を半分) 元の深さで確かめ、alpha を超えたら「外れ」(その値を使う)。外れと確かめの数を文脈 (cut 2 × 相手の脅威 2 × 残りの深さの帯 3 ×
// 順位の帯 4 × 手の種類 4 × 削りの帯 3 = 576) ごとに数え、文脈の外れの割合 p が全体の割合 g の 2 倍になるごとに削りを 1/4 段減らし、半分になるごとに
// 1/4 段増やす (±rs_sva/4 段まで)。p は外れ rs_svp 回分だけ全体の割合へ寄せてから比べる。数はその対局の探索の中だけで数え (新しい対局で消す)、
// 根の探索のはじめに 7/8 にする。学習した値も、前の対局の値も使わない (履歴の表と同じ扱い)
#define RS_SVN 576
static float sv_cv[MAX_THREADS][RS_SVN], sv_cm[MAX_THREADS][RS_SVN], sv_tv[MAX_THREADS], sv_tm[MAX_THREADS];
static int8_t sv_adj[MAX_THREADS][RS_SVN];
static unsigned sv_cnt[MAX_THREADS], sv_upd[MAX_THREADS];
long g_sv_ver, g_sv_miss, g_sv_nodes;   // 記録用 (確かめた数・外れの数・確かめに使ったノード。全スレッドの合計、g2-test が出す)
static inline int rs_sv_ctx(int cut, int ot, int depth, int rank, int mc, int r) {
    const int db = depth < 4 * RSU ? 0 : depth < 7 * RSU ? 1 : 2;
    const int rk = rank <= 3 ? 0 : rank <= 6 ? 1 : rank <= 12 ? 2 : 3;
    const int rb = r <= RSU ? 0 : r <= 2 * RSU ? 1 : 2;
    return (((((cut ? 1 : 0) * 2 + (ot ? 1 : 0)) * 3 + db) * 4 + rk) * 4 + mc) * 3 + rb;
}
static void rs_sv_recalc(int id) {
    if (sv_tm[id] < 16.0f) { memset(sv_adj[id], 0, sizeof sv_adj[id]); return; }   // 外れが 16 回たまるまでは動かさない (全体の割合が定まらない)
    // 文脈の割合は、外れ rs_svp 回分 (確かめ rs_svp / g 回分) だけ全体の割合 g に寄せてから比べる (確かな差がある文脈だけ動く)
    const float g = sv_tm[id] / sv_tv[id], pm = (float)sp.rs_svp, pv = pm / g;
    for (int x = 0; x < RS_SVN; x++) {
        const float pr = (sv_cm[id][x] + pm) / (sv_cv[id][x] + pv);
        // a = round(log2(g / pr)) を libm なしで (境目は √2 倍ごと)。外れが多い文脈は負 (削りを減らす)、少ない文脈は正 (増やす)
        const float ratio = g / pr;
        int a = 0;
        if (ratio >= 1.0f) { float t = 1.41421356f; while (ratio >= t && a < sp.rs_sva) a++, t *= 2.0f; }
        else { float t = 0.70710678f; while (ratio < t && a > -sp.rs_sva) a--, t *= 0.5f; }
        if ((a > 0 && !(sp.rs_svm & 1)) || (a < 0 && !(sp.rs_svm & 2))) a = 0;
        sv_adj[id][x] = (int8_t)a;
    }
}
static inline void rs_sv_add(int id, int x, int miss) {
    sv_cv[id][x] += 1.0f, sv_tv[id] += 1.0f;
    if (miss) sv_cm[id][x] += 1.0f, sv_tm[id] += 1.0f;
    if ((++sv_upd[id] & 63) == 0) rs_sv_recalc(id);
}
static void rs_sv_age(int id) {
    if (!sp.rs_svk) return;
    for (int x = 0; x < RS_SVN; x++) sv_cv[id][x] *= 0.875f, sv_cm[id][x] *= 0.875f;   // 7/8 ずつ (8 手ほど前までの数が主に効く)
    sv_tv[id] *= 0.875f, sv_tm[id] *= 0.875f;
    rs_sv_recalc(id);
}
// 記録用: スレッド 0 の文脈ごとの数と削りの増減を出す (g2-test が G2_SVDUMP のときに呼ぶ)
void rs_sv_dump(FILE *f) {
    static const char *mcn[4] = {"four", "three", "defend", "quiet"};
    const float g = sv_tv[0] > 0 ? sv_tm[0] / sv_tv[0] : 0;
    fprintf(f, "svdump: total ver %.1f miss %.1f g %.4f\n", sv_tv[0], sv_tm[0], g);
    for (int x = 0; x < RS_SVN; x++) {
        if (sv_cv[0][x] < 1.0f && !sv_adj[0][x]) continue;
        int t = x; const int rb = t % 3; t /= 3; const int mc = t % 4; t /= 4; const int rk = t % 4; t /= 4; const int db = t % 3; t /= 3; const int ot = t % 2; t /= 2; const int cut = t % 2;
        fprintf(f, "svctx %d cut %d ot %d db %d rk %d %s rb %d ver %.1f miss %.1f adj %d\n", x, cut, ot, db, rk, mcn[mc], rb, sv_cv[0][x], sv_cm[0][x], sv_adj[0][x]);
    }
}
static void rs_sv_clear(void) {
    memset(sv_cv, 0, sizeof sv_cv), memset(sv_cm, 0, sizeof sv_cm), memset(sv_tv, 0, sizeof sv_tv), memset(sv_tm, 0, sizeof sv_tm);
    memset(sv_adj, 0, sizeof sv_adj), memset(sv_cnt, 0, sizeof sv_cnt), memset(sv_upd, 0, sizeof sv_upd);
}

// 案 BU: 局所の石の並びの記憶。直前の相手の手を中心に ±rs_lzr の窓の石 (自分・相手・空・盤外) を、中心からのずれで Zobrist 風に混ぜた鍵にし、
// その節点で切った手の「直前の手からのずれ」を覚える。盤の別の場所でも同じ並びが出れば、同じずれの点を先に読む (位置によらない置換表の手)
static uint64_t rs_lzk[9][9][4];
static int rs_lzk_ok;
typedef struct { uint32_t chk; int16_t d; uint16_t pad; } RsLz;
#define RS_LZ_BITS 16
static RsLz rs_lz[MAX_THREADS][1 << RS_LZ_BITS];
static void rs_lzk_init(void) {
    uint64_t x = 0x9E3779B97F4A7C15ULL;
    for (int i = 0; i < 9; i++)
        for (int j = 0; j < 9; j++)
            for (int k = 0; k < 4; k++) {
                x ^= x << 13, x ^= x >> 7, x ^= x << 17;
                rs_lzk[i][j][k] = x;
            }
    rs_lzk_ok = 1;
}
static inline uint64_t rs_lkey(const Board *b, int prev, int me, int R) {
    uint64_t k = me == BLACK ? 0x5bd1e9955bd1e995ULL : 0;
    for (int dy = -R; dy <= R; dy++) {
        const uint8_t *row = &b->cell[prev + dy * STRIDE];
        for (int dx = -R; dx <= R; dx++) {
            int v = row[dx];
            int st = v == EMPTY ? 0 : v == me ? 1 : v == WALL ? 3 : 2;
            k ^= rs_lzk[dy + 4][dx + 4][st];
        }
    }
    return k;
}

// ---- 速さ (2026-12-08、速さのスレッド): 手の生成と並べ方の点を 1 回の繰り返しで (THINKING_LOG 17 章)
// 既定の並べ方 (形の点 + 主の履歴 + killer + 置換表の手 + 1 手前への応手の履歴 rs_hist + BA rs_rcm + BD rs_rfu) では、
// gen_moves で手を作った後に、rs_pvs が履歴ごとに手の一覧を 3 回回して点を足していた (命令数の約 17%)。
// これを 1 回の繰り返しにまとめ、表の番地の計算を繰り返しの外に出し、最初に読む手 (pick_move(list, 0, n) が選ぶ手) も同時に求める。
// 点と手の順番は前の作りと同じ (置換表の手にも履歴を足すが、1 << 28 の加点で必ず最初に選ばれるので順番は変わらない)。
// 使うのは rs_fast_on (既定の設定) で石が 2 つ以上のときだけ。それ以外は前の作りのまま (p_rs_fast=0 でも前の作り。同じ木の確かめ用)
static int16_t rs_defv[3][PIDX_COUNT];   // g_cell_value[c][i] * def_scale / 64 (gen_moves の守りの点と同じ値)
static const int16_t rs_zero_row[NCELL];
static const int16_t rs_zero_tab[P4_COUNT][P4_COUNT][82];
static int rs_fast_on, rs_tf_on;
static int rs_ord_on, rs_ovs_on;   // rs_ovs_on: 案 OV (静的な点の倍率が 16 でない)   // 案 OH (15.81): 手設計の並べ方の点を使うか (rs_fast_on のときだけ)
static int32_t rs_ordm[3][PIDX_COUNT], rs_ordo[3][PIDX_COUNT];   // 自分が打つときの点・相手の形を止めるときの点 (× rs_ord 済み)   // rs_tf_on: 案 TF (置換表の手を先に読んで生成を遅らせる) を使うか
// 案 TR (16.140): 削りの式の「何手目」を、2 つの並べ方のうち良い方の順位にする (読む順は今の混ぜた点のまま変えない)。
//   rs_tr = 1: 今の順 (読んだ手の数 searched) と、静的な点 (形の式 value) だけで並べた順の小さい方。静的な点が前に置く手は軽く削る。
//   rs_tr = 2: 静的な点だけの順と、表の点 (score − 静的な分。置換表の手は数えない) だけの順の小さい方 (16.138 のもとの形。今の順より大きくなることもある)。
//   順位は生成した手の中で数え、同じ点なら今の順で前の手を上にする。返すのは 0 始まりの順位で、1 (2 手目扱い) より小さくしない。
//   削りの合計は p_rs_lmr (基本の係数) を上げて、100 万ノードで届く深さが既定と同じになるように合わせる。
static inline int rs_tr_rank(const Move *list, int n, int i, int searched) {
    const int vi = list[i].value;
    int a = 0;
    if (sp.rs_tr == 2 && !rs_ord_on) {
        for (int k = 0; k < n && a < 63; k++)
            if (k != i && (list[k].value > vi || (list[k].value == vi && k < i))) a++;
        const int sc = rs_ovs_on ? sp.rs_ovs : 16, di = list[i].score - sc * vi;
        int d = 0;
        for (int k = 0; k < n && d < a; k++) {
            if (k == i) continue;
            const int dk = list[k].score - sc * list[k].value;
            if (dk >= (1 << 26)) continue;   // 置換表の手
            if (dk > di || (dk == di && k < i)) d++;
        }
        if (d < a) a = d;
    } else {
        for (int k = 0; k < n && a < searched; k++)
            if (k != i && (list[k].value > vi || (list[k].value == vi && k < i))) a++;
    }
    return a < 1 ? 1 : a;
}
// 葉の近道を広げる (止めの手の後の葉・相手に活四の点が残る葉も盤を動かさずに評価する。17 章)。評価が盤そのものを見る設定では使わない
static int rs_p5_on;
// 探索の始め (search_root_main) に呼ぶ。設定と評価の表が変わっていてもここで作り直す
static void rs_fast_init(void) {
    const EvalParams *w = &g_eval_params;
    rs_p5_on = sp.rs_fast && !sp.no_leaf_probe && !sp.rs_ql && !sp.rs_qlp && !w->cont && !w->opp_early && !w->opp_late && !(w->bmv_me | w->bmv_op);
    rs_fast_on = sp.rs_fast && sp.def_scale >= 0 && sp.def_scale <= 64 && !sp.policy && !sp.ohist && !sp.okill && !sp.ph && !sp.def_line && !sp.keep4 &&
                 (sp.rs_hist == 0 || sp.rs_hist == 4096) && (sp.rs_rcm == 0 || sp.rs_rcm == 4096) && (sp.rs_rfu == 0 || sp.rs_rfu == 4096) && !sp.rs_hrcm &&
                 !sp.rs_rctx && !sp.rs_rf3 && !sp.rs_rf4 && !sp.rs_rvit && !sp.rs_lz && !sp.rs_rkill && !sp.rs_fu && !sp.rs_seed && !sp.rs_seedr && !sp.rs_seedx;
    // 案 TF: 生成の後・1 手目の前に並びを使う設定 (ProbCut・rs_po・rs_f4d・rs_only・rs_rpol・rs_gap・singular) や、表をスレッドで共有する設定では使わない
#ifndef G2_TRACE
    rs_tf_on = rs_fast_on && sp.rs_tf > 0 && !sp.rs_pc && !sp.rs_po && !sp.rs_f4d && !sp.rs_only && !sp.rs_rpol && !sp.rs_gap && !sp.rs_se && !sp.rs_rshare && !sp.rs_rcol;
#else
    rs_tf_on = 0;
#endif
    rs_ord_on = rs_fast_on && sp.rs_ord > 0;
    rs_ovs_on = rs_fast_on && sp.rs_ovs != 16;
    if (!rs_fast_on) return;
    if (rs_ord_on)
        for (int c = BLACK; c <= WHITE; c++)
            for (int i = 0; i < PIDX_COUNT; i++) {
                rs_ordm[c][i] = g_ord_value[c][i] * sp.rs_ord;
                rs_ordo[c][i] = g_ord_value[c][i] * sp.rs_ord * sp.rs_ordd / 100;
            }
    for (int c = BLACK; c <= WHITE; c++)
        for (int i = 0; i < PIDX_COUNT; i++) rs_defv[c][i] = (int16_t)(g_cell_value[c][i] * DEF_SCALE / 64);
}
// gen_moves (mode 0、tzon 0) + rs_pvs の履歴の足し込みと同じ手・同じ点。*top = 最初の最大の点の手の番号。b->nmoves >= 2 のこと。
// 手番の色と相手の活三の有無ごとに別の繰り返しにし (表の番地が定数になる)、大きな rs_pvs に埋め込まない (レジスタが足りずに読み直しが増えるため)
typedef struct {
    const int *hist;
    const int16_t *cm;
    const uint8_t *o1, *o2;
    const int16_t (*rc)[P4_COUNT][82], (*rf)[P4_COUNT][82];   // [自分の形][相手の形][ずれ]
    int16_t *gidx;      // [マス] この生成での手の番号 (置換表の手・killer の加点を繰り返しの後で足すため)
    int ttmove, k0, k1, y0, y1;
} RsGenArg;
static _Thread_local int16_t rs_gidx[NCELL];
static inline __attribute__((always_inline)) int rs_gen_body(const Board *b, Move *out, const RsGenArg *g, int me, int op, int op_threat, int *top) {
    const int *hist = g->hist;
    const int16_t *cm = g->cm;
    const uint8_t *o1 = g->o1, *o2 = g->o2;
    const int16_t (*rc)[P4_COUNT][82] = g->rc, (*rf)[P4_COUNT][82] = g->rf;
    int16_t *gidx = g->gidx;
    int n = 0, bs = INT_MIN, bi = 0;   // (点は INT_MIN より大きいので、最初の手で必ず入れ替わる)
    // 相手の活三の節点で読むのは、自分の四の点と相手の四の点 (blocks_threat。ここでは五の点はない) だけ。
    // その点の数は集計 p4cnt で分かり、四の点は必ず石から 2 マス以内 (候補の行ビットに入る) なので、全部見つけたら走査を打ち切る
    int left = 0;
    if (op_threat)
        for (int k = P4_BLOCK4; k < P4_COUNT; k++) left += b->p4cnt[me][k] + b->p4cnt[op][k];
    for (int y = g->y0; y <= g->y1; y++) {
        const int q0 = to_pos(0, y);
        for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {   // 空いていて 2 マス以内に石のあるマス (左から順)
            const int q = q0 + __builtin_ctz(row);
            const int a = b->pat4[me][q], d = b->pat4[op][q];   // (盤の中の表は b からの定数の番地で読む。ポインタを増やすとレジスタが足りない)
            if (op_threat) {
                if (a < P4_BLOCK4 && d < P4_BLOCK4) continue;
                left -= (a >= P4_BLOCK4) + (d >= P4_BLOCK4);
            }
            const int v = g_cell_value[me][b->pidx[me][q]] + rs_defv[op][b->pidx[op][q]];
            const int sv = rs_ord_on ? rs_ordm[me][b->pidx[me][q]] + rs_ordo[op][b->pidx[op][q]] : rs_ovs_on ? v * sp.rs_ovs : v * 16;   // 案 OH (既定は v * 16)
            const int s = sv + hist[q] / 64 + cm[q] + rc[a][d][o1[q]] + rf[a][d][o2[q]];
            out[n].pos = q;
            out[n].score = s;
            out[n].value = v;
            gidx[q] = (int16_t)n;
            if (s > bs) bs = s, bi = n;
            n++;
            if (op_threat && left <= 0) goto done;
        }
    }
done:
    // 置換表の手 (+2^28) と killer (+2^12、置換表の手でないもの) の加点を足し、最初の最大の手を直す。
    // 加点のない手の最大は加点前の最大 (bs, bi) 以下で、bi が加点の手ならその手が加点後に必ず上回るので、
    // 候補は「bi (加点の手でなければ)」と加点の手だけ。同じ点なら番号の小さい方 (pick_move と同じ)
    if (n) {
        int jb[3], nb = 0;
        const int tg[3] = {g->ttmove, g->k0, g->k1};
        for (int t = 0; t < 3; t++) {
            const int x = tg[t];
            if (x < 0 || x >= NCELL || (t > 0 && x == g->ttmove)) continue;
            const int j = gidx[x];
            if (j >= n || out[j].pos != x) continue;
            out[j].score += t == 0 ? 1 << 28 : sp.rs_kb;   // killer の加点 (rs_kb、既定 4096)
            jb[nb++] = j;
        }
        if (nb) {
            int hit = 0;
            for (int t = 0; t < nb; t++) hit |= jb[t] == bi;
            int bj = hit ? -1 : bi, bv = hit ? 0 : bs;
            for (int t = 0; t < nb; t++) {
                const int j = jb[t], v = out[j].score;
                if (bj < 0 || v > bv || (v == bv && j < bj)) bj = j, bv = v;
            }
            bi = bj;
        }
    }
    *top = bi;
    return n;
}
static __attribute__((noinline)) int rs_gen_b0(const Board *b, Move *out, const RsGenArg *g, int *top) { return rs_gen_body(b, out, g, BLACK, WHITE, 0, top); }
static __attribute__((noinline)) int rs_gen_b1(const Board *b, Move *out, const RsGenArg *g, int *top) { return rs_gen_body(b, out, g, BLACK, WHITE, 1, top); }
static __attribute__((noinline)) int rs_gen_w0(const Board *b, Move *out, const RsGenArg *g, int *top) { return rs_gen_body(b, out, g, WHITE, BLACK, 0, top); }
static __attribute__((noinline)) int rs_gen_w1(const Board *b, Move *out, const RsGenArg *g, int *top) { return rs_gen_body(b, out, g, WHITE, BLACK, 1, top); }
static int rs_gen_fast(Ctx *c, Move *out, int me, int op, int op_threat, int ttmove, int ply, int prev, int lastown0, int *top) {
    const Board *b = c->b;
    RsGenArg g;
    int x0, x1;
    board_area(b, 2, &x0, &x1, &g.y0, &g.y1);
    g.hist = c->history[me];
    g.gidx = rs_gidx;
    g.ttmove = ttmove;
    g.k0 = ply < MAX_PLY ? c->killer[ply][0] : -2;
    g.k1 = ply < MAX_PLY ? c->killer[ply][1] : -2;
    g.cm = sp.rs_hist ? rs_cmh[RS_SHC][prev] : rs_zero_row;
    const uint8_t *offt = sp.rs_rfold ? rs_offtab_f : rs_offtab;
    g.o1 = offt + NCELL - prev;
    g.o2 = offt + NCELL - lastown0;
    g.rc = sp.rs_rcm ? (const int16_t (*)[P4_COUNT][82])rs_rcm[RS_SH][RS_COL] : rs_zero_tab;
    g.rf = sp.rs_rfu ? (const int16_t (*)[P4_COUNT][82])rs_rfu[RS_SH][RS_COL] : rs_zero_tab;
    (void)op;
    if (me == BLACK) return op_threat ? rs_gen_b1(b, out, &g, top) : rs_gen_b0(b, out, &g, top);
    return op_threat ? rs_gen_w1(b, out, &g, top) : rs_gen_w0(b, out, &g, top);
}

// 案 TF: 置換表の手 t が rs_gen_fast の候補に入るか (入れば +2^28 で必ず最初に読まれる)
static inline int rs_tt_cand(const Board *b, int me, int op, int op_threat, int t) {
    if (t < 0 || t >= NCELL) return 0;
    const int x = pos_x(t), y = pos_y(t);
    if (x < 0 || y < 0 || x >= b->size || y >= b->size) return 0;
    int x0, x1, y0, y1;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    if (y < y0 || y > y1 || !(board_cand_row(b, y) >> x & 1)) return 0;
    return !op_threat || b->pat4[me][t] >= P4_BLOCK4 || b->pat4[op][t] >= P4_BLOCK4;
}
// 案 TF: rs_gen_fast が作る手の数 (生成せずに手数の枝刈りで終えたときの統計 rs_stat[4] 用)
// 案 MY: 再生する手の点を置換表の手の次 (+2^27) にする。top (最初に読む手) も直す
static inline void rs_sq_bump(Move *list, int n, int q, int *top) {
    for (int j = 0; j < n; j++)
        if (list[j].pos == q) {
            list[j].score += 1 << 27;
            if (*top >= 0 && list[j].score > list[*top].score) *top = j;
            rs_stat[12]++;
            return;
        }
}
static int rs_gen_count(const Board *b, int me, int op, int op_threat) {
    int x0, x1, y0, y1, n = 0, left = 0;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    if (op_threat)
        for (int k = P4_BLOCK4; k < P4_COUNT; k++) left += b->p4cnt[me][k] + b->p4cnt[op][k];
    for (int y = y0; y <= y1; y++) {
        uint32_t row = board_cand_row(b, y);
        if (!op_threat) { n += __builtin_popcount(row); continue; }
        for (const int q0 = to_pos(0, y); row; row &= row - 1) {
            const int q = q0 + __builtin_ctz(row), a = b->pat4[me][q], d = b->pat4[op][q];
            if (a < P4_BLOCK4 && d < P4_BLOCK4) continue;
            left -= (a >= P4_BLOCK4) + (d >= P4_BLOCK4);
            n++;
            if (left <= 0) return n;
        }
    }
    return n;
}
static inline void rs_tf_end(void) {
    if (--rs_jn_act == 0) rs_jn_top = 0;
}

static int rs_pilot_pen = 0;   // 案 HY: 細い先読みの間だけ、置換表に残す深さを減らす (RSU 単位)
// 案 NE: 孤立した四 q が勝ちの四か (相手が禁じ手のある黒で、止める点が禁手)。相手に禁じ手がなければ 0
static int rs_lnf_win(Board *b, int me, int op, int q) {
    if (!restricted(b, op)) return 0;
    board_move(b, q);
    int c5 = find_unique_cell(b, me, P4_FIVE), w = c5 >= 0 && !legal(b, op, c5);
    board_undo(b);
    return w;
}

static int rs_pvs(Ctx *c, int alpha, int beta, int depth, int ply, int is_pv, int cut) {
    Board *b = c->b;
    int me = board_side(b), op = opp_color(me);
    c->pvlen[ply] = 0;
    if (ply <= MAX_PLY) c->rll[ply] = 0;
    if (ply <= MAX_PLY) c->sqn[ply] = 0;
    if (ply == 1) rs_jn_act = rs_jn_top = 0;   // 案 TF: 根の手ごとに記録を空に (止めて抜けた節点の分を残さない)
    if (TR_HERE) TRP("N it %d ply %d d %d a %d b %d pv %d cut %d ex %d\n", c->root_depth, ply, depth, alpha, beta, is_pv, cut, ply < MAX_PLY ? c->excl[ply] : -1);
    // 葉: 近くの四の静止探索 (相手の五は止めてから)
    if (depth <= 0 && !b->p4cnt[op][P4_FIVE]) {
        rs_stat[1]++;
#ifdef G2_RDUMP
        rs_sh[ply < SH_P ? ply : SH_P - 1][1]++;
        if (ply < MAX_PLY + 4) sh_ek[ply] = 8;
#endif
        if (TR_HERE) TRP("X leaf ply %d\n", ply);
        return ns_ql(c, alpha, beta, ply, RS_QL, 0, 0);
    }
    c->nodes++;
    if (ply < MAX_PLY) c->vid[ply]++;
    if (ply + 2 <= MAX_PLY + 2) c->cutcnt[ply + 2] = 0;   // 案 IH
    rs_stat[0]++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;
#ifdef G2_RDUMP
    const int eb_t = is_pv ? 0 : cut ? 1 : 2, eb_d = depth / RSU > 31 ? 31 : depth / RSU;
    rs_eb[eb_t][eb_d][0]++;
    const int sh_p = ply < SH_P ? ply : SH_P - 1, kmt = is_pv ? 0 : (ply >= 1 && rs_kmt[ply - 1] == 1) ? 2 : 1, kmb = sh_band(ply);
    if (ply < MAX_PLY + 4) rs_kmt[ply] = kmt;
    SH(0), KM(0);
    sh_visit(b->hash, sh_p);
    if (ply < MAX_PLY + 4) sh_ek[ply] = 4;
    double ekc[9] = {0};
#endif

    if (b->p4cnt[me][P4_FIVE]) return SCORE_WIN - ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= MAX_PLY - 2) return evaluate(b);
    if (alpha < -(SCORE_WIN - ply)) alpha = -(SCORE_WIN - ply);
    if (beta > SCORE_WIN - ply) beta = SCORE_WIN - ply;
    if (alpha >= beta) return alpha;

    int opfive = b->p4cnt[op][P4_FIVE];
    if (opfive) {
#ifdef G2_RDUMP
        SH(17);
        if (ply < MAX_PLY + 4) sh_ek[ply] = 3;
#endif
        // 相手の五の点: 止めるしかない。深さは rs_ext5 だけ減らす (読み筋を短くしない)
        if (opfive >= 2) return -(SCORE_WIN - ply - 1);
        int q = find_unique_cell(b, op, P4_FIVE);
        if (depth - sp.rs_c5 > 0) tt_prefetch(b->hash ^ board_zobrist(me, q));   // 子は置換表を引く (速さ、17.10。禁じ手の確かめと着手の間に読み込む)
        if (!legal(b, me, q)) return -(SCORE_WIN - ply - 1);
        if (ply < MAX_PLY) c->natt[ply] = 0, c->seval[ply] = ply ? -c->seval[ply - 1] : 0;
        int v, probed = 0;
        // 速さ (17 章): 止めた後が葉 (子は ns_ql で評価を返すだけ) なら、盤を動かさずに止めた後の集計から同じ値を求める
        // (読むのと同じ値・同じノード数)。止めた側に五の点ができる時と、禁じ手のある側に活四の点がある時は動かして読む
        if (rs_p5_on && depth - sp.rs_c5 <= 0 && ply + 1 < MAX_PLY - 2 && b->nmoves + 1 < b->size * b->size) {
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            int f4 = ls.p4cnt[op][P4_FLEX4];
            if (!ls.p4cnt[me][P4_FIVE] && !ls.p4cnt[op][P4_FIVE] && !(f4 && restricted(b, op))) {
                int ev = f4 ? SCORE_WIN - (ply + 1) - 2 : evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
                v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
                probed = 1;
            }
        }
        if (!probed) {
            board_move(b, q);
            TR_NEXT(q);
            v = -rs_pvs(c, -beta, -alpha, depth - sp.rs_c5, ply + 1, is_pv, !cut && !is_pv);
            board_undo(b);
        }
        if (is_pv && !c->stop) {
            c->pv[ply][0] = q;
            memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
            c->pvlen[ply] = c->pvlen[ply + 1] + 1;
        }
        return v;
    }
    if (has_flex4(b, me)) {
#ifdef G2_RDUMP
        SH(18);
#endif
        return SCORE_WIN - ply - 2;
    }
    int op_threat = has_flex4(b, op);

    // 置換表 (案 EW: singular の確かめの読み (excl >= 0) は置換表を読み書きしない。読まない手は excl)
    int excl = ply < MAX_PLY ? c->excl[ply] : -1;
    int ttmove = -1, tthit = 0, ttv = 0, ttflag = 0;
    TTData e = {0};
    if (excl < 0 && tt_probe(b->hash, &e)) {
        tthit = 1;
        ttmove = e.move;
        ttv = value_from_tt(e.value, ply);
        ttflag = e.flag;
        if (!is_pv && e.depth >= depth &&
            (e.flag == TT_EXACT || (e.flag == TT_LOWER && ttv >= beta) || (e.flag == TT_UPPER && ttv <= alpha))) {
#ifdef G2_RDUMP
            SH(2), KM(1);
            if (ply < MAX_PLY + 4) sh_ek[ply] = 1;
#endif
            if (TR_HERE) TRP("X tt ply %d ed %d flag %d v %d\n", ply, e.depth, e.flag, ttv);
            return ttv;
        }
        // 案 IM (16.74): 置換表の深さが 1 段足りなくても、値が beta より rs_ts 点以上上の下限 (か alpha より rs_ts 点以上下の上限) なら、
        // 1 段深く読んでも結論は変わらないとみてその値で返す (IB と同じく「値の大きさで深さの要り具合を決める」型。次の反復の読み直しを省く)
        if (sp.rs_ts && !is_pv && ply > 0 && e.depth >= depth - RSU && e.depth < depth && ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN &&
            (sp.rs_tsm & (e.flag == TT_LOWER ? 1 : e.flag == TT_UPPER ? 2 : 0)) &&
            ((e.flag == TT_LOWER && ttv >= beta + sp.rs_ts) || (e.flag == TT_UPPER && ttv <= alpha - sp.rs_ts))) {
            rs_stat[12]++;
            return ttv;
        }
    }

    // 静的評価: 相手が活三を作った直後は親の評価を裏返して使う (受けるしかない局面を評価で判断しない)
    int sev;
    if (op_threat && ply > 1) sev = -c->seval[ply - 1];
    else sev = evaluate(b);
    if (ply < MAX_PLY) c->seval[ply] = sev;
    int eval = sev;
    // 置換表の値のほうが確かな向きなら、それを評価の代わりに使う
    if (tthit && ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN && (ttflag == TT_EXACT || (ttflag == TT_LOWER && ttv > eval) || (ttflag == TT_UPPER && ttv < eval)))
        eval = ttv;
    int improving = ply < 2 || sev > c->seval[ply - 2];
    // 案 JC (16.87): 後から見た深さの直し (読む深さを、親の削りと 2 つの静的評価で配り直す)。
    // 親がこの手を大きく削った (rs_hdu 以上) のに、親の手で親の側が悪くなっていない (この局面の評価が親の評価の裏返し以下) なら、削りすぎとみて 1 段深く読む。
    // 親が rs_hdd 以上削り、この局面の評価と親の評価の和が rs_hdm より大きい (親の手で親の側がはっきり悪くなった) なら、1 段浅く読む
    if (sp.rs_hd && !is_pv && ply > 1 && excl < 0 && ply < MAX_PLY && c->pred[ply] > 0 && !op_threat) {
        int pr = c->pred[ply], es = sev + c->seval[ply - 1];
        if (pr >= sp.rs_hdu && es <= 0) depth += RSU, rs_stat[12]++;
        else if (pr >= sp.rs_hdd && depth >= 2 * RSU && es > sp.rs_hdm) depth -= RSU;
    }
    // 案 LX (16.98): 入れ替わりの延長。前の読みで、置換表の手 (その前の読みの最善手) ではない手が alpha を超えた節点 (読みが深くなって答えが変わった節点) は、
    // まだ答えが動く途中かもしれないので、次に深く読むとき rs_fx/4 段延ばす。HN/IB と同じく「探索の中で分かったこと」で深さを配る型の、延ばす側
    if (sp.rs_fx && tthit && e.flip && ply > 0 && excl < 0 && e.depth < depth && depth >= sp.rs_fxd * RSU && (!is_pv || (sp.rs_fxm & 1)) &&
        2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) depth += sp.rs_fx, rs_stat[12]++;
    // 案 LY (16.98): PV の節点を rs_pvx/4 段延ばす (根の最善の筋だけ深く読む)
    if (sp.rs_pvx && is_pv && ply > 0 && excl < 0 && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) depth += sp.rs_pvx;
    int dp = depth / RSU;

    // 案 LB (16.91): 根の近く (ply <= rs_p1d) の刈り込みを止める (ビット 1: 手数の枝刈り、2: 削り、4: 節点の刈り込み (futility など))。
    // 根の候補の後を別に読むと正解が見える (15.36: 12/14) のは、別の読みでは相手の応手が根の手になり刈られないためか、を確かめる
    int p1 = sp.rs_p1 && ply <= sp.rs_p1d ? sp.rs_p1 : 0;
    if (!is_pv && ply > 0 && alpha > -SCORE_WIN_MIN && beta < SCORE_WIN_MIN && !(p1 & 4)) {
        // S4: VCF での見切り (評価が alpha よりずっと下なら、四の静止探索だけで判断する)
        // 案 NC (16.131): rs_razm ビット 1 = 相手に活三がある節点では見切らない (Rapfi と同じ)。rs_razq = 見切った後の四の静止探索の深さ (-1 = 葉と同じ RS_QL)
        if (sp.rs_raz && (!sp.rs_razd || depth < sp.rs_razd) && !((sp.rs_razm & 1) && op_threat) && eval + sp.rs_raz * (depth + RSU) / RSU < alpha) {   // rs_razd: 浅い所 (depth < rs_razd) だけ (Rapfi の形)
            rs_stat[3]++;
#ifdef G2_RDUMP
            SH(3), KM(2), sh_ek[ply < MAX_PLY + 4 ? ply : MAX_PLY + 3] = 2;
#endif
            return ns_ql(c, alpha, alpha + 1, ply, sp.rs_razq >= 0 ? sp.rs_razq : RS_QL, 0, 0);
        }
        // S4: 子の見切り (評価が beta より十分上なら読まずに返す。自分が四を続けている筋は除く)
        int chain4 = ply >= 4 && c->natt[ply - 2] == 2 && c->natt[ply - 4] == 2;
        if (sp.rs_fut && !chain4 && eval - sp.rs_fut * (depth - RSU + (improving ? 0 : RSU / 2)) / RSU >= beta) {
            rs_stat[2]++;
#ifdef G2_RDUMP
            SH(3), KM(2), sh_ek[ply < MAX_PLY + 4 ? ply : MAX_PLY + 3] = 2;
#endif
            if (TR_HERE) TRP("X fut ply %d eval %d\n", ply, eval);
            return eval;
        }
    }

    // S7: パス (null move)。評価が beta 以上で相手に脅威がなければ、1 手パスして浅く読んでも beta 以上なら切る。
    // 続けてのパスはしない。自分が四を続けている筋では使わない
    if (sp.rs_nm && excl < 0 && !is_pv && ply > 0 && !op_threat && depth >= sp.rs_nmd * RSU && eval >= beta && beta > -SCORE_WIN_MIN && beta < SCORE_WIN_MIN &&
        !rs_nmp[c->id][ply - 1] && ply + 1 < MAX_PLY) {
        int nd0 = depth - RSU - sp.rs_nm - depth / 4;
        c->natt[ply] = 0;
        rs_nmp[c->id][ply] = 1;
        board_pass(b);
        int v = -rs_pvs(c, -beta, -beta + 1, nd0, ply + 1, 0, !cut);
        board_pass(b);
        rs_nmp[c->id][ply] = 0;
        if (c->stop) return 0;
        if (v >= beta) {
            rs_stat[7]++;
#ifdef G2_RDUMP
            SH(3), KM(2), sh_ek[ply < MAX_PLY + 4 ? ply : MAX_PLY + 3] = 2;
#endif
            return v >= SCORE_WIN_MIN ? beta : v;
        }
    }

    // 案 QN (16.54): 相手の静かな積み上げの検出。自分がパスして相手にもう 1 手打たせ (null move)、浅く読んで評価より rs_qnm 以上
    // 下がるなら「相手に脅威がある」節点とする。rs_qna ビット 2: 2 手前の自分の節点には脅威がなかった (直前の相手の手が脅威を作った = 伸びた)
    // 時だけ。脅威のある節点は rs_qnx だけ延長する (直前の相手の静かな手の後を深く読む)。入れ子の null の読みの中ではしない
    if (ply < MAX_PLY) rs_qth[c->id][ply] = 0;
    if (sp.rs_qn && excl < 0 && ply > 0 && !op_threat && !rs_qnin[c->id] && depth >= sp.rs_qnd * RSU && !rs_nmp[c->id][ply - 1] &&
        eval > -SCORE_WIN_MIN + 2000 && eval < SCORE_WIN_MIN - 2000 && ply + 1 < MAX_PLY && (sp.rs_qn == 2 || !is_pv || 1)) {
        int thr = eval - sp.rs_qnm;
        c->natt[ply] = 0;
        rs_qnin[c->id] = 1;
        rs_nmp[c->id][ply] = 1;
        board_pass(b);
        int v = -rs_pvs(c, -thr, -thr + 1, depth - RSU - sp.rs_qnr, ply + 1, 0, 0);
        board_pass(b);
        rs_nmp[c->id][ply] = 0;
        rs_qnin[c->id] = 0;
        if (c->stop) return 0;
        rs_stat[10]++;
        int th = v < thr;
        rs_qth[c->id][ply] = th;
        if (th && (!(sp.rs_qna & 2) || ply < 2 || !rs_qth[c->id][ply - 2]) && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) {
            depth += sp.rs_qnx;
            rs_stat[11]++;
        }
    }

    // S6: PV で置換表の手がなければ少し浅く
    if (sp.rs_iir && is_pv && ply > 0 && ttmove < 0 && depth > 2 * RSU) depth -= sp.rs_iir;
    // 案 IC (16.66): cut 節点 (切れると見込む節点) で置換表の手がないのは、前の反復で読まれていない (見込みが外れやすい) 枝。
    // 深い所ほど高くつくので、残り rs_icd 手以上なら rs_ic/4 段浅く読む (深い反復での 1 段の増え方を下げる)
    if (sp.rs_ic && cut && !is_pv && ttmove < 0 && depth >= sp.rs_icd * RSU && excl < 0) depth -= sp.rs_ic;
    // 案 IJ (16.71): 置換表の手のない深い節点では、先に rs_idr 手浅く同じ窓で読んで最初の手を決める (内部の反復深化)。
    // 1 手目で切れる割合 (G2 73.5% 対 Rapfi 86.4%、16.51) を深い所で上げる。rs_idm ビット 1 = cut 節点、2 = PV 節点、4 = all 節点。
    // 置換表の記録 (順位の記憶・深さ) は使わず、手だけを借りる
    if (sp.rs_idd && ttmove < 0 && excl < 0 && ply > 0 && depth >= sp.rs_idd * RSU && !op_threat &&
        (sp.rs_idm & (is_pv ? 2 : cut ? 1 : 4))) {
        rs_pvs(c, alpha, beta, depth - sp.rs_idr * RSU, ply, is_pv, cut);
        if (c->stop) return 0;
        TTData e2;
        if (tt_probe(b->hash, &e2) && e2.move >= 0) ttmove = e2.move, rs_stat[12]++;
        c->pvlen[ply] = 0;
    }
    if (depth <= 0) return ns_ql(c, alpha, beta, ply, RS_QL, 0, 0);
    dp = depth / RSU;

    Move list[MAX_MOVES];
    if (!rs_offtab_ok) rs_offtab_init();
    // 案 EX: 相手の VCF の脅し (自分がパスしたら相手に VCF がある) がある節点は、受けの圏 (tz.c、正しさは確かめ済み) と自分の四だけを読み、
    // 強いられた節点として rs_tzx だけ延長する (相手の静かな脅しの手の後を、三の後と同じく深く・狭く読む)
    int tzon = 0;
    if (sp.rs_tz && !op_threat && excl < 0 && ply > 0 && depth >= sp.rs_tzd * RSU && tz_gate(b, op)) {
        TzZone z;
        long n0 = g_tz_extra_nodes;
        int tr = tz_probe(b, sp.rs_tzn, &z);
        c->nodes += g_tz_extra_nodes - n0;   // VCF を調べた局面数もノードに数える (同じノード数で比べるため)
        if (tr == 1) {
            tzon = 1;
            rs_stat[8]++;
            c->tzgen++;
            for (int i = 0; i < z.n; i++) c->tzmark[z.cells[i]] = c->tzgen;
        }
        // 案 EY: VCF の脅しがなく、残りが rs_tzvd 手以上なら、相手の VCT の脅し (パスしたら VCT) も df-pn で調べ、あればその証明の圏で同じ扱いにする
        if (!tzon && sp.rs_tzv && depth >= sp.rs_tzvd * RSU && vz_gate(b, op)) {
            DfpnResult dr;
            int ok = dfpn_vct(b, op, sp.rs_tzvn, 0, &dr);
            c->nodes += dr.nodes;
            if (ok) {
                static _Thread_local int cells[NCELL];
                int nz = dfpn_vct_zone(b, op, cells, NCELL);
                if (nz >= 0) {
                    tzon = 1;
                    rs_stat[8]++;
                    c->tzgen++;
                    for (int i = 0; i < nz; i++) c->tzmark[cells[i]] = c->tzgen;
                }
            }
        }
    }
    // 案 MC (16.105): 相手に (禁じ手でない) 四三の点があり活三がない節点では、四三の点とその点を通る三・四の線の上の空点 (受け) と自分の四だけを生成する
    // (Rapfi の受けの手の生成と同じ考え。案 AF (10.15) は古い pvs で試したもので、rs では効いていなかった)。延長・削りは普通の節点のまま
    // 案 MY (16.128): 反駁の筋の再生。祖先の節点 p で、前に読んだ兄弟の手を反駁した読み筋 L (p+1 手目からの相手の反駁・自分の最善の受け・…) を覚えておき、
    // 今の兄弟の下でも p+1 手目から今の手数の 1 手前までが L と同じなら、L の次の手 (たいていは相手の反駁への自分の受け) を置換表の手の次に読み、削り・手数の枝刈りから外す。
    // G2 だけが間違える局面では、正しい手の後の相手の応手への正しい受けが 2 手先で削られて読み直されない (16.128 の 1・2)。兄弟の読みではその受けが分かっていることを使う
    int sqmv = -1;
    if (sp.rs_sq && ply >= 3 && (!(sp.rs_sqm & 8) || ((ply & 1) ? op : me) == BLACK)) {   // rs_sqm ビット 8: 根が黒の読みだけ
        for (int pp = ply - 2; pp >= 1 && pp >= ply - 1 - sp.rs_sqk; pp--) {
            int k = ply - pp - 1, ok = c->sqn[pp] > k && (!(sp.rs_sqm & 4) || (k & 1));   // rs_sqm ビット 4: 反駁された側の受け (k が奇数) だけ
            for (int j = 0; j < k && ok; j++) ok = b->moves[b->nmoves - k + j] == c->sq[pp][j];
            if (ok && b->cell[c->sq[pp][k]] == EMPTY) { sqmv = c->sq[pp][k]; break; }
        }
    }
    int b43 = 0;
    if (sp.rs_b43 && !tzon && !op_threat && excl < 0 && ply > 0 && depth >= sp.rs_b43d * RSU && b->p4cnt[op][P4_BLOCK4_FLEX3] > 0 &&
        b4f3_mark(c, b, op))
        tzon = b43 = 1, rs_stat[12]++;
    int prev = b->nmoves >= 1 ? b->moves[b->nmoves - 1] : -1;
    int lastown0 = b->nmoves >= 2 ? b->moves[b->nmoves - 2] : -1;
    // 速さ: 既定の設定では手の生成と履歴の点を 1 回の繰り返しで (rs_gen_fast)。top = 最初に読む手の番号 (-1 = pick_move で選ぶ)
    int top = -1, fast = rs_fast_on && b->nmoves >= 2 && !tzon;   // 案 EX の節点 (tzon) は前の作りで生成
    // 案 TF (17.14): 置換表の手が候補に入る節点では、生成せずに置換表の手を先に読む (n = 2 は仮。2 手目の前に本当に生成する)
    int tf = 0, tf_mark = 0, tf_k0 = -2, tf_k1 = -2, n;
    if (fast && rs_tf_on && ttmove >= 0 && excl < 0 && ply > 0 && ply < MAX_PLY && depth <= sp.rs_tf * RSU && rs_tt_cand(b, me, op, op_threat, ttmove)) {
        tf = 1, tf_mark = rs_jn_top, rs_jn_act++;
        tf_k0 = c->killer[ply][0], tf_k1 = c->killer[ply][1];
        list[0].pos = ttmove, list[0].score = 1 << 28, list[0].value = 0;
        n = 2, top = 0;
    } else n = fast ? rs_gen_fast(c, list, me, op, op_threat, ttmove, ply, prev, lastown0, &top) : gen_moves(c, list, me, op, op_threat, ttmove, ply, 0, tzon);
    if (sqmv >= 0 && !tf) rs_sq_bump(list, n, sqmv, &top);   // 案 MY
    if (b43) tzon = 0;   // 案 MC: 生成だけ絞る
    if (!fast && sp.rs_hist && prev >= 0) {
        // S5: 1 手前の相手の手への応手の履歴を並べ方に足す
        const int16_t *cm = rs_cmh[RS_SHC][prev];
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += cm[list[i].pos] * sp.rs_hist / 4096;
    }
    int pty = ply > 0 ? c->mvty[ply - 1] : 4, fty = ply > 1 ? c->mvty[ply - 2] : 4;
    if (!fast && sp.rs_rcm && prev >= 0)
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += RS_RCM(list[i].pos) * (c->id && sp.rs_hrcm ? sp.rs_hrcm : sp.rs_rcm) / 4096;
    int m3 = b->nmoves >= 3 ? b->moves[b->nmoves - 3] : -1, m4 = b->nmoves >= 4 ? b->moves[b->nmoves - 4] : -1;
    if (sp.rs_rf3 && m3 >= 0)
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += RS_RF3(list[i].pos) * sp.rs_rf3 / 4096;
    if (sp.rs_rf4 && m4 >= 0)
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += RS_RF4(list[i].pos) * sp.rs_rf4 / 4096;
    if (!fast && sp.rs_rfu && lastown0 >= 0)
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += RS_RFU(list[i].pos) * (c->id && sp.rs_hrcm ? sp.rs_hrcm : sp.rs_rfu) / 4096;   // 案 CH: 補助スレッドは表の重み rs_hrcm
    if (sp.rs_rvit && lastown0 >= 0) {
        // 案 CD: 敵の急所は我が急所。自分がパスしたら相手が自分の前の手 (lastown0) に応じる点を、相手の応手の表 (BA) で見積もり、その点を先に読む
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) {
                int q = list[i].pos;
                int hv = rs_rcm[RS_SH][op][b->pat4[op][q]][b->pat4[me][q]][rs_off(q, lastown0)];
                if (hv > 0) list[i].score += hv * sp.rs_rvit / 4096;
            }
    }
    // 案 CG: 履歴で見た「ただ 1 つの手」。置換表の手のほかの候補がどれも BA + BD の表ではっきり悪い (切れたことがない) なら、置換表の手を延長する
    int only_tt = 0;
    if (sp.rs_only && ttmove >= 0 && depth >= 4 * RSU && prev >= 0 && lastown0 >= 0 && n >= 2) {
        only_tt = 1;
        for (int i = 0; i < n && only_tt; i++)
            if (list[i].pos != ttmove && RS_RCM(list[i].pos) + RS_RFU(list[i].pos) >= -sp.rs_onlyt) only_tt = 0;
    }
    uint64_t lzkey = 0;
    if (sp.rs_lz && prev >= 0) {
        if (!rs_lzk_ok) rs_lzk_init();
        lzkey = rs_lkey(b, prev, me, sp.rs_lzr);
        const RsLz *e = &rs_lz[c->id][lzkey & ((1 << RS_LZ_BITS) - 1)];
        if (e->chk == (uint32_t)(lzkey >> 32) && e->d) {
            int t = prev + e->d;
            for (int i = 0; i < n; i++)
                if (list[i].pos == t && t != ttmove) { list[i].score += sp.rs_lz; break; }
        }
    }
    if (sp.rs_rkill && prev >= 0 && ply < MAX_PLY && c->rk[ply]) {
        // 案 BT: ずれの killer。同じ手数の兄弟で切った静かな手を「直前の相手の手からのずれ」で覚え、今の直前の手に当てはめる
        int t = prev + c->rk[ply];
        for (int i = 0; i < n; i++)
            if (list[i].pos == t && t != ttmove) { list[i].score += sp.rs_rkill; break; }
    }
    if (sp.rs_fu && lastown0 >= 0) {
        const int16_t *fu = rs_fuh[c->id][lastown0];
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += fu[list[i].pos] * sp.rs_fu / 4096;
    }
    // 案 EA: 両取りの種の増減で静かな手を並べる。自分の静かな手 (三・四を作らない) を仮に打ち (盤は動かさない)、
    // F2x2 以上 (次の 1 手で三三・四三などの両取りの形になり得る点) の数が自分で何点増え、相手で何点減るかを数える。
    // 評価の重みではなく「次の局面の可能性の変化」を手の選び方に使う (評価に足した cnt_*・DJ とは別の使い方)
    int seedon = (sp.rs_seed || sp.rs_seedr || sp.rs_seedx) && depth >= sp.rs_seedd * RSU && !op_threat;
    if (seedon) {
        int sm0 = 0, so0 = 0;
        for (int k = P4_FLEX2_2X; k < P4_FLEX3; k++) sm0 += b->p4cnt[me][k], so0 += b->p4cnt[op][k];
        if (sp.rs_seedm) for (int k = P4_FLEX3; k < P4_BLOCK4; k++) sm0 += b->p4cnt[me][k], so0 += b->p4cnt[op][k];
        for (int i = 0; i < n; i++) {
            int q = list[i].pos;
            list[i].seed = 0;
            if (b->pat4[me][q] >= P4_FLEX3) continue;
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            int sm = 0, so = 0;
            for (int k = P4_FLEX2_2X; k < P4_FLEX3; k++) sm += ls.p4cnt[me][k], so += ls.p4cnt[op][k];
            if (sp.rs_seedm) for (int k = P4_FLEX3; k < P4_BLOCK4; k++) sm += ls.p4cnt[me][k], so += ls.p4cnt[op][k];
            list[i].seed = (sm - sm0) - (so - so0);
            if (q != ttmove) list[i].score += list[i].seed * sp.rs_seed;
        }
    }
    // 案 GC: 1 手先の評価で上位の手を並べ直す。置換表の手がない浅い節点 (残り 2〜rs_pod 手、PV でない、相手の活三なし) で、
    // 形の点の上位 rs_po 手を盤を動かさずに打ってみて、打った後の静的評価 (相手番の評価の符号を変えたもの) の高い順に読む。
    // 四は先頭のまま。調べた手はノード 1 つと数える (同じノード数の物差しで得をしないように)。
    // (16.51: 置換表の手のない深さ 2〜3 の節点が G2 の切りの半分で、1 手目で切れる割合が 73.5% と低い。Rapfi は 86%)
    if (sp.rs_po && ttmove < 0 && !op_threat && !is_pv && depth >= 2 * RSU && depth < (sp.rs_pod + 1) * RSU && n >= 2 && excl < 0) {
        int k = sp.rs_po < n ? sp.rs_po : n, pe[64];
        if (k > 64) k = 64;
        for (int i = 0; i < k; i++) pick_move(list, i, n);
        for (int i = 0; i < k; i++) {
            int q = list[i].pos;
            if (b->pat4[me][q] >= P4_BLOCK4) { pe[i] = SCORE_INF; continue; }
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            c->nodes++;
            pe[i] = -evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
        }
        for (int i = 1; i < k; i++)   // 打った後の評価の高い順 (同じなら形の点の順のまま)
            for (int j = i; j > 0 && pe[j] > pe[j - 1]; j--) {
                int t = pe[j]; pe[j] = pe[j - 1]; pe[j - 1] = t;
                Move m = list[j]; list[j] = list[j - 1]; list[j - 1] = m;
            }
        for (int i = 0; i < k; i++) list[i].score = (1 << 29) - i;
        top = -1;
    }
    // 案 GD: 浅い節点で、ただの四 (P4_BLOCK4。四三・四+二などは除く) を後ろへ。置換表の手がない残り 2〜rs_f4dd 手の節点で、
    // 並べ方の点から rs_f4d を引く (形の点は四 265 に対し活三 100 前後なので、ただの四がいつも先頭に来る)。
    // (16.51: 置換表の手のない浅い節点で 1 手目で切れなかったとき、その 1 手目の 45% が四だった。四は相手が止めるだけで、浅い所では切れにくい)
    if (sp.rs_f4d && ttmove < 0 && !op_threat && depth >= 2 * RSU && depth < (sp.rs_f4dd + 1) * RSU && !sp.rs_po) {
        int any = 0;
        for (int i = 0; i < n; i++)
            if (b->pat4[me][list[i].pos] == P4_BLOCK4) list[i].score -= sp.rs_f4d, any = 1;
        if (any) top = -1;
    }
    if (!rs_lmr_ok) rs_lmr_init();

    // S3: 手数の枝刈りの手数
    int mcp_lim = 1 << 30, hm_keep = 0, hm_lim = 1 << 30;
    // 案 HQ (16.57): 前の反復 (1〜2 段浅い読み) の置換表の上限が今の alpha より rs_tq 点以上下なら、この節点は「はっきり負けている all 節点」と見て、
    // 2 手目以降の四でない手を rs_tqr/4 段多く削る (浅い読みの値を、切る (TT の値で返す) のではなく削りの強さに使う)
    // 案 HR (16.57): 反復の間の安定。前の読み (1〜2 段浅い) と、その前の読みで値の差が rs_sv 点未満・種類 (上限・下限・正確) が同じだった節点は
    // 置換表に安定の印がある。安定な節点は 2 手目以降を rs_sr/4 段多く、印のない (前の読みで値が動いた) 節点は rs_su/4 段少なく削る
    int hr_on = sp.rs_sv && !is_pv && tthit && e.depth < depth && e.depth >= depth - sp.rs_wd;
    int hr_adj = !hr_on ? 0 : e.stab ? sp.rs_sr : -sp.rs_su;
    int hq = sp.rs_tq && !is_pv && tthit && ttflag == TT_UPPER && e.depth < depth && e.depth >= depth - sp.rs_wd &&
             ttv > -SCORE_WIN_MIN && ttv < alpha - sp.rs_tq;   // hm_keep: 案 HM で打ち切るとき、自分の形がこれ以上 (pat4) の手も残す (0 = 四だけ)
    int opot = 0;   // 相手が三・四を作れる空点の数 (案 HD/HG/HK)
    if (sp.rs_mcpt || sp.rs_mcpk || sp.rs_qr || sp.rs_mepg) for (int k = P4_FLEX3; k <= P4_FLEX4; k++) opot += b->p4cnt[op][k];
    // 案 MD (16.107): 勝負のついた節点だけ細く深く読む。手番側から見た静的評価の大きさが rs_dz 以上の節点 (攻めが決まりかけている・受けが崩れかけている) は、
    // 手数の枝刈りを HA の手数 (rs_dzm ビット 1) にし、LMR の削りを rs_dzl % にする (ビット 2)。互角の節点の広い読みは今のまま。
    // 長い詰み (21〜41 手) の証明は、受けの別の手の下の攻めを細く深く読めるかで決まる (16.106) が、全部の節点で細くすると 3 秒で負ける (HA、16.55)
    int dzon = sp.rs_dz && ply > 0 && (sev >= sp.rs_dz || sev <= -sp.rs_dz);
    if (dzon) rs_stat[12]++;
    // 案 MG (16.110): 細い形 (HA の手数・四も手数で刈る) を根から rs_mep 手目より深い節点だけで使う。根に近い節点は今の広さで手を選び、
    // 深いところの長い詰み (受けの別の手の下の攻め) だけ細く深く読む。rs_mepm ビット 1: PV の節点は広いまま
    // rs_mepc: 根の手番の色で使い分ける (ビット 1: 根が黒のとき、2: 根が白のとき、0 = 両方)。3 秒で黒番だけ 3 回続けて +14 前後、白番は −13〜+3.5 (16.110)
    // rs_mepw: 根が白のときの P (0 = rs_mep と同じ)。白番は根に近いところの広さがもっと要るかを確かめる (16.112)
    int mep = (sp.rs_mepw && ((ply & 1) ? op : me) == WHITE) ? sp.rs_mepw : sp.rs_mep;
    // 案 MW (16.126): 細くし始める深さを色ではなく根の側の形勢で決める。根の alpha が rs_mvt より上 (攻めている) なら rs_mva、-rs_mvt より下 (受けている) なら rs_mvd (0 = 色のまま)
    if (sp.rs_mvt && mep && c->ralpha > -SCORE_WIN_MIN && c->ralpha < SCORE_WIN_MIN) {
        if (c->ralpha > sp.rs_mvt && sp.rs_mva) mep = sp.rs_mva;
        else if (c->ralpha < -sp.rs_mvt && sp.rs_mvd) mep = sp.rs_mvd;
    }
    // 案 MM (16.114): 根の反復の深さが rs_mepk を超えたら、rs_meps 段ごとに P を 1 手遅らせる (持ち時間が長いほど根に近い広いところを深く取る)
    if (mep && sp.rs_mepk && c->root_depth > sp.rs_mepk) mep += (c->root_depth - sp.rs_mepk) / sp.rs_meps;
    int nar = mep && ply >= mep && !((sp.rs_mepm & 1) && is_pv) &&
              (!sp.rs_mepc || (sp.rs_mepc & (((ply & 1) ? op : me) == BLACK ? 1 : 2))) &&
              // 案 MI: rs_mepm ビット 2: 相手 (根の手番でない側) の手番の節点だけ細く、ビット 4: 根の手番の側の節点だけ細く (16.111)
              !((sp.rs_mepm & 2) && !(ply & 1)) && !((sp.rs_mepm & 4) && (ply & 1));
    // 案 MS (16.123): MG の細い節点 (nar) では、相手の形が rs_mepd 以上の点 (相手がそこに打つと活三など) をふさぐ手を手数の枝刈りから外す (HF を細い節点だけに)
    int mcdk = (nar && sp.rs_mepd) ? sp.rs_mepd : sp.rs_mcdk;
    // 案 MX (16.127): 連珠の白の手番の細い節点では、黒の禁手の点 (三三・四四) と同じ線の 4 マス以内の手を手数の枝刈りから外す。
    // 白の攻めは「黒の受けの点を禁手にする」静かな手を含み、細い読みではそれが手数の外に落ちる (白の自分の節点を細くすると負ける、16.111・16.126)
    int trk = 0;
    static uint8_t trm[MAX_PLY + 2][NCELL];
    if (sp.rs_trp && nar && me == WHITE && restricted(b, BLACK) && (b->p4cnt[BLACK][P4_FLEX3_2X] || b->p4cnt[BLACK][P4_FLEX4]) && ply <= MAX_PLY) {
        uint8_t *tm = trm[ply];
        memset(tm, 0, NCELL);
        for (int y = 0; y < b->size; y++)
            for (int x = 0; x < b->size; x++) {
                int f = to_pos(x, y), pf = b->pat4[BLACK][f];
                if (b->cell[f] != EMPTY || (pf != P4_FLEX3_2X && pf != P4_FLEX4) || !board_is_forbidden(b, f)) continue;
                for (int d = 0; d < 4; d++)
                    for (int k = 1; k <= sp.rs_trp && k <= PAD - 1; k++) tm[f + k * DIR_OFFSET[d]] = tm[f - k * DIR_OFFSET[d]] = 1;
                trk = 1;
            }
        if (trk) rs_stat[12]++;
    }
    if (sp.rs_mcp && ply > 0 && !(p1 & 1)) {
        mcp_lim = sp.rs_ma + sp.rs_mb * depth * depth / (RSU * RSU * 10);
        if (!improving) mcp_lim = mcp_lim * 2 / 3;
        if (mcp_lim < 2) mcp_lim = 2;
        // 案 HA (16.55): 手数の枝刈りの手数を深さの 1.3 乗で伸ばす (今は 2 乗で、残り 4 手で 22 手・6 手で 42 手とほぼ刈らない)。
        // 手数 = (3 + 残り手数^1.3) × rs_mcs/100、良くなっていない節点は半分。読んだ手がこの数 − 1 に達したら、四のほかは読まない
        // 案 HD: 局面の脅威の状態で手数を替える。相手が三・四を作れる空点 (pat4 が活三以上) が rs_mcpt 個以上ある節点 (受けの手が要る節点) は
        // 今までの広い手数のまま、少ない節点 (静かな節点) だけ HA の手数で強く刈る (0 = いつも HA)
        if ((sp.rs_mcpf == 1 || nar || (dzon && (sp.rs_dzm & 1))) && (!sp.rs_mcpt || opot < sp.rs_mcpt)) {
            static const int16_t mc13[64] = {0, 4, 5, 7, 9, 11, 13, 15, 17, 20, 22, 25, 28, 31, 33, 36, 39, 42, 45, 48, 52, 55, 58, 61, 65, 68, 72, 75, 79, 82, 86, 89, 93, 97, 100, 104, 108, 112, 116, 120, 123, 127, 131, 135, 139, 143, 148, 152, 156, 160, 164, 168, 173, 177, 181, 186, 190, 194, 199, 203, 207, 212, 216, 221};   // 3 + i^1.3 (i = 0 は 0)
            int m = mc13[depth / RSU < 63 ? depth / RSU : 63] * sp.rs_mcs / 100;
            if (!improving) m /= 2;
            // 案 HG: HD の連続版。相手の三・四の点 1 個ごとに手数を rs_mcpk/10 手足す (今の 2 乗の手数を超えない)
            // 案 MN (16.116): 根が白のときの MG の細い節点では HG の幅 (rs_mepg) を使う (白番は受けの手を残したい、16.111/16.112)
            int mk = (nar && sp.rs_mepg && ((ply & 1) ? op : me) == WHITE) ? sp.rs_mepg : sp.rs_mcpk;
            if (mk) { m += mk * opot / 10; if (m > mcp_lim + 1) m = mcp_lim + 1; }
            mcp_lim = m - 1 < 1 ? 1 : m - 1;
        }
        // 案 OW (15.89): 細い節点の手数の上限を、上限のない木で測った「何番目の手が切るか」から決めた定数にする。
        // 良くなっていない節点は rs_mcn 手、良くなっている節点はそれに rs_mci 手足す (深さは使わない。後ろの手の効率は深さで上がらない)
        if (nar && sp.rs_mcn) mcp_lim = sp.rs_mcn + (improving ? sp.rs_mci : 0);
        // 案 HM (16.56): 幅の記憶。前の反復でこの局面が all 節点だったとき、alpha より rs_wm 点以内まで届いた手 (惜しかった手) が
        // 何手目までだったかを置換表に覚えておき、深く読み直すときは「その手数 + rs_ws 手」で打ち切る (四は残す)。
        // 幅を深さの式で一律に決める (Rapfi・HA) のではなく、浅い読みが見せた「争いのある手の数」で節点ごとに決める
        if (sp.rs_wm && tthit && ttflag == TT_UPPER && e.wid > 0 && !is_pv && e.depth < depth && e.depth >= depth - sp.rs_wd) {
            int wl = e.wid - 1 + sp.rs_ws;
            if (wl < 1) wl = 1;
            if (sp.rs_wr) hm_lim = wl;   // 案 HN: 打ち切らずに、その順位より後ろの手を rs_wr/4 段多く削る
            else if (wl < mcp_lim) mcp_lim = wl, hm_keep = sp.rs_wk;
        }
        // 案 HT (16.58): 末端近くの all 節点は前の反復の記憶 (置換表の順位) がない (残り 0〜1 手で 7〜28%)。
        // 同じ祖父母の下で直前に終わった all 節点 (いとこ: 祖父母の手と親の手だけが違う局面) の「惜しかった手の順位」を借りて HN と同じに削る
        if (sp.rs_ht && hm_lim == (1 << 30) && !is_pv && ply >= 2 && ply < MAX_PLY && depth <= sp.rs_ht * RSU && c->sib_gp[ply] == c->vid[ply - 2]) {
            int wl = c->sib_cw[ply] + sp.rs_ws + sp.rs_htx;
            hm_lim = wl < 1 ? 1 : wl;
        }
    }
    int ttpv = is_pv || (tthit && ttflag == TT_EXACT);
    int vmax = -(1 << 30);   // rs_rpol: 候補の形の点の最大 (削りを点の差で増やす)
    if (sp.rs_rpol)
        for (int i = 0; i < n; i++)
            if (list[i].value > vmax) vmax = list[i].value;
    int vtop = -(1 << 30);   // 案 GE: 候補の形の点の最大
    if (sp.rs_gap)
        for (int i = 0; i < n; i++)
            if (list[i].value > vtop) vtop = list[i].value;

    // 案 IF (16.67): rs の ProbCut。深い非 PV 節点で、並べ方の上位 rs_pcn 手 (rs_pcm ビット 1 なら三・四の手だけ) を rs_pcr 手浅く、
    // beta + rs_pc の窓で読む。どれかが超えたら、深く読んでも beta を超えるとみて切る。深い反復ほど効く削り (3 秒 → 10 秒の伸び用)。
    // 置換表が「同じくらいの深さで rb に届かない」と言っているときはしない
    if (sp.rs_pc && !is_pv && ply > 0 && excl < 0 && !op_threat && !tzon && depth >= sp.rs_pcd * RSU && beta > -SCORE_WIN_MIN && beta + sp.rs_pc < SCORE_WIN_MIN &&
        !(tthit && e.depth >= depth - sp.rs_pcr * RSU && ttv < beta + sp.rs_pc && ttflag != TT_LOWER)) {
        int rb = beta + sp.rs_pc, tries = 0, pdp = depth - RSU - sp.rs_pcr * RSU;
        Move pl[MAX_MOVES];
        memcpy(pl, list, sizeof(Move) * n);
        for (int i = 0; i < n && tries < sp.rs_pcn; i++) {
            if (i == 0 && top >= 0) {
                if (top) { Move t = pl[0]; pl[0] = pl[top]; pl[top] = t; }
            } else pick_move(pl, i, n);
            int q = pl[i].pos, a4 = b->pat4[me][q];
            if ((sp.rs_pcm & 1) && a4 < P4_FLEX3) continue;
            if (restricted(b, me) && board_is_forbidden(b, q)) continue;
            tries++;
            if (ply < MAX_PLY) c->natt[ply] = a4 >= P4_BLOCK4 ? 2 : a4 >= P4_FLEX3 ? 1 : 0, c->mvty[ply] = a4 >= P4_BLOCK4 ? 3 : a4 >= P4_FLEX3 ? 2 : b->pat4[op][q] >= P4_FLEX3 ? 1 : 0;
            if (ply + 1 <= MAX_PLY) c->cbest[ply + 1] = -1;
            board_move(b, q);
            int v = -rs_pvs(c, -rb, -rb + 1, pdp, ply + 1, 0, !cut);
            board_undo(b);
            if (c->stop) return 0;
            if (v >= rb) {
                rs_stat[12]++;
                if (v < SCORE_WIN_MIN) tt_store_w(b->hash, v, q, pdp + RSU, TT_LOWER, ply, 0);
#ifdef G2_RDUMP
                SH(3), KM(2), sh_ek[ply < MAX_PLY + 4 ? ply : MAX_PLY + 3] = 2;
#endif
                return v >= SCORE_WIN_MIN ? v : v - sp.rs_pc;
            }
        }
    }
    int best = -SCORE_INF, bestmove = -1, alpha0 = alpha, searched = 0, hm_cw = 0, refu = -1;
#ifdef G2_RDUMP
    int rd_j2 = -1;   // 16.139: 3 手目に読んだ手の list の番号 (FB の「残りの手」の始まり)
    if (ply < MAX_PLY + 4) rd_pqn[ply] = 0;
    double rd_nb0 = 0;   // 16.139: この節点の候補 (置換表の手を除く) の履歴の更新回数の平均 (手を読む前)
    if (c->id == 0) {
        int nn = 0;
        for (int k = 0; k < n; k++) if (list[k].score < (1 << 26)) rd_nb0 += rd_ncount(me, sp.rs_hist ? prev : -1, list[k].pos), nn++;
        if (nn) rd_nb0 /= nn;
    }
    if (c->id == 0 && !is_pv && excl < 0 && depth >= 2 * RSU && n >= 4 && (++rd_csc & 63) == 0) {   // 16.139: 静かな手の並べ方の点の内訳のばらつき
        double sm[5] = {0}, sq[5] = {0}, ast = 0, ahs = 0;
        int nqc = 0;
        for (int k = 0; k < n; k++) {
            const int qk = list[k].pos;
            if (b->pat4[me][qk] >= P4_FLEX3 || b->pat4[op][qk] >= P4_FLEX3 || list[k].score >= (1 << 26)) continue;
            const double x[5] = {16.0 * list[k].value, c->history[me][qk] / 64, (sp.rs_hist && prev >= 0) ? rs_cmh[RS_SHC][prev][qk] : 0,
                                 (sp.rs_rcm && prev >= 0) ? RS_RCM(qk) : 0, (sp.rs_rfu && lastown0 >= 0) ? RS_RFU(qk) : 0};
            for (int t = 0; t < 5; t++) sm[t] += x[t], sq[t] += x[t] * x[t];
            ast += x[0] < 0 ? -x[0] : x[0];
            const double hx = x[1] + x[2] + x[3] + x[4];
            ahs += hx < 0 ? -hx : hx;
            nqc++;
        }
        if (nqc >= 4) {
            rd_cs[0]++;
            for (int t = 0; t < 5; t++) { double m = sm[t] / nqc, var = sq[t] / nqc - m * m; rd_cs[1 + t] += rd_sqrt(var); }
            rd_cs[6] += ast / nqc, rd_cs[7] += ahs / nqc;
        }
    }
#endif
    int zl[8], nzl = 0;   // 案 LP
    int gj_pos[16], gj_dir[16], gj_kind[16], gj_n = 0;   // 案 GJ
#ifdef G2_RDUMP
    int rd_fc = 3;
    long re_bd = -1;
    int re_bq = -1, re_q1 = -1, re_q2 = -1;   // 案 RE の計測: 手間の一番大きい手 (2 手目以降)、1・2 番目に読んだ手
#endif
    int quiet_tried[MAX_MOVES], nq = 0;
#ifdef G2_TRACE
    int tr_vis = 0;
#endif
    int mr_done = 0, mr_k[8], mr_nk = 0;   // 案 IU: 残した手
    int etc_done = 0, etc_hit = 0, etc_v = 0;   // 案 NF
    long etc_n0 = 0, etc_c0 = 0;
#ifdef G2_RDUMP
    rs_eb[eb_t][eb_d][1]++;
    SH(4), KM(3);
    if (op_threat) SH(19);
    if (eb_t == 2) { rs_hn[eb_d][0]++; rs_hn[eb_d][1] += tthit; rs_hn[eb_d][2] += hm_lim < (1 << 30); if (tthit) rs_hn[eb_d][5] += (double)(depth - e.depth) / RSU; }
#endif
    int fx[8], nfx = 0;   // 案 NB: 相手の達四の点
    if (sp.rs_dfx && op_threat && !restricted(b, op)) {
        for (int y = 0; y < b->size && nfx < 8; y++)
            for (uint32_t row = board_cand_row(b, y); row && nfx < 8; row &= row - 1) {
                const int x = to_pos(0, y) + __builtin_ctz(row);
                if (b->pat4[op][x] == P4_FLEX4) fx[nfx++] = x;
            }
        if (nfx >= 8) nfx = 0;   // 多すぎる (数えきれない) ときは使わない
    }
    int lastown = b->nmoves >= 2 ? b->moves[b->nmoves - 2] : -1;
    // 速さ (17.14): 細い節点 (案 MG の nar) で手数の枝刈りの手数に達したら、残りの手を選び直さず (pick_move) 詰め直さずに (下の S3) ここで終える。
    // 既定の設定では nar の節点で手数の枝刈りから外れる手 (四は nar では外れない・rs_mr・rs_mcdk/rs_mepd・HM の rs_wk・rs_l2) がなく、
    // 打ち切る条件が選ぶ手によらないので、下の S3 が残りを全部捨てるのと同じ (読む手・順番・ノード数は同じ)。細い節点の多くはここで終わる
#ifndef G2_TRACE
    const int nar_drop = nar && !sp.rs_mr && !sp.rs_l2 && !mcdk && !hm_keep && !sp.rs_dom && !sp.rs_lp && !trk && sqmv < 0;
#else
    const int nar_drop = 0;   // 追跡版は S3 の記録 (P mcp) を残す
#endif
    for (int i = 0; i < n; i++) {
        if (nar_drop && searched >= mcp_lim && best > -SCORE_WIN_MIN) {
            if (tf) n = rs_gen_count(b, me, op, op_threat), rs_tf_end(), tf = 0;   // 案 TF: 生成しないまま終える
            rs_stat[4] += n - i; n = i; break;
        }
        if (tf && i > 0) {
            // 案 TF: 置換表の手で切れなかった。その下の読みが書いた履歴を戻し、生成した時点と同じ表・killer で生成してから書き戻す。
            // 1 手目 (置換表の手、+2^28 で最大) を先頭に入れ替えるのは、生成してから 1 手目を読んだときと同じ
            for (int k = rs_jn_top - 1; k >= tf_mark; k--) rs_jn_swap(k);
            const int k0 = c->killer[ply][0], k1 = c->killer[ply][1];
            c->killer[ply][0] = tf_k0, c->killer[ply][1] = tf_k1;
            n = rs_gen_fast(c, list, me, op, op_threat, ttmove, ply, prev, lastown0, &top);
            if (sqmv >= 0) rs_sq_bump(list, n, sqmv, &top);   // 案 MY
            c->killer[ply][0] = k0, c->killer[ply][1] = k1;
            for (int k = tf_mark; k < rs_jn_top; k++) rs_jn_swap(k);
            rs_tf_end(), tf = 0;
            if (top) { Move t = list[0]; list[0] = list[top]; list[top] = t; }
            if (i >= n) break;
        }
        // 案 NF (16.133): ETC (子の局面の置換表で先に切る)。1 手目 (置換表の手) で切れなかった深い非 PV の節点で、残りの手の子の局面を置換表で引き、
        // 子の上限 (か値) が -beta 以下 = この手の値が beta 以上なら、読まずに切る。石は増えるだけ (取りも繰り返しもない) なので、
        // 同じ局面に別の順で着くことが多く、置換表の値をそのまま使える。延長する三は延長した深さで読んだ子だけ使う (rs_etcm ビット 1 で外す)
        if (sp.rs_etc && !etc_done && i == (ttmove >= 0 ? 1 : 0) && !is_pv && excl < 0 && ply > 0 && depth >= sp.rs_etcd * RSU) {
            etc_done = 1, etc_c0 = c->nodes;
            rs_etcs[0]++;
            int etc_q = -1;
            for (int k = i; k < n; k++) {
                const int q2 = list[k].pos;
                TTData ce;
                rs_etcs[4]++;
                if (!tt_probe(b->hash ^ board_zobrist(me, q2), &ce)) continue;
                rs_etcs[5]++;
                const int a42 = b->pat4[me][q2];
                const int need = depth - RSU + ((sp.rs_etcm & 1) ? 0 : (a42 >= P4_FLEX3 && a42 <= P4_FLEX3_2X ? sp.rs_ext3 : 0));
                if (ce.depth < need || ce.flag == TT_LOWER) continue;
                const int cv = -value_from_tt(ce.value, ply + 1);
                if (cv < beta) continue;
                if (restricted(b, me) && !legal(b, me, q2)) continue;
                etc_hit = 1, etc_v = cv, etc_q = q2;
                break;
            }
            if (etc_hit) {
                rs_etcs[1]++;
                etc_n0 = c->nodes;
                if (sp.rs_etc & 2) {
                    tt_store_w(b->hash, etc_v, etc_q, depth, TT_LOWER, ply, 0);
                    return etc_v;
                }
            }
        }
        if (i == 0 && top >= 0) {
            if (top) { Move t = list[0]; list[0] = list[top]; list[top] = t; }
        } else pick_move(list, i, n);
        int q = list[i].pos;
        if (q == excl) continue;
        TR_NEXT(q);
        int a4 = b->pat4[me][q], d4 = b->pat4[op][q];
        if ((sp.rs_lp || sp.rs_sq) && ply + 1 <= MAX_PLY) c->rll[ply + 1] = 0;
        int four = a4 >= P4_BLOCK4, three = a4 >= P4_FLEX3 && a4 <= P4_FLEX3_2X;
        int defend = d4 >= P4_FLEX3;   // 相手の三・四の点をふさぐ
        int trivial = a4 < P4_FLEX2 && d4 < P4_FLEX2;
        // 案 NE (16.132): 孤立した四 (四を作るだけで、ほかの 3 方向に二も作らず (pat4 がちょうど P4_BLOCK4)、相手の線もふさがない手) は、
        // 相手が止めると自分の番に戻り、局面は「元の局面 + ほとんど働かない自分の石 + 相手の石」になる。石が増えて得をするのは相手だけなので、
        // 元の局面の最善より良くなれない、とみた。非 PV (ビット 1)・PV (ビット 2) の節点で読まない。ただし四の石は後の手で育った線の三・四に加わることがあり
        // (VCT の勝ちの約 1% が使う、16.134)、3 秒で −11/111 だったので既定は無効 (16.132、11 月の案 N と同じ結論)。
        // 非 PV の節点で読む手の 11%・子のノードの 11% (下調べ)。白番で相手 (黒) の止める点が禁手なら勝ちの四なので残す
        if (sp.rs_lnf && a4 == P4_BLOCK4 && d4 < sp.rs_lnfd && (is_pv ? (sp.rs_lnf & 2) : (sp.rs_lnf & 1)) && !rs_lnf_win(b, me, op, q)) { rs_stat[12]++; continue; }
        // 案 NB (16.131): 相手に活三 (達四の点) がある節点で、四でなく、相手の達四の点のどれかと同じ線の 5 マス以内に入らない手は、
        // 打っても達四の点が残り、子で入ってすぐ負ける (G2 の木の 12%、Rapfi は 3%)。打たずに負けの値とし、読んだ手に数えない
        // (読んだ手の数で決まる削り・手数の枝刈りが、受けにならない手で進まないように)。相手が禁じ手のある黒なら達四の点が禁手かもしれないので使わない
        if (nfx > 0 && !four) {
            int ok = 1;
            for (int k = 0; k < nfx && ok; k++) {
                int dx = pos_x(q) - pos_x(fx[k]), dy = pos_y(q) - pos_y(fx[k]);
                if (dx < 0) dx = -dx;
                if (dy < 0) dy = -dy;
                ok = (dx == 0 || dy == 0 || dx == dy) && (dx > dy ? dx : dy) <= 5;
            }
            if (!ok) {
                const int vl = -(SCORE_WIN - ply - 3);
                if (vl > best) best = vl;
                rs_stat[12]++;
                continue;
            }
        }
        // 案 LD (16.95): 支配された点の静かな手は読まない (ビット 1) か、多く削る (ビット 2)
        int dom = 0;
        if (sp.rs_dom && ply > 0 && searched > 0 && !four && !three && !defend && !op_threat && depth >= sp.rs_domd * RSU) {
            int dr = rs_dominated(b, q, sp.rs_domk);
            if (dr == 1 || (dr == 2 && (sp.rs_dom & 4))) {
                rs_stat[12]++;
                if (sp.rs_dom & 1) continue;
                dom = 1;
            }
        }
        // 案 EV: 静かな手でも、打った後にもう 1 手打てたら VCF がある手 (VCF の脅し、λ2) は攻めの手とみなす。
        // 調べるのは止め三以上 (rs_l2p) を作る手だけ (新しい四の点を作らない手は VCF の脅しにほぼならない)。
        // 三・四と同じく手数の枝刈りと削りから外し (rs_l2m のビット 1・2)、rs_l2x だけ延長する。VCF を調べた局面数はノードに足す
        int l2 = 0;
        if (sp.rs_l2 && !four && !three && a4 >= sp.rs_l2p && !op_threat && depth >= sp.rs_l2d * RSU && ply > 0 &&
            !(restricted(b, me) && board_is_forbidden(b, q))) {
            long n0 = g_tz_extra_nodes;
            l2 = tz_probe_extra(b, me, q, sp.rs_l2n);
            c->nodes += (g_tz_extra_nodes - n0) * sp.rs_l2c / 100;
            if (l2) rs_stat[8]++;
        }
        // S3: 手数の枝刈り (勝ち筋が残っている間だけ。四は残す)
        int mr_kept = 0;
        for (int k = 0; k < mr_nk; k++) mr_kept |= mr_k[k] == q;
        if (searched > 0 && best > -SCORE_WIN_MIN && (!four || sp.rs_mcx || nar) && !mr_kept && !(l2 && (sp.rs_l2m & 1)) && !(mcdk && d4 >= mcdk) && !(hm_keep && a4 >= hm_keep) && !(trk && trm[ply][q]) && !(q == sqmv && (sp.rs_sqm & 2))) {
            if (searched >= mcp_lim && sp.rs_l2 && (sp.rs_l2m & 1)) { rs_stat[4]++; continue; }   // 案 EV: 後ろの VCF の脅しを残すため 1 手ずつ見る
            if (searched >= mcp_lim) {
                // ここから先の四でない手はすべて読まない (searched と best は減らない)。残りを四だけに詰めて、
                // 残りの手を 1 手ずつ選び直す手間 (手の数の 2 乗) をなくす。読む手と順番は同じ
                int w = i, mr_on = sp.rs_mr && !mr_done && !op_threat && depth >= sp.rs_mrd * RSU && alpha > -SCORE_WIN_MIN && alpha < SCORE_WIN_MIN, mr_left = sp.rs_mrn;
                mr_done = 1;   // 案 IU: 調べるのは節点ごとに最初の 1 回だけ
                for (int j = i; j < n; j++) {
                    int qj = list[j].pos;
                    int kept = 0;
                    for (int k = 0; k < mr_nk; k++) kept |= mr_k[k] == qj;
                    if (kept || (b->pat4[me][qj] >= P4_BLOCK4 && !sp.rs_mcx && !nar) || (mcdk && b->pat4[op][qj] >= mcdk) || (hm_keep && b->pat4[me][qj] >= hm_keep) || (trk && trm[ply][qj]) || (qj == sqmv && (sp.rs_sqm & 2))) { list[w++] = list[j]; continue; }   // 案 HF: 相手の形が rs_mcdk 以上の点の受けも残す
                    // 案 IU (16.82): 手数で切る手でも、打った後の静的評価が alpha + rs_mr より上 (意外に良さそう) なら、rs_mrn 手まで残して読む
                    if (mr_on && mr_left > 0 && !(restricted(b, me) && board_is_forbidden(b, qj))) {
                        BoardSums ls;
                        board_probe_sums(b, qj, me, &ls);
                        if (!ls.p4cnt[op][P4_FIVE] && !ls.p4cnt[op][P4_FLEX4]) {
                            int ev = -evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
                            if (ev > alpha + sp.rs_mr && mr_nk < 8) { list[w++] = list[j]; mr_left--; mr_k[mr_nk++] = qj; rs_stat[12]++; }
                        }
                    }
                }
                rs_stat[4] += n - w;
#ifdef G2_TRACE
                if (TR_HERE && ply < tr_len) {
                    int was = 0, kept = 0;
                    for (int j = i; j < n; j++) was |= list[j].pos == tr_path[ply];
                    for (int j = i; j < w; j++) kept |= list[j].pos == tr_path[ply];
                    if (was && !kept) TRP("P mcp ply %d d %d searched %d lim %d hm %d n %d\n", ply, depth, searched, mcp_lim, hm_lim < (1 << 30) ? hm_lim : -1, n);
                }
#endif
                n = w;
                i--;
                continue;
            }
            if (sp.rs_triv && trivial && depth < sp.rs_triv * RSU) { rs_stat[4]++; continue; }
        }
        // 案 HU (16.58): HN の順位より rs_wq − 1 手以上後ろの手で、自分の三・四も作らず、相手の三以上の点もふさがない静かな手は読まない
        // (HM は順位より後ろを三も含めて打ち切って負けた。三と受けは HN の削りで残し、静かな手だけを順位で打ち切る)
        if (sp.rs_wq && searched > 0 && searched >= hm_lim + sp.rs_wq - 1 && best > -SCORE_WIN_MIN && !four && a4 < P4_FLEX3 && d4 < P4_FLEX3) { rs_stat[4]++; continue; }
        // 案 GJ: 同じ線の脅威の重複を読まない。残り rs_dd 手未満の PV でない節点で、ただの三 (P4_FLEX3) かただの四 (P4_BLOCK4) を作る手は、
        // 同じ向きの同じ線の 4 マス以内で、もう読んで切れなかった同じ種類の脅威の手があれば読まない
        // (同じ線に三を作る場所が 2〜3 通りあり、1 つが切れないなら他もまず切れない。浅い所で読む手の大半は三・四・ふさぐ手、16.51)
        int gj_d = -1;
        if (sp.rs_dd && depth < sp.rs_dd * RSU && !is_pv && (a4 == P4_FLEX3 || a4 == P4_BLOCK4)) {
            const int want = a4 == P4_FLEX3 ? P_F3 : P_B4;
            for (int d = 0; d < 4; d++)
                if (b->pat[me][q][d] == want) { gj_d = d; break; }
            if (gj_d >= 0 && searched > 0 && best > -SCORE_WIN_MIN) {
                int dup = 0;
                for (int k = 0; k < gj_n && !dup; k++)
                    dup = gj_dir[k] == gj_d && gj_kind[k] == a4 && g_line_id[gj_d][gj_pos[k]] == g_line_id[gj_d][q] &&
                          abs((int)g_line_pos[gj_d][gj_pos[k]] - (int)g_line_pos[gj_d][q]) <= 4;
                if (dup) { rs_stat[4]++; continue; }
            }
        }
        // 案 GF / GI: 浅い節点の候補を脅威の種類で作る。残り rs_tc 手未満の PV でない節点で、1 手目を読んだ後は、
        // 自分の四・三を作る手と、相手の三・四の点をふさぐ手 (と相手の活三の節点の受け) だけを読む。形の二や静かな手は読まない。
        // GI: 1 手目が alpha より rs_tcm 以上低かった (この節点は切れそうにない) ときだけ絞る。rs_tcm が大きな負なら GF (いつも絞る)
        if (sp.rs_tc && searched > 0 && !is_pv && best > -SCORE_WIN_MIN && !four && !three && !defend && !op_threat &&
            depth < sp.rs_tc * RSU && best < alpha - sp.rs_tcm) { rs_stat[4]++; continue; }
        // 案 GE: 浅い所の絞り込みを節点ごとに。残り rs_gapd 手未満の PV でない節点で、形の点がその節点の候補の最大より rs_gap 以上低い手 (四を除く) は読まない。
        // (16.51: 残り 3 手未満で G2 は節点あたり 4.2〜4.5 手、Rapfi は 1.0〜1.2 手読む。決まった手数で切る代わりに、形の点の差で「この節点の本命から遠い手」を落とす)
        if (sp.rs_gap && searched > 0 && !is_pv && best > -SCORE_WIN_MIN && !four && depth < sp.rs_gapd * RSU && list[i].value < vtop - sp.rs_gap) { rs_stat[4]++; continue; }
        // 案 BG: 浅い所で、位置によらない履歴 (BA + BD) がはっきり悪い静かな手は読まない
        if (sp.rs_hp && searched > 0 && best > -SCORE_WIN_MIN && !four && !three && !defend && !op_threat && depth <= sp.rs_hpd * RSU) {
            int hs = (prev >= 0 ? RS_RCM(q) : 0) + (lastown0 >= 0 ? RS_RFU(q) : 0);
            if (hs < -sp.rs_hp * (dp > 0 ? dp : 1)) { rs_stat[4]++; continue; }
        }
        // 案 EK: 戦いの場所に絞る。浅い非 PV の節点で、直前の相手の手と自分の手の両方から rs_loc マスより遠い静かな手は読まない
        // (局面を「今の戦い」と「それ以外」に分け、それ以外の静かな手は浅い所では考えない)
        if (sp.rs_loc && !is_pv && searched > 0 && best > -SCORE_WIN_MIN && !four && !three && !defend && !op_threat &&
            depth <= sp.rs_locd * RSU && prev >= 0 && lastown0 >= 0 && cheb_dist(q, prev) > sp.rs_loc && cheb_dist(q, lastown0) > sp.rs_loc) {
            rs_stat[4]++;
            continue;
        }
        if (restricted(b, me) && board_is_forbidden(b, q)) continue;
        if (ply < MAX_PLY) c->natt[ply] = four ? 2 : three ? 1 : 0, c->mvty[ply] = four ? 3 : three ? 2 : defend ? 1 : 0;

        // 延長: 置換表の手を少し深く (S6)
        int ext = 0;
        // 案 BN: 相手の脅威のない節点で、位置によらない履歴 (BA + BD) がはっきり悪い三・受けの手は、延長と「削らない」扱いを外す
        int tbad = 0;
        if (sp.rs_tred && searched > 0 && !op_threat && !four && (three || defend)) {
            int hs = (prev >= 0 ? RS_RCM(q) : 0) + (lastown0 >= 0 ? RS_RFU(q) : 0);
            tbad = hs < -sp.rs_tred;
        }
        if (sp.rs_ttext && q == ttmove) ext = sp.rs_ttext;
        if (sp.rs_only && q == ttmove && only_tt) ext = sp.rs_only;
        // 活三・四を作る手の延長 (相手に受けを強いる手。延びすぎないよう根の深さの ext_limit/2 倍まで)
        if ((sp.rs_ext3 || sp.rs_ext4) && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) {
            if (three && sp.rs_ext3 > ext && !(tbad && (sp.rs_tredm & 1))) {
                ext = sp.rs_ext3;
                // 案 CE: 1 本の線だけの活三 (P4_FLEX3) は延長を rs_e3s に、ほかの線の形も伴う三 (活三+・三三) は rs_e3m にする (-1 = rs_ext3 のまま)
                if (a4 == P4_FLEX3 && sp.rs_e3s >= 0) ext = sp.rs_e3s;
                if (a4 != P4_FLEX3 && sp.rs_e3m >= 0) ext = sp.rs_e3m;
            }
            if (four && sp.rs_ext4 > ext) ext = sp.rs_ext4;
            if (four && op_threat && sp.rs_e4d > ext) ext = sp.rs_e4d;   // 案 HX: 受けの四 (相手に活三がある節点の四) だけ延長
            // 案 JA (15.35): 四の延長を、根の判断に効く所 (ビット 1: PV の節点、ビット 2: 根から 2 手以内) に限る。全部の四の延長 (ext4) は木が 2〜5 倍で 3 秒に負けた
            if (four && sp.rs_e4p > ext && (((sp.rs_e4pm & 1) && is_pv) || ((sp.rs_e4pm & 2) && ply < 2))) ext = sp.rs_e4p;
            // 案 HV (16.58): HN の順位より後ろの三 (前の反復で争いのなかった三) は延長しない (rs_wx = 1)
            if (sp.rs_wx && three && !four && searched >= hm_lim && !is_pv) ext = 0;
        }
        // 案 IW (16.84): 根の四 (search.c) と、根の子から rs_r4xp 手目まで (ply 1 = 根の子) の四は rs_r4x/4 段延長する。四と相手の止めで 2 手使うので、根で四と静かな手を比べると
        // 四の後ろが 2 手浅く読まれ、四が不利に見える (打つべき四を打たない悪手 10/33、15.34)。根の近くだけなので木はほとんど増えない
        if (sp.rs_r4x && four && ply <= sp.rs_r4xp && sp.rs_r4x > ext) ext = sp.rs_r4x;
        // 案 EF: 種を rs_seedt 点以上増やす静かな手 (次に両取りを作れる準備の手) は rs_seedx だけ延長する
        if (seedon && sp.rs_seedx && !four && !three && list[i].seed >= sp.rs_seedt && sp.rs_seedx > ext &&
            2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) ext = sp.rs_seedx;
        if (l2 && sp.rs_l2x > ext && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) ext = sp.rs_l2x;
        if (tzon && sp.rs_tzx > ext && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) ext = sp.rs_tzx;
        // 案 EW: singular 延長 (置換表の手のほかが、置換表の値より少し下の窓にも届かなければ、その手だけが良い = 延長)。
        // 届いた場合: 窓が beta 以上なら複数の手で切れる (multi-cut) として返し、置換表の値が beta 以上ならこの手を少し浅く読む
        if (sp.rs_se && q == ttmove && excl < 0 && ply > 0 && ply < MAX_PLY && depth >= sp.rs_se * RSU && tthit &&
            (ttflag == TT_LOWER || ttflag == TT_EXACT) && ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN && e.depth >= depth - sp.rs_sete) {
            int sbeta = ttv - sp.rs_sem * depth / RSU;
            int sd = depth * sp.rs_sed / 100;
            c->excl[ply] = q;
            int sv = rs_pvs(c, sbeta - 1, sbeta, sd, ply, 0, cut);
            c->excl[ply] = -1;
            if (c->stop) return 0;
            c->natt[ply] = four ? 2 : three ? 1 : 0, c->mvty[ply] = four ? 3 : three ? 2 : defend ? 1 : 0;
            if (sv < sbeta) {
                rs_stat[9]++;
                int se = (!is_pv && sv < sbeta - sp.rs_sedm) ? sp.rs_sex2 : sp.rs_sex;
                if (se > ext && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) ext = se;
            } else if (sp.rs_semc && sbeta >= beta) {
                return sbeta;
            } else if (ttv >= beta) {
                ext -= sp.rs_seneg;
            }
        }
        int nd = depth - RSU + ext, v;

        // S2: 手ごとの削り (最初の手以外、根では 3 手目から)
        int r = 0, svx = -1;   // svx: 案 SV の文脈 (-1 = 使わない)
#ifdef G2_RDUMP
        if (rd_j2 < 0 && searched == 2) rd_j2 = i;
#endif
        if (sp.rs_lmr && depth >= 2 * RSU && searched >= 1 + (ply == 0) && !(p1 & 2)) {
            const int sn = sp.rs_tr ? rs_tr_rank(list, n, i, searched) : searched;   // 案 TR: 削りの「何手目」(既定は読んだ順)
            float base = rs_lmr_tab[dp < 63 ? dp : 63][sn < 63 ? sn + 1 : 63];
            r = (int)(base * ((c->id & 1) && sp.rs_hlmr ? sp.rs_hlmr : sp.rs_lmr) * RSU / 200);   // 案 CH: 奇数番の補助スレッドは削りの強さ rs_hlmr
            if (dzon && (sp.rs_dzm & 2)) r = r * sp.rs_dzl / 100;   // 案 MD
            if (ttpv) r -= RSU / 2 * sp.rs_rpv / 100;
            if (cut) r += RSU / 2 * sp.rs_rcut / 100;
            if (!improving) r += RSU / 4;
            if (four) r -= sp.rs_r4;
            else if (three) r -= sp.rs_r3;
            if (op_threat && !defend && !four) {
                // 相手の活三に、ふさがない受け (遠い受け) は削りを増やす
                if (prev >= 0 && cheb_dist(q, prev) > 4) r += RSU / 2;
                if (lastown >= 0 && cheb_dist(q, lastown) > 4) r += RSU / 2;
            }
            // 続けての攻め: 2 手前の自分の手が三・四で、この手も三・四なら削りを減らす
            if (!op_threat && ply >= 2 && c->natt[ply - 2] && (three || four)) r -= RSU / 2;
            if (sp.rs_rh) {
                int hs = c->history[me][q];
                // rs_rhc: 削りの加減に応手の履歴 (1 = 位置の応手、2 = 位置によらない応手も) を足す
                if (sp.rs_rhc && prev >= 0) {
                    hs += rs_cmh[RS_SHC][prev][q];
                    if (sp.rs_rhc >= 2) hs += RS_RCM(q);
                }
                r -= hs / sp.rs_rh;
            }
            if (sp.rs_rpol) {
                // 形の点が候補の最大より低いほど深く削る (1 手分まで)
                int extra = (vmax - list[i].value) / sp.rs_rpol;
                r += extra < RSU ? extra : RSU;
            }
            if (seedon && sp.rs_seedr && !four && !three) {
                // 案 EA: 種を増やす静かな手は削りを減らし、増やさない手は増やす (1 点あたり rs_seedr/100 手、±1 手まで)
                int sr = (list[i].seed - 1) * sp.rs_seedr * RSU / 100;
                if (sr > RSU) sr = RSU;
                if (sr < -RSU) sr = -RSU;
                r -= sr;
            }
            // 案 EU: 非対称の削り。根の側の静かな手は rs_asym/4 手多く削り、相手の静かな手は同じだけ少なく削る
            // (自分の構想は狭く、相手の準備の手は広く読む。負けの多くは相手の静かな積み上げを見落とすことから来る、16.27)
            if (sp.rs_asym && !four && !three && !defend) r += (ply & 1 ? -1 : 1) * sp.rs_asym * RSU / 4;
            // 案 HK (16.56): 静かな節点 (相手の三・四の点が rs_qrt 個未満) では、2 手目以降の四でない手をさらに rs_qr/4 手削る。
            // Rapfi は残す手が少ないうえに、残した手も深く削る (all 節点の 1 手あたりの深さの減り 残り 6 で 2.4 手、G2 の HA では 1.5 手)。
            // 静かな節点だけ Rapfi の形 (狭く・深く削る) にして、受けの要る節点は今の形のまま残す
            if (sp.rs_qr && opot < sp.rs_qrt && !four) r += sp.rs_qr;
            if (searched >= hm_lim && !four) r += sp.rs_wr;   // 案 HN
            // 案 MR (16.122): 根の側が押されている (根の alpha が -rs_dft より下) とき、根に近い (rs_dfp 手目まで) 相手の節点 (ビット 1 で相手の節点だけ) で、
            // 後ろに並ぶ静かな手の削りを rs_dfr/4 段減らす (ビット 2: HN の 1 段も外す)。決め手の局面の Rapfi の反駁は、並べ方の後ろにある静かな手 (16.121)
            if (sp.rs_dfr && !four && ply <= sp.rs_dfp && (!(sp.rs_dfm & 1) || (ply & 1)) && c->ralpha < -sp.rs_dft && c->ralpha > -SCORE_WIN_MIN) {
                r -= sp.rs_dfr;
                if ((sp.rs_dfm & 2) && searched >= hm_lim) r -= sp.rs_wr;
                rs_stat[12]++;
            }
            // 案 IA (16.64): 1 手目が alpha を超えなかった節点では、その反駁の手 (相手の最善の応手) を止められない静かな手も、たぶん同じ応手で負ける。
            // 反駁の点と同じ線 (縦横斜め) の 4 マス以内に入らない静かな手 (四・三・受けでない) を rs_ia/4 段多く削る
            if (sp.rs_ia && refu >= 0 && !is_pv && !four && !three && !defend && q != refu) {
                int dx = pos_x(q) - pos_x(refu), dy = pos_y(q) - pos_y(refu);
                if (dx < 0) dx = -dx;
                if (dy < 0) dy = -dy;
                if (!((dx == 0 || dy == 0 || dx == dy) && (dx > dy ? dx : dy) <= 4)) r += sp.rs_ia;
            }
            else if (hm_lim < (1 << 30) && sp.rs_wl) r -= sp.rs_wl;
            if (sp.rs_lp && nzl > 0 && !is_pv && !four && !three && !defend) {
                int hit = 0;
                for (int k = 0; k < nzl && !hit; k++) hit = zl[k] == q || rs_sharewin_k(b, q, zl[k], 0);
                if (!hit) r += sp.rs_lp, rs_stat[12]++;
            }
            if (sp.rs_le && refu >= 0 && !is_pv && !four && !three && !defend && q != refu && !rs_sharewin(b, q, refu) &&
                !((sp.rs_lem & 2) && rs_sharewin(b, q, prev))) r += sp.rs_le, rs_stat[12]++;   // 案 HS: 前の反復で惜しかった順位までの手は rs_wl/4 段少なく削る
            if (hq && !four) r += sp.rs_tqr;   // 案 HQ
            if (!four) r += hr_adj;   // 案 HR
            // 案 HZ (16.63): 残りの深さの大きい節点 (深い反復の根に近い所) ほど多く削る。10 秒で伸びない (16.59-16.60) のは、深い反復で 1 段の木の増え方が下がらないため
            // 案 IH (16.70): 子の手数の節点 (この節点と兄弟の子) がすでに rs_cct 回より多く beta を超えた = 相手の応手がすぐ見つかる all 節点らしい。後ろの手を多く削る
            if (sp.rs_cc && !four && c->cutcnt[ply + 1] > sp.rs_cct) r += sp.rs_cc;
            // 案 IO (16.76): 手ごとの値の記憶。子の局面の置換表 (前の反復の読み) が、この手は alpha より rs_cv 点以上悪い (子の下限が十分高い) と言うなら
            // rs_cvr/4 段多く削り、alpha 近く以上 (子の上限か正確な値が −alpha + rs_cv/4 以下) なら rs_cvr/4 段少なく削る。HN の「順位」の代わりに「値」で配り直す
            if (sp.rs_cv && !four && alpha > -SCORE_WIN_MIN && alpha < SCORE_WIN_MIN) {
                TTData ce;
                if (tt_probe(b->hash ^ board_zobrist(me, q), &ce) && ce.depth >= nd - r - sp.rs_cvd * RSU) {
                    int cv = -value_from_tt(ce.value, ply + 1);
                    if (cv > -SCORE_WIN_MIN && cv < SCORE_WIN_MIN) {
                        if (ce.flag != TT_UPPER && cv < alpha - sp.rs_cv) r += sp.rs_cvr, rs_stat[12]++;   // 子の下限 → この手の上限が alpha よりずっと下
                        else if (ce.flag != TT_LOWER && cv > alpha - sp.rs_cv / 4 && (sp.rs_cvm & 1)) r -= sp.rs_cvr;   // この手の下限が alpha 近く以上
                    }
                }
            }
            if (dom) r += sp.rs_domr;
            if (sp.rs_lmrd && !four && depth > sp.rs_lmrdd * RSU) r += (depth - sp.rs_lmrdd * RSU) * sp.rs_lmrd / 100;   // 超えた 1 手ごとに rs_lmrd % 手
            // 案 MK (16.113): rs_mepm ビット 8: MG の細い節点 (nar) では Rapfi 型の削りの式も使う (ME の 3 つの部品を深いところだけで)
            if (sp.rs_rl || (nar && (sp.rs_mepm & 8))) {
                // 案 ME (16.108): Rapfi 型の削りの式 (考え方だけ借り、ここで書き直した)。項ごとの効き目は Rapfi の側で確かめた
                // (Rapfi の削りを G2 の式に替えると wk2 の長い詰み 56 → 30: 四・三を削らない −9、基本の強さ −7、遠い受けの手 −6、根の alpha を上げない節点 −4)
                float rf = 0.69f * rs_lmr_tab[dp < 63 ? dp : 63][searched < 63 ? searched + 1 : 63];   // 基本 (自然対数の積 × 0.69)
                if (is_pv) rf = rf > 1.0f ? rf - 1.0f : 0.0f;                                           // PV は 1 段少なく
                else if (!improving && rf > 1.0f) rf += 1.0f;                                         // 良くなっていない節点は 1 段多く
                if (ttpv) rf -= 0.71f;
                if ((ply & 1) && best >= -c->ralpha) rf += 0.99f;   // 根の相手の手番で、もう根の alpha を下回らせる手が見つかっている
                if (cut && !(!op_threat && ply < MAX_PLY && (q == c->killer[ply][0] || q == c->killer[ply][1]) && a4 < P4_FLEX3)) rf += 1.8f;
                if (op_threat && d4 < P4_BLOCK4) {   // 相手の活三があるのに受けにならない手: 相手・自分の直前の手から遠いほど多く削る
                    if (prev >= 0 && cheb_dist(q, prev) > 4) rf += 2.07f;
                    if (lastown >= 0 && cheb_dist(q, lastown) > 4) rf += 0.93f;
                }
                if (!op_threat && ply >= 2 && c->natt[ply - 2] && (a4 >= P4_FLEX3 || (lastown >= 0 && cheb_dist(q, lastown) <= 4 && a4 >= P4_FLEX2_2X))) rf -= 0.41f;   // 攻めの続き
                int rq = (int)(rf * RSU);
                if (sp.rs_rh) rq -= c->history[me][q] / sp.rs_rh;
                if ((sp.rs_rlm & 1) && searched >= hm_lim && !four) rq += sp.rs_wr;   // HN も残す (ビット 1)
                r = rq;
            }
            if (r < -RSU) r = -RSU;
            if (r < 0) r = 0;   // (今は延長にはしない)
            if (r > nd - RSU) r = nd - RSU > 0 ? nd - RSU : 0;
            // 案 GH: 浅い節点 (残り rs_lf 手未満) では、削る静かな手は葉まで削る (1 手目が切れなかったとき、2 手目以降は静的な評価だけで見て、
            // alpha を超えたものだけ読み直す。今は削りが「1 手は残す」なので、残り 2 手の節点の手はすべて 1 手の読みになる)
            if (sp.rs_lf && depth < sp.rs_lf * RSU && !is_pv && !four && (sp.rs_lfa & 2 || (!three && !defend)) && searched >= 1 &&
                (r > 0 || ((sp.rs_lfa & 1) && depth >= 2 * RSU))) r = nd;   // rs_lfa ビット 2: 三・ふさぐ手も
            // 案 HT (16.58): 浅い節点 (残り rs_htl 手未満) では、順位 (置換表か、いとこ節点の) より後ろの手は葉まで削る (評価だけで見て、alpha を超えたら読み直す)。
            // 「1 手は残す」の決まりで、残り 2 手未満の節点では HN の削りが効かないため。rs_htt = 1 なら三も、0 なら三は今まで通り
            if (sp.rs_htl && depth < sp.rs_htl * RSU && !is_pv && !four && searched >= hm_lim && (sp.rs_htt || !three)) r = nd;
            // 案 EL: 受けの手を削らない扱いは、相手のその点の形が rs_tdef 以上の時だけ (既定 P4_FLEX3 = 今まで通り。Rapfi は受けの手も削る、10.12)
            // 攻めの手 (三・四) と受けの手、相手の活三がある節点の手は削らない (rs_tact: 1 = 全部、2 = 相手の活三の節点だけ)
            // (rs_tact=3: 三・四・受けの手だけ削らない。相手の活三への遠い受けは削る)
            // 案 GA/GB: 三・四の手を削らない扱いを、残りの深さが rs_tactd 手未満の所だけ (GA)、根の反復が rs_tactr 手未満の間だけ (GB) にする。
            // 長い勝ちは三・四も削る深い読みで見つかるが (16.46)、浅い読みでは三・四を削ると弱い。深い所・深い反復では削り、浅い所では削らない
            int tact_on = (sp.rs_tact & 1) && (!sp.rs_tactd || depth < sp.rs_tactd * RSU) && (!sp.rs_tactr || c->root_depth < sp.rs_tactr);
            if (((tact_on && (three || four || d4 >= sp.rs_tdef || (l2 && (sp.rs_l2m & 2)) || (tzon && sp.rs_tzr))) || ((sp.rs_tact == 1 || sp.rs_tact == 2) && op_threat)) && !(tbad && (sp.rs_tredm & 2))) r = 0;
            // 案 RD (16.54): 根 (と根の子、rs_rdefp) では、相手の形が rs_rdef 以上の点をふさぐ手を削らない
            // (崩れた手の 23/37 で Rapfi の手は相手の三・四の点をふさぐ手、G2 の手は 9/37。後ろに並ぶ受けの手が削られて値が低く見える)
            if (sp.rs_rdef && ply <= sp.rs_rdefp && d4 >= sp.rs_rdef) r = 0;
            if (q == sqmv && (sp.rs_sqm & 1)) r = 0;   // 案 MY
            // 案 NA (16.130): 直前の相手の手 prev と同じ線の 4 マス以内で、相手の形 (pat4) が rs_anst 以上の点 = prev への直接の受けは rs_ans/4 段少なく削る。
            // G2 だけの悪手では「相手の応手 X への正しい受け」が 2 手先で削られて読み直されない (16.128)
            if (sp.rs_ans && r > 0 && prev >= 0 && !four && d4 >= sp.rs_anst) {
                int dx = pos_x(q) - pos_x(prev), dy = pos_y(q) - pos_y(prev);
                if (dx < 0) dx = -dx;
                if (dy < 0) dy = -dy;
                if ((dx == 0 || dy == 0 || dx == dy) && (dx > dy ? dx : dy) <= 4) { r -= sp.rs_ans; if (r < 0) r = 0; rs_stat[12]++; }
            }
            // 案 IL (16.73): 延長は読み直しの時だけ。延長する手 (三) の削った読みは延長なしの深さから削り、alpha を超えたときだけ延長した深さで読み直す。
            // 争いに関係しない三 (多くの三) の延長の分を払わずに済む (IB と同じく「値を見てから深さを決める」型)
            if (sp.rs_xe && ext > 0 && !is_pv && !four && r + ext <= nd - RSU) r += ext, rs_stat[12]++;
            // 案 SV (16.138): 文脈ごとの外れの割合で削りを増減する (葉まで削る手 r = nd と、PV・特異延長の確かめの中は除く)
            if (sp.rs_svk && r > 0 && r <= nd - RSU && !is_pv && excl < 0) {
                svx = rs_sv_ctx(cut, op_threat, depth, searched + 1, four ? 0 : three ? 1 : defend ? 2 : 3, r);
                const int sa = sv_adj[c->id][svx];
                if (sa) {
                    r += sa;
                    if (r < 0) r = 0;
                    if (r > nd - RSU) r = nd - RSU;
                }
            }
            if (r > 0) rs_stat[5]++;
#ifdef G2_RDUMP
            if (r > 0 && !is_pv && excl < 0 && (++rd_trc[c->id] & 7) == 0) {
                int sr, dr;
                rd_ranks(list, n, i, &sr, &dr);
                const int mr = sr < dr ? sr : dr, tx = rd_tr_idx(cut, op_threat, ply, depth), cur = searched + 1;
                rd_tr[tx][4]++;
                if (mr < cur) {
                    const int d6 = dp < 63 ? dp : 63;
                    const float dbase = rs_lmr_tab[d6][cur < 63 ? cur : 63] - rs_lmr_tab[d6][mr < 63 ? mr : 63];
                    if (dbase > 0) rd_tr[tx][5]++, rd_tr[tx][6] += dbase * sp.rs_lmr / 200.0;
                }
            }
#endif
        }
        // 子が葉 (評価を返すだけ) になる手は、盤を動かさずに打った後の評価を求める (子を読むのと同じ値・同じノード数)。
        // 削り r は nd が 1 手以上ある時だけ付くので、子が葉になるのは nd <= 0 の時だけ
#ifdef G2_TRACE
        if (tr_on[ply + 1]) TRP("M ply %d d %d i %d searched %d n %d r %d ext %d nd %d mcp %d hm %d f %d t %d df %d sv %d a %d best %d tt %d\n", ply, depth, i, searched, n, r, ext, nd,
                                mcp_lim < (1 << 30) ? mcp_lim : -1, hm_lim < (1 << 30) ? hm_lim : -1, four, three, defend, list[i].value, alpha, best, q == ttmove);
#endif
        int probe = 0, ev = 0;
        if (nd <= 0 && !RS_QL && !sp.no_leaf_probe && !g_eval_params.cont && a4 < P4_BLOCK4 && ply + 1 < MAX_PLY - 2 && b->nmoves + 1 < b->size * b->size) {
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            if (rs_p5_on && !ls.p4cnt[op][P4_FIVE] && !ls.p4cnt[me][P4_FIVE] && ls.p4cnt[op][P4_FLEX4] && !restricted(b, op)) {
                // 速さ (17 章): 子の手番 (相手) に活四の点が残る葉。子は ns_ql で勝ちの値を返すだけなので、同じ値を盤を動かさずに返す
                probe = 1;
                ev = SCORE_WIN - (ply + 1) - 2;
            } else if (!ls.p4cnt[op][P4_FIVE] && !ls.p4cnt[me][P4_FIVE] && !ls.p4cnt[op][P4_FLEX4]) {
                probe = 1;
                ev = evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
                // 案 KA (16.89): 揺れる葉の値の割り引き。打った後に三以上を作れる点が両方合わせて rs_lvt 点以上ある葉は、
                // 次の 1〜2 手で値が大きく動く (根の値が 1 段で ±280 動く元) ので、静的評価を rs_lvk % だけ 0 に寄せる
                if (sp.rs_lvt) {
                    int vc = 0;
                    for (int k = P4_FLEX3; k < P4_FIVE; k++) vc += ls.p4cnt[op][k] + ls.p4cnt[me][k];
                    if (vc >= sp.rs_lvt) {
                        ev = ev * (100 - sp.rs_lvk) / 100;
                        // 案 KC (16.89): 揺れる葉は根の側から見て rs_lvr 点だけ悲観的に見る (読み切れない乱戦を避け、静かに相手の手段を消す手を選ぶ)。
                        // 根の側は偶数の手数で打つ。ev はこの葉の手番 (相手 op) から見た値なので、根の側が打った手 (ply が偶数) なら ev を上げる
                        if (sp.rs_lvr) ev += (ply & 1) ? -sp.rs_lvr : sp.rs_lvr;
                    }
                }
                // 案 XQ (15.64): 葉の値を、熱い点の短い交換の先の値と混ぜる。窓の近くの葉だけ (rs_xqm、二段の評価 = 案 TT)
                if (sp.rs_xq && (!sp.rs_xqm || (ev > -beta - sp.rs_xqm && ev < -alpha + sp.rs_xqm))) {
                    board_move(b, q);
                    int xv = rs_xq_val(b, sp.rs_xq);
                    board_undo(b);
                    ev = (ev * (100 - sp.rs_xqw) + xv * sp.rs_xqw) / 100;
                }
                // 案 ER: 揺れる葉の延長。打った後に三以上を作れる点が両方合わせて rs_vol 点以上ある「揺れる」局面は、
                // 静的評価が当てにならないので、葉で止めずに 1 手読む (rs_volpv = 1 なら PV の上だけ)
                if (sp.rs_vol && (is_pv || !sp.rs_volpv) && 2 * (ply + 1) < sp.ext_limit * c->root_depth) {
                    int vc = 0;
                    for (int k = P4_FLEX3; k < P4_FIVE; k++) vc += ls.p4cnt[op][k] + ls.p4cnt[me][k];
                    if (vc >= sp.rs_vol) probe = 0, nd = RSU;
                }
            }
        }
#ifdef G2_RDUMP
        const long lf_n0 = c->nodes;
        const int lf_k = (a4 == P4_BLOCK4 && d4 < P4_FLEX2) ? 0 : four ? 1 : (three || defend) ? 2 : 3;
        if (lf_k == 0) rs_lfon[c->id]++;
#endif
        if (probe) {
#ifdef G2_RDUMP
            rs_sh[ply + 1 < SH_P ? ply + 1 : SH_P - 1][1]++;
#endif
            if (searched == 0) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
            else {
                v = -leaf_call(c, -alpha - 1, -alpha, ply + 1, ev);
                if (is_pv && v > alpha && v < beta && !c->stop) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
            }
        } else {
            if (nd > 0) tt_prefetch(b->hash ^ board_zobrist(me, q));   // 子は置換表を引く (nd <= 0 なら ns_ql で引かない)。着手の間に読み込む (速さ、17.10)
            if (ply + 1 <= MAX_PLY) c->cbest[ply + 1] = -1;
            int lbr = 0;   // 案 IG: 0 = 読み直しなし、1 = 読み直して落ちた (か読み直し前)、2 = 読み直しても超えた
            board_move(b, q);
            if (searched == 0) {
                v = -rs_pvs(c, -beta, -alpha, nd, ply + 1, is_pv, !cut && !is_pv);
                // 案 IV (16.83): 値が深さとともに落ちている PV の延長。PV 節点の 1 手目 (置換表の手) の値が、前の反復のこの節点の値 (正確な値) より
                // rs_sd 点以上下がったら、その手を rs_sdx/4 段深く読み直す。浅い読みで良く見えた手 (根の悪手) の反駁が出始めた線だけに深さを足し、
                // 反駁の大きさを早く確かめる (IB の「意外な値の手を深く確かめる」を、PV の手の値の落ち込みに広げる)
                if (sp.rs_sd && is_pv && ply <= sp.rs_sdp && q == ttmove && tthit && ttflag == TT_EXACT && e.depth < depth && e.depth >= depth - 2 * RSU &&
                    ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN && v > -SCORE_WIN_MIN && v < ttv - sp.rs_sd && !c->stop &&
                    2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) {
                    rs_stat[12]++;
                    v = -rs_pvs(c, -beta, -alpha, nd + sp.rs_sdx, ply + 1, is_pv, 0);
                }
            } else {
                // 案 HP (16.58): 前の反復で争いのなかった順位より後ろの手 (HN) は、まず rs_pp 段の浅い読みで alpha - rs_pm を超えるかだけ見る。
                // 超えなければ (浅く読んでもはっきり悪いままなら) その値で済ませ、超えたときだけ普段の削った読みをする
                int hp_done = 0;
                if (sp.rs_pp && searched >= hm_lim && !four && !is_pv && nd - r > (sp.rs_pp + 1) * RSU && alpha > -SCORE_WIN_MIN + sp.rs_pm) {
                    int pa = alpha - sp.rs_pm;
                    int pv0 = -rs_pvs(c, -pa - 1, -pa, sp.rs_pp * RSU, ply + 1, 0, 1);
                    if (!c->stop && pv0 <= pa) v = pv0, hp_done = 1;
                }
                // 案 HW (16.59): 順位より後ろの三・受けの手は rs_wy/4 段多く削って、alpha − rs_wym の窓で読む。
                // その窓を超えたら (惜しい値なら) 普段の削りで読み直す。深く削っても、効く三・受けは読み直しで拾う
                if (!hp_done && sp.rs_wy && searched >= hm_lim && !four && (three || defend) && !is_pv && nd - r - sp.rs_wy >= RSU && alpha > -SCORE_WIN_MIN + sp.rs_wym) {
                    int wa = alpha - sp.rs_wym;
                    int wv = -rs_pvs(c, -wa - 1, -wa, nd - r - sp.rs_wy, ply + 1, 0, 1);
                    if (!c->stop && wv <= wa) v = wv, hp_done = 1;
                }
                if (!hp_done) {
                    if (ply + 1 < MAX_PLY) c->pred[ply + 1] = r;   // 案 JC
#ifdef G2_RDUMP
                    if (r > 0) SH(8);
#endif
                    v = -rs_pvs(c, -alpha - 1, -alpha, nd - r, ply + 1, 0, 1);
                    if (ply + 1 < MAX_PLY) c->pred[ply + 1] = 0;
                }
                // 案 IK (16.72): 大きく削った手 (r が rs_kc/4 段以上) が alpha を超えたら、いきなり元の深さで読み直さず、先に削りを半分にして読む。
                // そこで落ちればそれで終わり (IB の「浅く読み直す」を段階に広げたもの)
                // 案 IN (16.75): IB の裏。大きく削った手 (r が rs_nrr/4 段以上) の読みが alpha をわずかに下回った (alpha − rs_nr 点以内) なら、
                // 惜しい手とみて削りを 1 段減らして読み直す。超えたら下の普段の読み直しへ進む (読む深さを、浅い読みの値で手ごとに配り直す)
                if (sp.rs_nr && v <= alpha && v > alpha - sp.rs_nr && r >= sp.rs_nrr && !c->stop && alpha < SCORE_WIN_MIN && alpha > -SCORE_WIN_MIN) {
                    rs_stat[12]++;
                    r -= RSU;
                    v = -rs_pvs(c, -alpha - 1, -alpha, nd - r, ply + 1, 0, 1);
                }
                // 案 MB (16.103): ふさぐ手の惜しい読みの読み直し。相手の三・四の点 (形が rs_bkt 以上) をふさぐ手の削った読みが、alpha をわずかに下回った
                // (alpha − rs_bk 点以内) なら、受けが効いているのに削りで見えていないとみて読み直す (15.43: 深い読みの良い手が浅い読みで最初に浅くなった所の
                // 半分は、削られ読み直されなかったふさぐ手)。IN (16.75) は全部の手で削りを 1 段減らしただけ。ここはふさぐ手だけ・相手の脅威のある節点だけで、元の深さまで読む
                if (sp.rs_bk && v <= alpha && v > alpha - sp.rs_bk && r > 0 && d4 >= sp.rs_bkt && !four && !c->stop && alpha < SCORE_WIN_MIN && alpha > -SCORE_WIN_MIN) {
                    const int16_t *co = b->p4cnt[op];
                    int nthr = sp.rs_bkn ? co[P4_FLEX3] + co[P4_FLEX3_PLUS] + co[P4_FLEX3_2X] + co[P4_BLOCK4] + co[P4_BLOCK4_PLUS] + co[P4_BLOCK4_FLEX3] : 0;
                    if (nthr >= sp.rs_bkn) {
                        rs_stat[12]++;
                        r = (sp.rs_bkm & 1) ? 0 : r - RSU;
                        v = -rs_pvs(c, -alpha - 1, -alpha, nd - r, ply + 1, 0, 1);
                    }
                }
                if (sp.rs_kc && v > alpha && r >= sp.rs_kc && !c->stop) {
                    int rh = (r / 2) / RSU * RSU;
                    if (rh > 0) v = -rs_pvs(c, -alpha - 1, -alpha, nd - rh, ply + 1, 0, 1), rs_stat[12]++;
                }
                // 案 IQ (16.78): IB の「わずかに上なら 1 段浅く読み直す」は、削りが 1 段 (r = RSU) の手では読み直しが削った読みと同じ深さになるので行われない。
                // その場合は読み直しをせず、削った読みの値をそのまま使う (非 PV、alpha を最善 + rs_xsm 未満しか上回らないとき)
                int xa_skip = sp.rs_xa && !is_pv && r == RSU && v > alpha && best > -SCORE_WIN_MIN && v < best + sp.rs_xsm && v < SCORE_WIN_MIN;
                if (xa_skip) rs_stat[12]++;
                if (v > alpha && r > 0 && !c->stop && !xa_skip) {
                    rs_stat[6]++;
#ifdef G2_RDUMP
                    SH(9);
#endif
                    lbr = 1;
                    // 案 IB (16.65): 読み直しの深さを、削った読みの値で 1 段上下させる。最善より大きく上なら本物らしいので 1 段深く、
                    // わずかに上なだけなら 1 段浅く (読み直しの多くは浅く確かめれば済む)。浅く読み直して alpha を超えなければ終わり
                    int nd2 = nd;
                    if (sp.rs_xd && v < SCORE_WIN_MIN && best > -SCORE_WIN_MIN) {
                        // 案 IS (16.80): rs_xdr = 1 なら「深く」の基準を最善でなく alpha にする (最善は 1 手目の低い上限であることが多く、今はほぼいつも深くなる)
                        if (v > (sp.rs_xdr ? alpha : best) + sp.rs_xdm && (sp.rs_xd & 1)) {
                            nd2 += RSU;
                            // 案 JB (16.86): とても意外に良かった手 (最善 + rs_xd2 より上) は 2 段深く確かめる (延長の上限の内側だけ)
                            if (sp.rs_xd2 && v > best + sp.rs_xd2 && 2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth) nd2 += RSU, rs_stat[12]++;
                        }
                        else if (v < best + sp.rs_xsm && (sp.rs_xd & 2) && nd - RSU > nd - r) nd2 -= RSU;
                    }
                    if (TR_ON1) TRP("R ply %d v1 %d nd2 %d\n", ply, v, nd2);
                    v = -rs_pvs(c, -alpha - 1, -alpha, nd2, ply + 1, 0, !cut);
                    rs_stat[13] += v > alpha, rs_stat[14] += nd2 > nd, rs_stat[15] += nd2 < nd;
                    if (nd2 > nd && v <= alpha && !c->stop) { }   // 深く読んで落ちたらそれで確定
                    if (!c->stop) lbr = v > alpha ? 2 : 1;
                }
                // 案 IR (16.79): IB の効き目はほぼ「削った手が alpha を超えたら 1 段深く読み直す」側だった (読み直し 1618 回のうち深く 1127 回・浅く 8 回、
                // 16 局面)。「意外に良かった手は深く確かめる」を削っていない手にも広げる。2 手目以降の削っていない手が alpha を最善 + rs_xdm 以上超えたら、
                // ビット 1: 非 PV では 1 段深く null window で確かめ直す、ビット 2: PV では全幅の読み直しを 1 段深くする
                int xu_ext = sp.rs_xu && r == 0 && v > alpha && v < SCORE_WIN_MIN && best > -SCORE_WIN_MIN && v > best + sp.rs_xdm && !c->stop &&
                             2 * (ply + depth / RSU) < sp.ext_limit * c->root_depth;
                if (xu_ext && !is_pv && (sp.rs_xu & 1)) { rs_stat[12]++; v = -rs_pvs(c, -alpha - 1, -alpha, nd + RSU, ply + 1, 0, !cut); }
                if (is_pv && v > alpha && v < beta && !c->stop) {
#ifdef G2_RDUMP
                    SH(10);
#endif
                    v = -rs_pvs(c, -beta, -alpha, nd + (xu_ext && (sp.rs_xu & 2) ? RSU : 0), ply + 1, 1, 0);
                }
                // 案 SV (16.138): 削った読みが alpha を超えず読み直しもなかった手を、rs_svk 手に 1 手 (残り 6 手より深い節点は 1 手ごとに割合を半分) 元の深さで確かめる。
                // 確かめで alpha を超えたら外れとして数え、その値を使う (非 PV なのでこの節点の beta 切りになる)
                if (svx >= 0 && r > 0 && !lbr && !hp_done && v <= alpha && !c->stop) {
                    const int sxd = dp > 6 ? (dp - 6 < 16 ? dp - 6 : 16) : 0;
                    if ((++sv_cnt[c->id] % ((unsigned)sp.rs_svk << sxd)) == 0) {
                        const long sn0 = c->nodes;
                        const int v2 = -rs_pvs(c, -alpha - 1, -alpha, nd, ply + 1, 0, !cut);
                        g_sv_nodes += c->nodes - sn0;
                        if (!c->stop) {
                            rs_sv_add(c->id, svx, v2 > alpha);
                            g_sv_ver++, g_sv_miss += v2 > alpha;
                            if (v2 > alpha) v = v2;
                        }
                    }
                }
#ifdef G2_RDUMP
                if (!is_pv && r > 0 && !lbr && !hp_done && v <= alpha && !c->stop && excl < 0) {
                    if (rd_svon < 0) rd_svon = getenv("G2_SV") ? atoi(getenv("G2_SV")) : 0;
                    const int sx = rd_sv_idx(cut, op_threat, ply, depth, searched + 1, four ? 0 : three ? 1 : defend ? 2 : 3, r);
                    rd_sv[sx][0]++;
                    // 元の深さで確かめる (値は使わない)。深い節点の確かめは高いので、残り 6 手を超えると 1 手ごとに割合を半分にし (集計では数で重みを戻す)、
                    // 1 回の確かめは 300 万ノードまで (超えたら数えない。ノードの上限で止まった印は戻す)
                    const int sxd = dp > 6 ? (dp - 6 < 16 ? dp - 6 : 16) : 0;
                    if (rd_svon > 0 && (++rd_svc[c->id] % ((unsigned)rd_svon << sxd)) == 0) {
                        const long n0 = c->nodes, mx = c->max_nodes;
                        const int st0 = c->stop;
                        c->max_nodes = n0 + 3000000;
                        const int v2 = -rs_pvs(c, -alpha - 1, -alpha, nd, ply + 1, 0, !cut);
                        if (!c->stop) { rd_sv[sx][1] += (double)(1 << sxd), rd_sv[sx][3]++; if (v2 > alpha) rd_sv[sx][2] += (double)(1 << sxd); }
                        if (!c->stop && c->id == 0 && (v2 > alpha || (++rd_nmc & 15) == 0)) {   // 16.139: 外れはすべて、外れでないものは 16 に 1 つを記録
                            if (rd_rvn == rd_rvcap) {
                                rd_rvcap = rd_rvcap ? 2 * rd_rvcap : 65536;
                                rd_rv = realloc(rd_rv, sizeof(RdRec) * (size_t)rd_rvcap);
                                if (!rd_rv) abort();
                            }
                            RdRec *e = &rd_rv[rd_rvn];
                            const int miss = v2 > alpha;
                            int sr, dr, stp = INT_MIN, vtp = INT_MIN, htp = INT_MIN, srr = 1;
                            rd_ranks(list, n, i, &sr, &dr);
                            for (int k = 0; k < n; k++) {
                                const int sk = list[k].score, vk = list[k].value;
                                if (vk > vtp) vtp = vk;
                                if (k > i && vk > list[i].value) srr++;
                                if (sk >= (1 << 26)) continue;
                                if (sk > stp) stp = sk;
                                if (sk - 16 * vk > htp) htp = sk - 16 * vk;
                            }
                            e->w = (float)(1 << sxd) * (miss ? 1 : 16);
                            e->miss = (int8_t)miss, e->out = -1, e->cut = (int8_t)(cut != 0), e->ot = (int8_t)(op_threat != 0), e->side = (int8_t)(ply & 1);
                            e->mc = (int8_t)(four ? 0 : three ? 1 : defend ? 2 : 3);
                            e->dp = (int16_t)dp, e->r = (int16_t)r, e->rank = (int16_t)(searched + 1), e->sr = (int16_t)sr, e->dr = (int16_t)dr, e->srr = (int16_t)srr;
                            e->nrem = (int16_t)(n - i), e->n = (int16_t)n, e->svx = (int16_t)sx;
                            e->gap = stp - list[i].score, e->gaps = vtp - list[i].value, e->gaph = htp - (list[i].score - 16 * list[i].value);
                            e->ncm = (sp.rs_hist && prev >= 0) ? rd_ncm[prev][q] : 0, e->nh = rd_nh[me][q], e->nbar10 = (int)(10 * rd_nb0);
                            if (ply < MAX_PLY + 4 && rd_pqn[ply] < 16) rd_pq[ply][rd_pqn[ply]++] = rd_rvn;
                            rd_rvn++;
                        }
                        rd_svn += c->nodes - n0;
                        c->nodes = n0, c->max_nodes = mx, c->stop = st0;
                    }
                }
#endif
            }
            board_undo(b);
            // 案 IG (16.69): 削った読みが alpha を超えた手 (削りの見込み違い) の履歴を、読み直しの結果で動かす。
            // 読み直しても超えた (削るべきでなかった) 手は上げ、読み直したら落ちた手は下げる (rs_lbm ビット 1・2、ビット 4 で BA/BD の表も)。
            // 次からその手 (と同じ形・位置関係の手) の削りが履歴 (rs_rh) で変わり、読み直しのやり直しが減る
            if (sp.rs_lb && lbr && !c->stop && !four) {
                int lbb = (dp * dp * 32 + 16) * sp.rs_lb / 100;
                if (lbb > 4000) lbb = 4000;
                if (lbr == 2 && (sp.rs_lbm & 1)) {
                    rs_hist_add(&c->history[me][q], lbb);
                    if ((sp.rs_lbm & 4) && sp.rs_rcm && prev >= 0) rs_cmh_add(&RS_RCM(q), lbb);
                    if ((sp.rs_lbm & 4) && sp.rs_rfu && lastown0 >= 0) rs_cmh_add(&RS_RFU(q), lbb);
                } else if (lbr == 1 && (sp.rs_lbm & 2)) {
                    rs_hist_add(&c->history[me][q], -lbb);
                    if ((sp.rs_lbm & 4) && sp.rs_rcm && prev >= 0) rs_cmh_add(&RS_RCM(q), -lbb);
                    if ((sp.rs_lbm & 4) && sp.rs_rfu && lastown0 >= 0) rs_cmh_add(&RS_RFU(q), -lbb);
                }
            }
        }
#ifdef G2_RDUMP
        { double *lf = rs_lf[!is_pv][lf_k]; long dn = c->nodes - lf_n0;
          lf[0]++, lf[1] += dn; if (v > alpha) lf[2]++; if (probe) lf[3]++;
          if (lf_k == 0 && --rs_lfon[c->id] == 0) rs_lfo += dn;
          if (searched == 0) re_q1 = q; else if (searched == 1) re_q2 = q;
          if (searched >= 1 && dn > re_bd) re_bd = dn, re_bq = q; }
#endif
        if (c->stop) return 0;
#ifdef G2_TRACE
        if (tr_on[ply + 1]) TRP("V ply %d v %d a %d best %d\n", ply, v, alpha, best), tr_vis = 1;
#endif
        searched++;
        if (sp.rs_sq && v <= alpha && ply + 1 <= MAX_PLY && c->rll[ply + 1] >= 2) {   // 案 MY: 反駁された兄弟の手の読み筋を覚える (最新のもの)
            int nl = c->rll[ply + 1] > 8 ? 8 : c->rll[ply + 1];
            for (int k = 0; k < nl; k++) c->sq[ply][k] = c->rl[ply + 1][k];
            c->sqn[ply] = (uint8_t)nl;
        }
        if ((sp.rs_ia || sp.rs_le) && searched == 1 && v <= alpha && ply + 1 <= MAX_PLY) refu = c->cbest[ply + 1];   // 案 IA: 1 手目の反駁
        if (sp.rs_lp && searched == 1 && v <= alpha && ply + 1 <= MAX_PLY) {   // 案 LP: 1 手目の反駁の読み筋
            nzl = c->rll[ply + 1] < sp.rs_lpn ? c->rll[ply + 1] : sp.rs_lpn;
            for (int k = 0; k < nzl; k++) zl[k] = c->rl[ply + 1][k];
        }
        if (sp.rs_wm && v > alpha0 - sp.rs_wm) hm_cw = searched;   // 案 HM: 惜しかった手の最後の順位
#ifdef G2_RDUMP
        rs_eb[eb_t][eb_d][2]++;
        SH(5), KM(6);
        ekc[probe ? 8 : sh_ek[ply + 1 < MAX_PLY + 4 ? ply + 1 : MAX_PLY + 3]]++;
        if (op_threat) SH(20);
        if (eb_t == 2) { rs_hn[eb_d][3]++; rs_hn[eb_d][4] += searched > hm_lim; }
        rs_eb[eb_t][eb_d][3] += (double)(depth - (searched == 1 ? nd : nd - r)) / RSU;
        int rd_cat = four ? 0 : three ? 1 : defend ? 2 : 3;
        if (searched == 1) rd_fc = rd_cat;
#endif
        if (v > best) {
            best = v;
            if ((sp.rs_lp || sp.rs_sq) && ply <= MAX_PLY) {   // 案 LP: PV でない節点も最善の読み筋を残す
                int n1 = ply + 1 <= MAX_PLY ? c->rll[ply + 1] : 0;
                if (n1 > 7) n1 = 7;
                c->rl[ply][0] = (int16_t)q;
                for (int k = 0; k < n1; k++) c->rl[ply][k + 1] = c->rl[ply + 1][k];
                c->rll[ply] = (uint8_t)(n1 + 1);
            }
            if (v > alpha) {
                bestmove = q;
                if (is_pv) {
                    c->pv[ply][0] = q;
                    memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
                    c->pvlen[ply] = c->pvlen[ply + 1] + 1;
                }
                if (v >= beta) {
                    if (c->cutcnt[ply] < 1000) c->cutcnt[ply]++;   // 案 IH
#ifdef G2_RDUMP
                    rs_eb[eb_t][eb_d][4]++; rs_eb[eb_t][eb_d][5] += searched == 1;
                    if (!is_pv && depth >= 2 * RSU && i >= 3 && excl < 0) {
                        int sr, dr;
                        rd_ranks(list, n, i, &sr, &dr);
                        double *t = rd_tr[rd_tr_idx(cut, op_threat, ply, depth)];
                        t[0]++, t[1] += sr <= 3, t[2] += dr <= 3, t[3] += sr <= 3 || dr <= 3;
                    }
                    if (depth >= 2 * RSU && depth < 4 * RSU && ttmove < 0) { extern long rd_cat2[4][4]; rd_cat2[rd_fc][rd_cat] += searched > 1; }
                    if (depth >= 2 * RSU) { extern long rd_cut[6][4]; long *k = rd_cut[(ttmove >= 0) * 3 + (depth >= 8 * RSU ? 2 : depth >= 4 * RSU)]; k[0]++; k[1] += searched == 1; k[2] += searched <= 3; k[3] += searched; }
#endif
                    break;
                }
                alpha = v;
                // S6: alpha が上がったら残りの手は少し浅く
                if (sp.rs_aimp && depth > 2 * RSU && depth < 12 * RSU && v > -SCORE_WIN_MIN && v < SCORE_WIN_MIN) depth -= sp.rs_aimp, dp = depth / RSU;
            }
        }
        if (!four && nq < MAX_MOVES) quiet_tried[nq++] = q;
        if (gj_d >= 0 && gj_n < 16) gj_pos[gj_n] = q, gj_dir[gj_n] = gj_d, gj_kind[gj_n++] = a4;   // 案 GJ: 読んで切れなかった脅威
    }
#ifdef G2_TRACE
    if (TR_HERE && ply < tr_len && !tr_vis) TRP("U ply %d d %d best %d bm %d,%d searched %d n %d\n", ply, depth, best, bestmove >= 0 ? pos_x(bestmove) : -1, bestmove >= 0 ? pos_y(bestmove) : -1, searched, n);
    if (TR_HERE) TRP("Z ply %d best %d bm %d,%d\n", ply, best, bestmove >= 0 ? pos_x(bestmove) : -1, bestmove >= 0 ? pos_y(bestmove) : -1);
#endif
    if (tf) rs_tf_end();   // 案 TF: 置換表の手で切れた (生成しなかった)
#ifdef G2_RDUMP
    if (ply < MAX_PLY + 4) {   // 16.139: この節点で確かめた手の記録に、節点の終わり方を書く (1 = alpha 以下で終わった = 効く外れ)
        for (int k = 0; k < rd_pqn[ply]; k++) rd_rv[rd_pq[ply][k]].out = (int8_t)(best <= alpha0 ? 1 : 0);
        rd_pqn[ply] = 0;
    }
    if (c->id == 0 && !is_pv && excl < 0 && depth >= 2 * RSU && searched >= 1 && n > 0 && !c->stop && (++rd_cec & 3) == 0) {
        double *t = rd_ce[rd_ce_idx(depth, ttmove >= 0, rd_nb0, ply, c->root_depth, cut)];
        t[10]++;
        if (best >= beta && bestmove >= 0) {
            int ic = -1;
            for (int k = 0; k < n; k++) if (list[k].pos == bestmove) { ic = k; break; }
            t[0]++, t[1] += searched == 1, t[2] += searched;
            if (searched >= 4 && ic >= 0) {
                int sr, dr;
                rd_ranks(list, n, ic, &sr, &dr);
                t[3]++, t[4] += sr <= 3, t[5] += dr <= 3, t[11] += sr <= 3 || dr <= 3;
            }
            if (rd_j2 >= 0 && ic >= rd_j2) {
                int fp = 1;
                for (int k = rd_j2; k < n; k++) if (k != ic && list[k].value > list[ic].value) fp++;
                t[6]++, t[7] += fp <= 2, t[8] += ic - rd_j2 + 1 <= 2;
            }
        } else if (best <= alpha0) t[9]++;
    }
#endif
    if (searched == 0) {
        // 読める手がない (全部禁じ手か、受けがない)
        best = excl >= 0 ? alpha : op_threat ? -(SCORE_WIN - ply - 3) : sev;
    } else if (bestmove >= 0 && best >= beta) {
        // 履歴: 切った手を上げ、その前に読んで切れなかった手を下げる
        int bonus = dp * dp * 32 + 16;
        if (bonus > 4000) bonus = 4000;
        rs_hist_add(&c->history[me][bestmove], bonus);
        if (sp.rs_hist && prev >= 0) rs_cmh_add(&rs_cmh[RS_SHC][prev][bestmove], bonus);
        if (sp.rs_fu && lastown >= 0) rs_cmh_add(&rs_fuh[c->id][lastown][bestmove], bonus);
        if (sp.rs_rcm && prev >= 0) rs_cmh_add(&RS_RCM(bestmove), bonus);
        if (sp.ph) {
            // 形の履歴 (案 BE1): 切った手の 4 方向の形の組 (自分・相手) を上げ、その前に読んで切れなかった静かな手の形を下げる。並べ方は gen_moves が sp.ph で足す
            ph_add(&c->ph[me][0][ph_class[board_pidx(b, me, bestmove)]], bonus);
            ph_add(&c->ph[me][1][ph_class[board_pidx(b, op, bestmove)]], bonus);
            for (int k = 0; k < nq; k++)
                if (quiet_tried[k] != bestmove) {
                    ph_add(&c->ph[me][0][ph_class[board_pidx(b, me, quiet_tried[k])]], -bonus);
                    ph_add(&c->ph[me][1][ph_class[board_pidx(b, op, quiet_tried[k])]], -bonus);
                }
        }
        if (sp.rs_rfu && lastown0 >= 0) rs_cmh_add(&RS_RFU(bestmove), bonus);
        if (sp.rs_rf3 && m3 >= 0) rs_cmh_add(&RS_RF3(bestmove), bonus);
        if (sp.rs_rf4 && m4 >= 0) rs_cmh_add(&RS_RF4(bestmove), bonus);
        for (int k = 0; k < nq; k++)
            if (quiet_tried[k] != bestmove) {
                rs_hist_add(&c->history[me][quiet_tried[k]], -bonus);
                if (sp.rs_hist && prev >= 0) rs_cmh_add(&rs_cmh[RS_SHC][prev][quiet_tried[k]], -bonus);
                if (sp.rs_fu && lastown >= 0) rs_cmh_add(&rs_fuh[c->id][lastown][quiet_tried[k]], -bonus);
                if (sp.rs_rcm && prev >= 0) rs_cmh_add(&RS_RCM(quiet_tried[k]), -bonus);
                if (sp.rs_rfu && lastown0 >= 0) rs_cmh_add(&RS_RFU(quiet_tried[k]), -bonus);
                if (sp.rs_rf3 && m3 >= 0) rs_cmh_add(&RS_RF3(quiet_tried[k]), -bonus);
                if (sp.rs_rf4 && m4 >= 0) rs_cmh_add(&RS_RF4(quiet_tried[k]), -bonus);
            }
#ifdef G2_RDUMP
        if (c->id == 0) {   // 16.139: 履歴を更新した回数 (主の履歴と応手の履歴。上と同じ手に同じだけ)
            const int pv_ = sp.rs_hist ? prev : -1;
            rd_ncnt_add(me, pv_, bestmove);
            for (int k = 0; k < nq; k++)
                if (quiet_tried[k] != bestmove) rd_ncnt_add(me, pv_, quiet_tried[k]);
        }
#endif
        if (sp.rs_lz && prev >= 0 && rs_offtab[NCELL + bestmove - prev] < 81 && (sp.rs_lzq == 0 || b->pat4[me][bestmove] < P4_FLEX3)) {
            RsLz *e = &rs_lz[c->id][lzkey & ((1 << RS_LZ_BITS) - 1)];
            e->chk = (uint32_t)(lzkey >> 32), e->d = (int16_t)(bestmove - prev);
        }
        if (sp.rs_rkill && ply < MAX_PLY && prev >= 0 && b->pat4[me][bestmove] < P4_FLEX3)
            c->rk[ply] = rs_offtab[NCELL + bestmove - prev] < 81 ? bestmove - prev : 0;
        if (ply < MAX_PLY && b->pat4[me][bestmove] < P4_FLEX3 && c->killer[ply][0] != bestmove) {
            c->killer[ply][1] = c->killer[ply][0];
            c->killer[ply][0] = bestmove;
        }
    }
#ifdef G2_RDUMP
    if (excl < 0) { extern long rd_mv[4][2]; int g = depth < RSU ? 0 : depth < 2 * RSU ? 1 : depth < 3 * RSU ? 2 : 3; rd_mv[g][0]++; rd_mv[g][1] += searched; }
    if (depth >= 2 * RSU && searched > 0 && best < beta && excl < 0) { extern long rd_low[6]; rd_low[(ttmove >= 0) * 3 + (depth >= 8 * RSU ? 2 : depth >= 4 * RSU)]++; }
#endif
#ifdef G2_RDUMP
    if (excl < 0 && !is_pv && depth >= 2 * RSU && searched >= 1 && !c->stop) {   // 覚えるのは 3 手以上読んだ all 節点、比べるのは後の反復で決着した節点すべて
        if (!re_key) re_key = calloc(RE_TB, sizeof(uint64_t)), re_mv = calloc(RE_TB, sizeof(int16_t)), re_rd = calloc(RE_TB, sizeof(int8_t));
        const uint64_t rh = (b->hash ^ (b->hash >> 31)) & (RE_TB - 1);
        if (best > alpha0) {
            if (re_key[rh] == b->hash && re_rd[rh] < c->root_depth && bestmove >= 0) {
                const int em = re_mv[rh];
                rd_re[0]++;
                if (bestmove == re_q1) rd_re[1]++;
                else { rd_re[2]++; rd_re[3] += bestmove == em; rd_re[4] += bestmove == re_q2; rd_re[5] += em == re_q2; rd_re[6] += em == re_q1; }
            }
        } else if (re_bq >= 0 && searched >= 3) re_key[rh] = b->hash, re_mv[rh] = (int16_t)re_bq, re_rd[rh] = (int8_t)(c->root_depth < 127 ? c->root_depth : 127), rd_re[7]++;
    }
    if (searched > 0 && excl < 0) {
        if (best >= beta) SH(6), KM(4), rs_sh[sh_p][13] += searched == 1, rs_sh[sh_p][14] += searched;
        else if (best <= alpha0) SH(7), KM(5), rs_sh[sh_p][21] += op_threat;
        if (best >= beta || best <= alpha0) for (int k = 0; k < 9; k++) rs_ek[op_threat][best >= beta][k] += ekc[k];
        if (ply < MAX_PLY + 4) sh_ek[ply] = best >= beta ? 5 : best <= alpha0 ? 6 : 7;
    }
#endif
    if (etc_done) {   // 案 NF: 数えるだけのとき
        rs_etcs[6] += c->nodes - etc_c0;
        if (etc_hit) rs_etcs[2] += c->nodes - etc_n0, rs_etcs[3] += best >= beta;
    }
    int flag = best >= beta ? TT_LOWER : (best > alpha0 ? TT_EXACT : TT_UPPER);
    int hr_st = sp.rs_sv && tthit && e.depth < depth && e.depth >= depth - sp.rs_wd && ttflag == flag && ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN &&
                best > -SCORE_WIN_MIN && best < SCORE_WIN_MIN && (best - ttv < sp.rs_sv && ttv - best < sp.rs_sv);
    if (sp.rs_ht && excl < 0 && flag == TT_UPPER && !is_pv && searched > 0 && ply >= 2 && ply < MAX_PLY) c->sib_gp[ply] = c->vid[ply - 2], c->sib_cw[ply] = hm_cw;
    if (ply <= MAX_PLY) c->cbest[ply] = bestmove;   // 案 IA
    if (excl < 0) tt_store_w(b->hash, best, bestmove, depth - rs_pilot_pen, flag, ply, rs_pilot_pen ? 0 : (sp.rs_wm && flag == TT_UPPER && searched > 0 ? (hm_cw + 1 > 255 ? 255 : hm_cw + 1) : 0) | hr_st << 8 | (sp.rs_fx && tthit && e.depth < depth && ((ttmove >= 0 && bestmove >= 0 && bestmove != ttmove) ||
        ((sp.rs_fxm & 2) && ((ttflag == TT_LOWER && flag == TT_UPPER) || (ttflag == TT_UPPER && flag == TT_LOWER))))) << 9);   // 案 LX: rs_fxm ビット 2 = 上限と下限が入れ替わった節点も
    return best;
}
