// rc.inc: 芯を作り直した探索 (p_rc = 1、既定は無効)。search.c が rs.inc の後に #include する。
//
// THINKING_LOG 16.42〜16.44。表なし Rapfi の部品を外して調べると、「戦術手も含めて全部の手を削る + 浅い所の VCF での見切り
// + 子の見切り + 手数の枝刈り」の芯は G2 (rs) と同じ強さで、そこに「一手だけ良い手の延長 (singular)」を足すと差のほぼ全部が戻った。
// G2 の rs は「戦術手を削らず三を延長する」別の作りなので、その上に singular を足しても二重になって弱くなる (16.43)。
// そこで rs のつまみを切り替えるのではなく、芯の考え方 (広く削り、延長は確かめた手だけ) で探索の本体を一から書き直す。
// Rapfi のコードは見ずに写さず、考え方だけを使う。手の並べ方・履歴・評価・葉の読み・置換表は G2 のもの (rs と同じ表) を使う。
//
// 考え方:
//   1. 削り (LMR) は 2 手目以降の全部の手に掛ける。三・四・受けの手は削りを rc_rt / rc_rd だけ減らす (0 なら静かな手と同じ)。
//      削って読んだ手が alpha を超えたら元の深さで読み直し、大きく超えたら (rc_dx 以上) 1 手深く読み直す。
//   2. 延長は 2 つだけ: 相手の五を止める手 (深さを減らさない) と、一手だけ良い置換表の手 (singular)。三の延長はしない。
//   3. 浅い所 (残り rc_razd 未満) で評価が alpha よりはっきり下なら、四の静止探索だけで決める (VCF での見切り)。
//   4. 子の見切り (評価が beta よりずっと上なら返す) と手数の枝刈り (四以外) は rs と同じ形で、余裕と数を勝率で合わせる。
// 勝率で合わせる値 (十数個): rc_lmr rc_rt rc_rd rc_rh rc_ma rc_mb rc_fut rc_raz rc_razd rc_se rc_sem rc_dx rc_ql

long rc_stat[8];   // 0 = 節点、1 = VCF の見切り、2 = 子の見切り、3 = 手数の枝刈り、4 = 削った手、5 = 読み直し、6 = singular 延長、7 = 深く読み直し

