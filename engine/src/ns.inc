// 新しい探索 (ns = 1 で使う。既定は無効)。search.c から #include する (静的な関数・置換表・Ctx を共有するため)。
//
// 考え方 (THINKING_LOG 10.13): 学習した表を外した Rapfi を部品ごとに外して測ると、強さのほとんどは
// 「全部の手 (三・四を含む) に掛ける手ごとの深さの削り」と「全部の手に掛ける手の数の枝刈り」から来ていた。
// G2 の pvs は三を作る手を延長し、戦術的な手は削らないので、三・四の応酬の木が太い。ここでは
//   - 深さを端数 (1 手 = NSU 単位) で持ち、手の種類ごとに消費を変える (三・四の延長はしない。必要なら端数で)
//   - 手ごとの削り: 深さと何手目かの対数の積を基本に、四・三・PV・評価の改善・history で増減する
//   - 手の数の枝刈り: 非 PV では戦術的な手も含めて、深さで決まる手数を超えたら読まない
//   - futility: 浅い非 PV の節点で、評価が beta より十分高ければ読まずに返す
//   - 葉の VCF: 葉で手番側に四の材料があれば、短い予算の VCF で勝ちを見つける
// とする。定数は他のエンジンから写さず、G2 の対戦で決める。
//
// 置換表の深さは NSU 単位で書く (ns の探索の中だけで使う。旧 pvs と混ぜない)。

#define NSU 4   // 1 手の深さの単位

static uint8_t ns_lmr[64][64];   // [残り深さ (手)][何手目] の基本の削り (NSU 単位)
static int ns_lmr_k = -1;
static void ns_lmr_init(void) {
    for (int d = 0; d < 64; d++)
        for (int m = 0; m < 64; m++) {
            double r = (d && m) ? ln_(d + 1) * ln_(m + 1) * sp.ns_lk / 100.0 : 0;
            ns_lmr[d][m] = (uint8_t)(r + 0.5 > 120 ? 120 : r + 0.5);
        }
    ns_lmr_k = sp.ns_lk;
}

long ns_stat[8];
long ns_vstat[2][4][2];   // 葉の VCF: [四三の点あり][四の点の数 (3 以上は 3)][0 = 呼んだ、1 = 勝ち]
long ord_stat[6];   // 並べ方の質 (深さ 2 以上の非 PV): 0 = cut した節点、1 = 1 手目で cut、2 = 3 手目までで cut、3 = cut した手の順位の和、4 = cut しなかった節点   // 0 = 葉の VCF の呼び出し、1 = その勝ち、2 = futility、3 = 手の数の枝刈り、4 = 削った手、5 = 読み直し