static int rc_pvs(Ctx *c, int alpha, int beta, int depth, int ply, int is_pv, int cut) {
    Board *b = c->b;
    int me = board_side(b), op = opp_color(me);
    c->pvlen[ply] = 0;
    if (depth <= 0 && !b->p4cnt[op][P4_FIVE]) return ns_ql(c, alpha, beta, ply, sp.rc_ql, 0, 0);
    c->nodes++;
    rc_stat[0]++;
    check_time(c);
    if (c->stop) return 0;
    if (ply > c->seldepth) c->seldepth = ply;
    if (b->p4cnt[me][P4_FIVE]) return SCORE_WIN - ply;
    if (b->nmoves >= b->size * b->size) return 0;
    if (ply >= MAX_PLY - 2) return evaluate(b);
    if (alpha < -(SCORE_WIN - ply)) alpha = -(SCORE_WIN - ply);
    if (beta > SCORE_WIN - ply) beta = SCORE_WIN - ply;
    if (alpha >= beta) return alpha;

    // 相手の五: 止めるしかない。深さは減らさない (延長 1)
    int opfive = b->p4cnt[op][P4_FIVE];
    if (opfive) {
        if (opfive >= 2) return -(SCORE_WIN - ply - 1);
        int q = find_unique_cell(b, op, P4_FIVE);
        if (!legal(b, me, q)) return -(SCORE_WIN - ply - 1);
        if (ply < MAX_PLY) c->natt[ply] = 0, c->mvty[ply] = 1, c->seval[ply] = ply ? -c->seval[ply - 1] : 0;
        board_move(b, q);
        int v = -rc_pvs(c, -beta, -alpha, depth, ply + 1, is_pv, !cut && !is_pv);
        board_undo(b);
        if (is_pv && !c->stop) {
            c->pv[ply][0] = q;
            memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
            c->pvlen[ply] = c->pvlen[ply + 1] + 1;
        }
        return v;
    }
    if (has_flex4(b, me)) return SCORE_WIN - ply - 2;
    int op_threat = has_flex4(b, op);

    // 置換表 (singular の確かめの読み、excl >= 0 の節点では読み書きしない)
    int excl = ply < MAX_PLY ? c->excl[ply] : -1;
    int ttmove = -1, tthit = 0, ttv = 0, ttflag = 0, ttdepth = 0;
    TTData e = {0};
    if (excl < 0 && tt_probe(b->hash, &e)) {
        tthit = 1;
        ttmove = e.move;
        ttv = value_from_tt(e.value, ply);
        ttflag = e.flag;
        ttdepth = e.depth;
        if (!is_pv && e.depth >= depth &&
            (e.flag == TT_EXACT || (e.flag == TT_LOWER && ttv >= beta) || (e.flag == TT_UPPER && ttv <= alpha)))
            return ttv;
    }

    int sev;
    if (op_threat && ply > 1) sev = -c->seval[ply - 1];
    else sev = evaluate(b);
    if (ply < MAX_PLY) c->seval[ply] = sev;
    int eval = sev;
    if (tthit && ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN && (ttflag == TT_EXACT || (ttflag == TT_LOWER && ttv > eval) || (ttflag == TT_UPPER && ttv < eval)))
        eval = ttv;
    int improving = ply < 2 || sev > c->seval[ply - 2];

    if (!is_pv && ply > 0 && excl < 0 && alpha > -SCORE_WIN_MIN && beta < SCORE_WIN_MIN) {
        // 浅い所の VCF での見切り
        if (depth < sp.rc_razd && eval + sp.rc_raz * (depth + RSU) / RSU < alpha) {
            rc_stat[1]++;
            return ns_ql(c, alpha, alpha + 1, ply, sp.rc_ql ? sp.rc_ql : 4, 0, 0);
        }
        // 子の見切り
        int chain4 = ply >= 4 && c->natt[ply - 2] == 2 && c->natt[ply - 4] == 2;
        if (!chain4 && eval - sp.rc_fut * (depth - RSU + (improving ? 0 : RSU / 2)) / RSU >= beta) {
            rc_stat[2]++;
            return eval;
        }
    }
    int dp = depth / RSU;

    // 手の並べ方: rs と同じ (形の点 + 応手の履歴 + 位置によらない応手・続けの手の履歴 BA・BD)
    Move list[MAX_MOVES];
    if (!rs_offtab_ok) rs_offtab_init();
    if (!rs_lmr_ok) rs_lmr_init();
    int n = gen_moves(c, list, me, op, op_threat, ttmove, ply, 0, 0);
    int prev = b->nmoves >= 1 ? b->moves[b->nmoves - 1] : -1;
    int lastown0 = b->nmoves >= 2 ? b->moves[b->nmoves - 2] : -1;
    int pty = ply > 0 ? c->mvty[ply - 1] : 4, fty = ply > 1 ? c->mvty[ply - 2] : 4;
    (void)pty, (void)fty;
    if (prev >= 0) {
        const int16_t *cm = rs_cmh[RS_SHC][prev];
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += cm[list[i].pos] * sp.rs_hist / 4096 + RS_RCM(list[i].pos) * sp.rs_rcm / 4096;
    }
    if (lastown0 >= 0)
        for (int i = 0; i < n; i++)
            if (list[i].pos != ttmove) list[i].score += RS_RFU(list[i].pos) * sp.rs_rfu / 4096;

    int mcp_lim = 1 << 30;
    if (ply > 0) {
        mcp_lim = sp.rc_ma + sp.rc_mb * depth * depth / (RSU * RSU * 10);
        if (!improving) mcp_lim = mcp_lim * 2 / 3;
        if (mcp_lim < 2) mcp_lim = 2;
    }
    int ttpv = is_pv || (tthit && ttflag == TT_EXACT);
    int best = -SCORE_INF, bestmove = -1, alpha0 = alpha, searched = 0;
    int quiet_tried[MAX_MOVES], nq = 0;
    for (int i = 0; i < n; i++) {
        pick_move(list, i, n);
        int q = list[i].pos;
        if (q == excl) continue;
        int a4 = b->pat4[me][q], d4 = b->pat4[op][q];
        int four = a4 >= P4_BLOCK4, three = a4 >= P4_FLEX3 && a4 <= P4_FLEX3_2X;
        int defend = d4 >= P4_FLEX3;
        if (searched > 0 && best > -SCORE_WIN_MIN && !four && searched >= mcp_lim) { rc_stat[3]++; continue; }
        if (restricted(b, me) && board_is_forbidden(b, q)) continue;
        if (ply < MAX_PLY) c->natt[ply] = four ? 2 : three ? 1 : 0, c->mvty[ply] = four ? 3 : three ? 2 : defend ? 1 : 0;

        // 延長: 一手だけ良い置換表の手 (singular)。置換表の手を除いて浅く読み、どの手も (置換表の値 − 余裕) に届かなければ 1 手延長。
        // 届いた窓が beta 以上なら、ほかにも切れる手がある (この節点は切れる) として返す
        int ext = 0;
        if (sp.rc_se && q == ttmove && excl < 0 && ply > 0 && ply < MAX_PLY && depth >= sp.rc_se * RSU && tthit &&
            (ttflag == TT_LOWER || ttflag == TT_EXACT) && ttv > -SCORE_WIN_MIN && ttv < SCORE_WIN_MIN && ttdepth >= depth - 2 * RSU &&
            2 * (ply + dp) < sp.ext_limit * c->root_depth) {
            int sbeta = ttv - sp.rc_sem * depth / RSU;
            c->excl[ply] = q;
            int sv = rc_pvs(c, sbeta - 1, sbeta, depth * 45 / 100, ply, 0, cut);
            c->excl[ply] = -1;
            if (c->stop) return 0;
            c->natt[ply] = four ? 2 : three ? 1 : 0, c->mvty[ply] = four ? 3 : three ? 2 : defend ? 1 : 0;
            if (sv < sbeta) ext = RSU, rc_stat[6]++;
            else if (sbeta >= beta) return sbeta;
        }
        int nd = depth - RSU + ext, v;

        // 削り: 2 手目以降の全部の手 (根では 3 手目から)
        int r = 0;
        if (depth >= 2 * RSU && searched >= 1 + (ply == 0)) {
            float base = rs_lmr_tab[dp < 63 ? dp : 63][searched < 63 ? searched + 1 : 63];
            r = (int)(base * sp.rc_lmr * RSU / 200);
            if (ttpv) r -= RSU / 2;
            if (cut) r += RSU / 2;
            if (!improving) r += RSU / 4;
            if (three || four) r -= sp.rc_rt;
            else if (defend) r -= sp.rc_rd;
            if (op_threat && !defend && !four) {
                // 相手の活三に、ふさがない遠い手は削りを増やす
                if (prev >= 0 && cheb_dist(q, prev) > 4) r += RSU / 2;
                if (lastown0 >= 0 && cheb_dist(q, lastown0) > 4) r += RSU / 2;
            }
            if (!op_threat && ply >= 2 && c->natt[ply - 2] && (three || four)) r -= RSU / 2;   // 続けての攻め
            if (sp.rc_rh) r -= c->history[me][q] / sp.rc_rh;
            if (r < 0) r = 0;
            if (r > nd - RSU) r = nd - RSU > 0 ? nd - RSU : 0;
            if (r > 0) rc_stat[4]++;
        }

        // 子が葉になる手は、盤を動かさずに打った後の評価を求める (rs と同じ)
        int probe = 0, ev = 0;
        if (nd <= 0 && !sp.rc_ql && !sp.no_leaf_probe && !g_eval_params.cont && a4 < P4_BLOCK4 && ply + 1 < MAX_PLY - 2 && b->nmoves + 1 < b->size * b->size) {
            BoardSums ls;
            board_probe_sums(b, q, me, &ls);
            if (!ls.p4cnt[op][P4_FIVE] && !ls.p4cnt[me][P4_FIVE] && !ls.p4cnt[op][P4_FLEX4]) {
                probe = 1;
                ev = evaluate_sums(b, op, ls.vsum, (const int16_t (*)[P4_COUNT])ls.p4cnt);
            }
        }
        if (probe) {
            if (searched == 0) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
            else {
                v = -leaf_call(c, -alpha - 1, -alpha, ply + 1, ev);
                if (is_pv && v > alpha && v < beta && !c->stop) v = -leaf_call(c, -beta, -alpha, ply + 1, ev);
            }
        } else {
            board_move(b, q);
            if (searched == 0) {
                v = -rc_pvs(c, -beta, -alpha, nd, ply + 1, is_pv, !cut && !is_pv);
            } else {
                v = -rc_pvs(c, -alpha - 1, -alpha, nd - r, ply + 1, 0, 1);
                if (v > alpha && r > 0 && !c->stop) {
                    // 削って読んだ手が alpha を超えた: 元の深さで読み直す。大きく超えたら 1 手深く
                    int dd = nd;
                    if (sp.rc_dx && v > alpha + sp.rc_dx && v < SCORE_WIN_MIN && 2 * (ply + dp) < sp.ext_limit * c->root_depth) dd += RSU, rc_stat[7]++;
                    rc_stat[5]++;
                    v = -rc_pvs(c, -alpha - 1, -alpha, dd, ply + 1, 0, !cut);
                }
                if (is_pv && v > alpha && v < beta && !c->stop) v = -rc_pvs(c, -beta, -alpha, nd, ply + 1, 1, 0);
            }
            board_undo(b);
        }
        if (c->stop) return 0;
        searched++;
        if (v > best) {
            best = v;
            if (v > alpha) {
                bestmove = q;
                if (is_pv) {
                    c->pv[ply][0] = q;
                    memcpy(&c->pv[ply][1], c->pv[ply + 1], sizeof(int) * c->pvlen[ply + 1]);
                    c->pvlen[ply] = c->pvlen[ply + 1] + 1;
                }
                if (v >= beta) break;
                alpha = v;
            }
        }
        if (!four && nq < MAX_MOVES) quiet_tried[nq++] = q;
    }
    if (searched == 0) {
        best = excl >= 0 ? alpha : op_threat ? -(SCORE_WIN - ply - 3) : sev;
    } else if (bestmove >= 0 && best >= beta) {
        // 履歴: 切った手を上げ、その前に読んで切れなかった手を下げる (rs と同じ表)
        int bonus = dp * dp * 32 + 16;
        if (bonus > 4000) bonus = 4000;
        rs_hist_add(&c->history[me][bestmove], bonus);
        if (prev >= 0) rs_cmh_add(&rs_cmh[RS_SHC][prev][bestmove], bonus), rs_cmh_add(&RS_RCM(bestmove), bonus);
        if (lastown0 >= 0) rs_cmh_add(&RS_RFU(bestmove), bonus);
        for (int k = 0; k < nq; k++)
            if (quiet_tried[k] != bestmove) {
                rs_hist_add(&c->history[me][quiet_tried[k]], -bonus);
                if (prev >= 0) rs_cmh_add(&rs_cmh[RS_SHC][prev][quiet_tried[k]], -bonus), rs_cmh_add(&RS_RCM(quiet_tried[k]), -bonus);
                if (lastown0 >= 0) rs_cmh_add(&RS_RFU(quiet_tried[k]), -bonus);
            }
        if (ply < MAX_PLY && b->pat4[me][bestmove] < P4_FLEX3 && c->killer[ply][0] != bestmove) {
            c->killer[ply][1] = c->killer[ply][0];
            c->killer[ply][0] = bestmove;
        }
    }
    int flag = best >= beta ? TT_LOWER : (best > alpha0 ? TT_EXACT : TT_UPPER);
    if (excl < 0) tt_store(b->hash, best, bestmove, depth, flag, ply);
    return best;
}