// 四の静止探索 (案 AG): 探索と同じ盤の上で、手番側の四 (と相手の四への止め) だけを読む。fvcf_solve (別の重ね盤) より呼び出しが安い。
// 値は「評価で止まる (stand pat)」か「四を打って相手が止めた後の局面」の良い方。勝ちが見つかれば詰みの点
long qs_stat[4];   // 0 = 葉で呼んだ、1 = 節点、2 = 勝ち (葉の値が詰み)
static int ns_qs(Ctx *c, int alpha, int beta, int ply, int qd) {
    Board *b = c->b;
    int me = board_side(b), op = opp_color(me);
    c->nodes++;
    qs_stat[1]++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;
    if (b->p4cnt[me][P4_FIVE]) return SCORE_WIN - ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= MAX_PLY - 2) return evaluate(b);
    if (alpha < -(SCORE_WIN - ply)) alpha = -(SCORE_WIN - ply);
    if (beta > SCORE_WIN - ply) beta = SCORE_WIN - ply;
    if (alpha >= beta) return alpha;
    int opfive = b->p4cnt[op][P4_FIVE];
    if (opfive) {
        if (opfive >= 2) return -(SCORE_WIN - ply - 1);
        int q = find_unique_cell(b, op, P4_FIVE);
        if (!legal(b, me, q)) return -(SCORE_WIN - ply - 1);
        board_move(b, q);
        int v = -ns_qs(c, -beta, -alpha, ply + 1, qd);
        board_undo(b);
        return v;
    }
    if (has_flex4(b, me)) return SCORE_WIN - ply - 2;
    int stand = evaluate(b);
    if (stand >= beta || qd <= 0) return stand;
    const int16_t *m4 = b->p4cnt[me];
    if (m4[P4_BLOCK4] + m4[P4_BLOCK4_PLUS] + m4[P4_BLOCK4_FLEX3] == 0) return stand;
    if (alpha < stand) alpha = stand;
    int best = stand, x0, x1, y0, y1;
    board_area(b, 2, &x0, &x1, &y0, &y1);
    // 四三を先に、次にただの四
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0 && !m4[P4_BLOCK4_FLEX3]) continue;
        for (int y = y0; y <= y1; y++) {
            const int q0 = to_pos(0, y);
            for (uint32_t row = board_cand_row(b, y); row; row &= row - 1) {
                const int q = q0 + __builtin_ctz(row);
                int a = b->pat4[me][q];
                if (pass == 0 ? a != P4_BLOCK4_FLEX3 : (a != P4_BLOCK4 && a != P4_BLOCK4_PLUS)) continue;
                if (restricted(b, me) && board_is_forbidden(b, q)) continue;
                board_move(b, q);
                int v = -ns_qs(c, -beta, -alpha, ply + 1, qd - 1);
                board_undo(b);
                if (c->stop) return 0;
                if (v > best) {
                    best = v;
                    if (v > alpha) {
                        alpha = v;
                        if (v >= beta) return best;
                    }
                }
            }
        }
    }
    return best;
}

// 案 AH (THINKING_LOG 11.10): 近くの四だけの静止探索。表なし Rapfi の葉は「評価で止まる」か「手番側の四」だけを読み、
// その四を直前の自分の手の近く (5x5 と、その手を通る 4 本の線の ±4) に限る。最初の qlfull 手 (自分の手の数) は四三でないただの四も読み、
// それより先は四三か、直前の自分の手も四だったときだけ続ける。G2 の ns_qs (盤全体の四) より呼び出しが軽い
long ql_stat[4];   // 0 = 呼んだ、1 = 節点、2 = 勝ち
static int rs_ql_corr(const Ctx *c, const Board *b);   // rs.inc (案 CF)
static int ns_ql(Ctx *c, int alpha, int beta, int ply, int qd, int own, int chain) {
    Board *b = c->b;
    int me = board_side(b), op = opp_color(me);
    c->nodes++;
    ql_stat[1]++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;
    if (b->p4cnt[me][P4_FIVE]) return SCORE_WIN - ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= MAX_PLY - 2) return evaluate(b);
    if (alpha < -(SCORE_WIN - ply)) alpha = -(SCORE_WIN - ply);
    if (beta > SCORE_WIN - ply) beta = SCORE_WIN - ply;
    if (alpha >= beta) return alpha;
    int opfive = b->p4cnt[op][P4_FIVE];
    if (opfive) {
        if (opfive >= 2) return -(SCORE_WIN - ply - 1);
        int q = find_unique_cell(b, op, P4_FIVE);
        if (!legal(b, me, q)) return -(SCORE_WIN - ply - 1);
        board_move(b, q);
        int v = -ns_ql(c, -beta, -alpha, ply + 1, qd, own, chain);
        board_undo(b);
        return v;
    }
    if (has_flex4(b, me)) return SCORE_WIN - ply - 2;
    int stand = evaluate(b);
    if (sp.rs_cor && sp.rs && b->nmoves >= 1) stand += rs_ql_corr(c, b);
    if (stand >= beta || qd <= 0 || b->nmoves < 2) return stand;
    const int16_t *m4 = b->p4cnt[me];
    int plain = own < sp.ns_qlfull || chain;
    if (m4[P4_BLOCK4_FLEX3] == 0 && (!plain || m4[P4_BLOCK4] + m4[P4_BLOCK4_PLUS] == 0)) return stand;
    if (alpha < stand) alpha = stand;
    int best = stand, last = b->moves[b->nmoves - 2];
    int lx = pos_x(last), ly = pos_y(last), n = 0;
    int cand[64];
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            if (!(ax <= 2 && ay <= 2) && !(dx == 0 || dy == 0 || ax == ay)) continue;
            int x = lx + dx, y = ly + dy;
            if (x < 0 || y < 0 || x >= b->size || y >= b->size) continue;
            int q = to_pos(x, y);
            if (b->cell[q] != EMPTY) continue;
            int a = b->pat4[me][q];
            if (a == P4_BLOCK4_FLEX3) cand[n++] = q;
            else if (plain && (a == P4_BLOCK4 || a == P4_BLOCK4_PLUS)) cand[n++] = q | 1 << 16;
        }
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < n; k++) {
            if ((cand[k] >> 16) != pass) continue;
            int q = cand[k] & 0xFFFF;
            if (restricted(b, me) && board_is_forbidden(b, q)) continue;
            board_move(b, q);
            int v = -ns_ql(c, -beta, -alpha, ply + 1, qd - 1, own + 1, 1);
            board_undo(b);
            if (c->stop) return 0;
            if (v > best) {
                best = v;
                if (v > alpha) {
                    alpha = v;
                    if (v >= beta) return best;
                }
            }
        }
    return best;
}

// 子が葉のとき、葉の VCF を呼ばない形か (ns_pvs の葉と同じ条件)
static inline int ns_leaf_novcf(const int16_t *p4) {
    int n4 = p4[P4_BLOCK4] + p4[P4_BLOCK4_PLUS] + p4[P4_BLOCK4_FLEX3];
    if (n4 == 0) return 1;
    if (!sp.ns_vgate || p4[P4_BLOCK4_FLEX3] > 0) return 0;
    return sp.ns_vgate >= 2 || n4 < 3;
}

static int ns_pvs(Ctx *c, int alpha, int beta, int depth, int ply, int is_pv, int cut) {
    Board *b = c->b;
    int me = board_side(b), op = opp_color(me);
    c->pvlen[ply] = 0;
    c->nodes++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;

    if (b->p4cnt[me][P4_FIVE]) return SCORE_WIN - ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= MAX_PLY - 2) return evaluate(b);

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
        if (ply < MAX_PLY) c->natt[ply] = 0;
        TS(g_ts.exp[ts_ply][0]++; g_ts.mv[ts_ply][0][ts_cls(b->pat4[me][q], b->pat4[op][q])]++; long ts_n0 = c->nodes;)
        board_move(b, q);
        int v = -ns_pvs(c, -beta, -alpha, depth, ply + 1, is_pv, !cut && !is_pv);
        board_undo(b);
        TS(g_ts.sub[ts_ply][0][ts_cls(b->pat4[me][q], b->pat4[op][q])] += c->nodes - ts_n0;)
        if (is_pv && !c->stop) {
            c->pv[ply][0] = q;
            memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
            c->pvlen[ply] = c->pvlen[ply + 1] + 1;
        }
        return v;
    }
    if (has_flex4(b, me)) return SCORE_WIN - ply - 2;

    // 葉: 手番側に四の材料があれば短い VCF、なければ評価
    if (depth <= 0) {
        if (sp.ns_ql) {
            ql_stat[0]++;
            int v = ns_ql(c, alpha, beta, ply, sp.ns_ql, 0, 0);
            if (v > SCORE_WIN_MIN) ql_stat[2]++;
            return v;
        }
        if (sp.ns_qd) {
            int n4 = b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] + b->p4cnt[me][P4_BLOCK4_FLEX3];
            if (n4 && !ns_leaf_novcf(b->p4cnt[me])) {
                qs_stat[0]++;
                int v = ns_qs(c, alpha, beta, ply, sp.ns_qd);
                if (v > SCORE_WIN_MIN) qs_stat[2]++;
                return v;
            }
            return evaluate(b);
        }
        if (sp.ns_vcf && b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] + b->p4cnt[me][P4_BLOCK4_FLEX3] > 0) {
            TssResult r;
            ns_stat[0]++;
            int f43 = b->p4cnt[me][P4_BLOCK4_FLEX3] > 0, n4 = b->p4cnt[me][P4_BLOCK4] + b->p4cnt[me][P4_BLOCK4_PLUS] + b->p4cnt[me][P4_BLOCK4_FLEX3];
            if (n4 > 3) n4 = 3;
            if (sp.ns_vgate && !f43 && (sp.ns_vgate >= 2 || n4 < 3)) goto leaf_eval;
            ns_vstat[f43][n4][0]++;
            if (fvcf_solve(b, me, sp.ns_vcfd, sp.ns_vcf, &r)) { ns_stat[1]++; ns_vstat[f43][n4][1]++; return SCORE_WIN - ply - r.nline; }
        }
    leaf_eval:
        return evaluate(b);
    }

    int op_threat = has_flex4(b, op);

    // 置換表
    int ttmove = -1;
    TTData e = {0};
    if (tt_probe(b->hash, &e)) {
        ttmove = e.move;
        if (!is_pv && e.depth >= depth) {
            int v = value_from_tt(e.value, ply);
            if (e.flag == TT_EXACT || (e.flag == TT_LOWER && v >= beta) || (e.flag == TT_UPPER && v <= alpha)) {
                TS(g_ts.ttcut[ts_ply][ts_t]++;)
                return v;
            }
        }
    }

    // 静的評価と「良くなっているか」(2 手前の自分の節点と比べる)
    int sev = evaluate(b);
    if (ply < MAX_PLY) c->seval[ply] = sev;
    int improving = ply < 2 || sev > c->seval[ply - 2];
    int dp = depth / NSU;   // 残り深さ (手、切り捨て)

    // futility
    if (sp.ns_fd && !is_pv && !op_threat && depth <= sp.ns_fd * NSU && beta < SCORE_WIN_MIN && alpha > -SCORE_WIN_MIN &&
        sev - sp.ns_fm * (depth - (improving ? NSU : 0)) / NSU >= beta) {
        ns_stat[2]++;
        return sev;
    }

    int drop4 = op_threat && !sp.def_own4 && depth <= sp.def_own4_depth * NSU;
    c->drop4 = drop4;
    Move list[MAX_MOVES];
    int n, i0 = 0, ttstage = 0;
    if (sp.ttfirst && ttmove >= 0 && gen_ok(c, ttmove, me, op, op_threat, 0)) {
        // 段階的な手の生成: 置換表の手だけを先に読み、切れなければ残りを生成する (速さだけ。読む手と順番は同じ)
        ttstage = 1;
        list[0].pos = ttmove;
        list[0].score = 1 << 28;
        list[0].value = 0;
        list[0].tactical = b->pat4[me][ttmove] >= sp.tact_own || b->pat4[op][ttmove] >= sp.tact_def;
        n = 1;
    } else
        n = gen_moves(c, list, me, op, op_threat, ttmove, ply, 0, 0);
    c->drop4 = 0;

    // 手の数の枝刈りの手数 (非 PV。評価が良くなっていなければ半分)
    int mcp_lim = 1 << 30;
    if (sp.ns_mb && (!op_threat || sp.ns_mt) && (sp.ns_mpv || !is_pv)) {
        mcp_lim = sp.ns_ma + sp.ns_mb * depth * depth / (NSU * NSU * 10);
        if (!improving) mcp_lim = mcp_lim * sp.ns_mimp / 100;
        if (op_threat) mcp_lim = mcp_lim * sp.ns_mtk / 100;   // 案 AH: 活三への受けの節点にも手数の枝刈り
        if (mcp_lim < 1) mcp_lim = 1;
    }
    if (ns_lmr_k != sp.ns_lk) ns_lmr_init();
    int ext_ok = 2 * (ply + dp) < sp.ext_limit * c->root_depth;
    int leaf_ok = !sp.no_leaf_probe;

    int best = -SCORE_INF, bestmove = -1, alpha0 = alpha, searched = 0, mcp_done = 0;
    TS(g_ts.exp[ts_ply][ts_t]++;)
ns_moves:
    for (int i = i0; i < n; i++) {
        pick_move(list, i, n);
        int q = list[i].pos;
        int a4 = b->pat4[me][q], d4 = b->pat4[op][q];
        int four = a4 >= P4_BLOCK4, three = a4 >= P4_FLEX3 && a4 <= P4_FLEX3_2X;
        int tact = list[i].tactical || op_threat;
        // 手の数の枝刈り: 四 (ns_m4 = 0 のとき) を除く全部の手。ここから先は四だけを読むので、残りを四だけに詰める
        // (1 手ずつ最大値を選び直す O(n^2) の無駄をなくす)
        if (searched > 0 && best > -SCORE_WIN_MIN && i >= mcp_lim && !mcp_done) {
            mcp_done = 1;
            int w = i;
            if (!sp.ns_m4)
                for (int j = i; j < n; j++)
                    if (b->pat4[me][list[j].pos] >= P4_BLOCK4) list[w++] = list[j];
            ns_stat[3] += n - w;
            n = w;
            if (i >= n) break;
            pick_move(list, i, n);
            q = list[i].pos;
            a4 = b->pat4[me][q], d4 = b->pat4[op][q];
            four = a4 >= P4_BLOCK4, three = a4 >= P4_FLEX3 && a4 <= P4_FLEX3_2X;
            tact = list[i].tactical || op_threat;
        }
        if (restricted(b, me) && board_is_forbidden(b, q)) continue;
        if (ply < MAX_PLY) c->natt[ply] = a4 >= P4_FLEX3;
        // 手の深さの消費
        int cost = NSU;
        if (ext_ok) {
            if (four) cost = sp.ns_c4;
            else if (three) cost = sp.ns_c3;
        }
        int nd = depth - cost, v;
#ifdef G2_TSTAT
        const int ts_c = ts_cls(a4, d4);
        const long ts_n0 = c->nodes;
        ts_searched++;
        g_ts.mv[ts_ply][ts_t][ts_c]++;
#endif
        // 手ごとの削り (最初の手と四以外。四は ns_r4 で減らす)
        int r = 0;
        if (searched > 0 && depth >= sp.ns_lmin * NSU) {
            r = ns_lmr[dp < 63 ? dp : 63][searched < 63 ? searched : 63];
            if (four) r -= sp.ns_r4;
            else if (three || d4 >= P4_FLEX3 || op_threat) r -= sp.ns_r3;
            else if (tact) r -= sp.ns_r3 / 2;
            if (is_pv) r -= sp.ns_rpv;
            if (!improving) r += sp.ns_rimp;
            if (cut) r += sp.ns_rcut;
            // 続けての攻め: 2 手前の自分の手が三・四で、この手も三・四なら削りを減らす
            if (sp.ns_rca && ply >= 2 && c->natt[ply - 2] && (three || four)) r -= sp.ns_rca;
            if (sp.ns_rh) r -= c->history[me][q] / sp.ns_rh;
            if (r < -sp.ns_rneg) r = -sp.ns_rneg;
            if (sp.ns_rmax && r > sp.ns_rmax) r = sp.ns_rmax;
            // 削った読みの深さの下限 ns_rfloor (削りで静的な評価だけにしない)
            if (r > nd - sp.ns_rfloor) r = nd - sp.ns_rfloor > 0 ? nd - sp.ns_rfloor : 0;
            if (r > 0) ns_stat[4]++;
        }
        if (nd - r <= 0 && leaf_ok && !four) {
            // 子が葉なら盤を変えずに評価 (子の葉の VCF が要る形のときは普通に読む)
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            if (!ls.p4cnt[op][P4_FIVE] && !ls.p4cnt[me][P4_FIVE] && !ls.p4cnt[op][P4_FLEX4] &&
                (!(sp.ns_vcf || sp.ns_qd) || ns_leaf_novcf(ls.p4cnt[op])) &&
                (!sp.ns_ql || ls.p4cnt[op][P4_BLOCK4] + ls.p4cnt[op][P4_BLOCK4_PLUS] + ls.p4cnt[op][P4_BLOCK4_FLEX3] == 0) &&
                b->nmoves + 1 < b->size * b->size && ply + 1 < MAX_PLY - 2) {
                int ev = evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
                if (searched == 0) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
                else {
                    v = -leaf_call(c, -alpha - 1, -alpha, ply + 1, ev);
                    if (c->stop) return 0;
                    if (v > alpha && r > 0 && nd > 0) {
                        // 削った読み (葉) が alpha を超えた: 削らずに読み直す
                        ns_stat[5]++;
                        board_move(b, q);
                        v = -ns_pvs(c, -alpha - 1, -alpha, nd, ply + 1, 0, !cut);
                        if (v > alpha && v < beta && !c->stop) v = -ns_pvs(c, -beta, -alpha, nd, ply + 1, 1, 0);
                        board_undo(b);
                    } else if (v > alpha && v < beta)
                        v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
                }
                goto child_done;
            }
        }
        board_move(b, q);
        if (searched == 0) {
            v = -ns_pvs(c, -beta, -alpha, nd, ply + 1, is_pv, !cut && !is_pv);
        } else {
            v = -ns_pvs(c, -alpha - 1, -alpha, nd - r, ply + 1, 0, 1);
            if (v > alpha && r > 0 && !c->stop) { ns_stat[5]++; v = -ns_pvs(c, -alpha - 1, -alpha, nd, ply + 1, 0, !cut); }
            if (v > alpha && v < beta && !c->stop) v = -ns_pvs(c, -beta, -alpha, nd, ply + 1, 1, 0);
        }
        board_undo(b);
    child_done:
        TS(g_ts.sub[ts_ply][ts_t][ts_c] += c->nodes - ts_n0;)
        if (c->stop) return 0;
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
                    TS(g_ts.cut[ts_ply][ts_t]++; g_ts.cutn[ts_ply][ts_t][ts_searched <= 1 ? 0 : ts_searched <= 3 ? 1 : ts_searched <= 8 ? 2 : 3]++;)
                    if (!is_pv && depth >= 2 * NSU) { ord_stat[0]++; ord_stat[1] += searched == 1; ord_stat[2] += searched <= 3; ord_stat[3] += searched; }
                    if (!list[i].tactical && ply < MAX_PLY && c->killer[ply][0] != q) {
                        c->killer[ply][1] = c->killer[ply][0];
                        c->killer[ply][0] = q;
                    }
                    int *h = &c->history[me][q];
                    *h += dp * dp * 32 + 8;
                    if (*h > (1 << 20))
                        for (int cc = 1; cc <= 2; cc++)
                            for (int p = 0; p < NCELL; p++) c->history[cc][p] /= 2;
                    break;
                }
            }
        }
    }
    if (ttstage == 1 && best < beta) {
        ttstage = 2;
        c->drop4 = drop4;
        n = gen_moves(c, list, me, op, op_threat, ttmove, ply, 0, 0);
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
        goto ns_moves;
    }
    if (!is_pv && depth >= 2 * NSU && best < beta) ord_stat[4]++;
    if (searched == 0) {
        if (op_threat) best = -(SCORE_WIN - ply - 3);
        else best = sev;
    }
    int flag = best >= beta ? TT_LOWER : (best > alpha0 ? TT_EXACT : TT_UPPER);
    tt_store(b->hash, best, bestmove, depth, flag, ply);
    return best;
}
