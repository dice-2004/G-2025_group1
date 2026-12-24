#!/usr/bin/env python3
"""16.139 案 GL・EV・FB の否定の試験: make rdump の計測版 G2 で 16.131 の 486 局面を 100 万ノード読み、確かめた手の記録 (RV)・節点の数え上げ (CE)・
並べ方の点のばらつき (CS) を集め、THINKING_LOG 16.139 で先に固定した基準の数を出す。
使い方: rd16139.py BIN P [生の記録.gz]   (G2_SV=16 で読む。生の記録を書くと、あとで --from で読み直せる)
        rd16139.py --from 生の記録.gz
「効く外れ」= 確かめで alpha を超えた (外れ) うえに、その節点が最後に alpha 以下で終わった (ほかの手でも切れなかった) もの。"""
import sys, os, gzip, subprocess
from multiprocessing import Pool

D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'docs', 'benchmarks', 'treeshape_2026-12-22')
F = 'w miss out cut ot side mc dp r rank sr dr srr nrem n svx gap gaps gaph ncm nh nbar10'.split()


def run(args):
    binp, pos = args
    env = {'G2_NODES': '1000000', 'G2_PARAMS': 'vct_pct=0,ts_pct=0', 'G2_SV': '16'}
    o = subprocess.run([binp, 'timed', 'renju', '600000', '1'], input=pos + '\n', capture_output=True, text=True, env=env)
    rv, ce, cs = [], {}, None
    for l in o.stderr.splitlines():
        t = l.split()
        if not t: continue
        if t[0] == 'RV': rv.append(l[3:])
        elif t[0] == 'CE': ce[int(t[1])] = [float(x) for x in t[2:]]
        elif t[0] == 'CS': cs = [float(x) for x in t[1:]]
    return rv, ce, cs


def svminus_set():
    """16.138 の SV− が守った文脈: 確かめ 200 回以上 (重みなし) で、外れ (重みつき) が全体の 2 倍以上 (sv16138.tsv)。"""
    rows = [l.rstrip('\n').split('\t') for l in open(os.path.join(D, 'sv16138.tsv'))][1:]
    ver = sum(float(r[10]) for r in rows); mis = sum(float(r[11]) for r in rows); g = mis / ver
    return {int(r[0]) for r in rows if float(r[9]) >= 200 and float(r[10]) > 0 and float(r[11]) / float(r[10]) >= 2 * g}, g


def wq(vals, ws, q):   # 重みつきの分位点
    s = sorted(zip(vals, ws)); tot = sum(ws); acc = 0
    for v, w in s:
        acc += w
        if acc >= q * tot: return v
    return s[-1][0] if s else 0


def analyze(R, CE, CS, npos):
    W = sum(r['w'] for r in R)
    U = [r for r in R if r['miss'] and r['out'] == 1]
    WU = sum(r['w'] for r in U); WM = sum(r['w'] for r in R if r['miss'])
    print('局面 %d、記録 %d (重みつきの削った手 %.0f)、外れ (重みつき) %.0f = %.3f%%、そのうち効く外れ %.0f (%.1f%%、全体の %.3f%%)' %
          (npos, len(R), W, WM, 100 * WM / W, WU, 100 * WU / max(1, WM), 100 * WU / W))

    def enrich(name, pred):
        a = sum(r['w'] for r in R if pred(r)); u = sum(r['w'] for r in U if pred(r))
        pa, pu = a / W, u / max(1e-9, WU)
        e = pu / pa if pa > 0 else 0
        ok = e >= 2 and pu >= 0.25
        print('  %-44s P_all %5.1f%%  P_u %5.1f%%  E %.2f  %s' % (name, 100 * pa, 100 * pu, e, '通る' if ok else '通らない'))
        return ok, e, pu, pa

    bands = [(2, 3), (4, 6), (7, 12), (13, 999)]
    def rate(rs):
        w = sum(r['w'] for r in rs); u = sum(r['w'] for r in rs if r['miss'] and r['out'] == 1)
        return (u / w if w else 0), w, u

    print('\n[物差しの確かめ] 16.138 の SV− の集まり (sv16138.tsv で決めた文脈)')
    S, g = svminus_set()
    sv_ok = enrich('SV− の文脈 (%d 個)' % len(S), lambda r: r['svx'] in S)[0]
    print('  生の外れ (効く外れに限らない) では: P_m %.1f%%' % (100 * sum(r['w'] for r in R if r['miss'] and r['svx'] in S) / max(1, WM)))

    print('\n[案 GL] 順位の帯ごとの、並べ方の点差の 3 等分 (効く外れの割合、小さい 1/3 対 大きい 1/3)')
    nb = 0; cuts = {}
    for lo, hi in bands:
        rs = [r for r in R if lo <= r['rank'] <= hi]
        if not rs: continue
        q1 = wq([r['gap'] for r in rs], [r['w'] for r in rs], 1 / 3); q2 = wq([r['gap'] for r in rs], [r['w'] for r in rs], 2 / 3)
        cuts[(lo, hi)] = (q1, q2)
        a = rate([r for r in rs if r['gap'] <= q1]); c = rate([r for r in rs if r['gap'] >= q2]); m = rate([r for r in rs if q1 < r['gap'] < q2])
        ratio = a[0] / c[0] if c[0] > 0 else float('inf')
        nb += ratio >= 2
        print('  順位 %d-%s: 点差の境 %d / %d、小 %.3f%% (効く外れ %.0f)  中 %.3f%%  大 %.3f%% (%.0f)  比 %.2f' %
              (lo, hi if hi < 999 else '', q1, q2, 100 * a[0], a[2], 100 * m[0], 100 * c[0], c[2], ratio))
    gl1 = nb >= 3
    print('  比 2 以上の帯 %d / 4 → %s' % (nb, '通る' if gl1 else '通らない'))
    def band_of(r):
        for b in bands:
            if b[0] <= r['rank'] <= b[1]: return b
    gl2 = enrich('守る: 順位 4 以上で点差が帯の小さい 1/3', lambda r: r['rank'] >= 4 and band_of(r) in cuts and r['gap'] <= cuts[band_of(r)][0])[0]
    ex = enrich('(増やす側) 点差が帯の大きい 1/3', lambda r: band_of(r) in cuts and r['gap'] >= cuts[band_of(r)][1])
    print('  増やす側の E %.2f (1 以下なら害が見えない)' % ex[1])
    for key, lab in (('gaps', '静的な点の差'), ('gaph', '履歴の点の差')):
        out = []
        for lo, hi in bands:
            rs = [r for r in R if lo <= r['rank'] <= hi]
            if not rs: continue
            q1 = wq([r[key] for r in rs], [r['w'] for r in rs], 1 / 3); q2 = wq([r[key] for r in rs], [r['w'] for r in rs], 2 / 3)
            a = rate([r for r in rs if r[key] <= q1]); c = rate([r for r in rs if r[key] >= q2])
            out.append('%d-%s %.2f' % (lo, hi if hi < 999 else '', a[0] / c[0] if c[0] > 0 else float('inf')))
        print('  (参考) %s の 3 等分の比: %s' % (lab, '  '.join(out)))
    print('  → GL は %s' % ('通る' if gl1 and gl2 else '通らない'))

    print('\n[案 EV] 順位の帯ごとの、履歴の更新回数 (応手 + 主) 2 回以下 対 16 回以上 (効く外れの割合)')
    nb = 0
    for lo, hi in bands:
        rs = [r for r in R if lo <= r['rank'] <= hi]
        a = rate([r for r in rs if r['ncm'] + r['nh'] <= 2]); c = rate([r for r in rs if r['ncm'] + r['nh'] >= 16])
        ratio = a[0] / c[0] if c[0] > 0 else float('inf')
        nb += ratio >= 2
        print('  順位 %d-%s: 2 回以下 %.3f%% (重み %.0f、効く外れ %.0f)  16 回以上 %.3f%% (%.0f、%.0f)  比 %.2f' %
              (lo, hi if hi < 999 else '', 100 * a[0], a[1], a[2], 100 * c[0], c[1], c[2], ratio))
    ev1 = nb >= 3
    print('  比 2 以上の帯 %d / 4 → %s' % (nb, '通る' if ev1 else '通らない'))
    ev2 = enrich('守る: 更新回数 2 回以下で静的な点の順位 4 以内', lambda r: r['ncm'] + r['nh'] <= 2 and r['sr'] <= 4)[0]
    print('  → EV は %s' % ('通る' if ev1 and ev2 else '通らない'))

    # CE: 帯 = ((((db*2 + tt)*4 + nb)*3 + pb)*3 + rb)*2 + cut
    def dec(k):
        cut = k % 2; k //= 2; rb = k % 3; k //= 3; pb = k % 3; k //= 3; nbd = k % 4; k //= 4; tt = k % 2; k //= 2; return dict(db=k, tt=tt, nb=nbd, pb=pb, rb=rb, cut=cut)
    def agg(pred):
        a = [0.0] * 12
        for k, v in CE.items():
            if pred(dec(k)):
                for j in range(12): a[j] += v[j]
        return a
    print('\n[コーディネーターの問い] 置換表の手のない節点で切れたとき: 1 手目で切れた割合 / 4 手目以降で切れた割合 (候補の更新回数の平均の帯ごと)')
    weak = 0
    for db, dl in enumerate(['深さ 2-3', '4-6', '7+']):
        row = []
        for nbd, nl in enumerate(['<2', '2-16', '16-64', '64+']):
            a = agg(lambda d: d['db'] == db and d['tt'] == 0 and d['nb'] == nbd)
            row.append('%s: %.3f / %.3f (%d)' % (nl, a[1] / a[0] if a[0] else 0, a[3] / a[0] if a[0] else 0, a[0]))
        thin = agg(lambda d: d['db'] == db and d['tt'] == 0 and d['nb'] == 0); thick = agg(lambda d: d['db'] == db and d['tt'] == 0 and d['nb'] >= 2)
        f1 = (thin[1] / thin[0], thick[1] / thick[0]) if thin[0] and thick[0] else (0, 0)
        l1 = (thin[3] / thin[0], thick[3] / thick[0]) if thin[0] and thick[0] else (0, 0)
        w_ = (f1[1] - f1[0] >= 0.05) or (l1[1] > 0 and l1[0] >= 1.3 * l1[1])
        weak += w_
        print('  %s  %s  → %s' % (dl, '  '.join(row), '弱い' if w_ else '弱くない'))
    print('  弱い帯 %d / 3 → %s' % (weak, '履歴が薄い節点で並べ方が弱い' if weak >= 2 else '弱いとは言えない'))
    for lab, pred in (('根から 3 手以内', lambda d: d['pb'] == 0), ('根の反復 8 以下', lambda d: d['rb'] == 0), ('それ以外', lambda d: d['pb'] > 0 and d['rb'] > 0)):
        a = agg(lambda d, p=pred: d['tt'] == 0 and p(d))
        print('  (参考) %s: 切れた節点 %d、1 手目 %.3f、4 手目以降 %.3f' % (lab, a[0], a[1] / a[0] if a[0] else 0, a[3] / a[0] if a[0] else 0))
    late = agg(lambda d: True)
    print('  (参考) 4 手目以降で切った手のうち 静的な点の順位 3 以内 %.1f%%・履歴の順位 3 以内 %.1f%%・どちらか %.1f%% (%d)' %
          (100 * late[4] / max(1, late[3]), 100 * late[5] / max(1, late[3]), 100 * late[11] / max(1, late[3]), late[3]))

    print('\n[案 FB] 上の 2 手が切れなかった cut 節点が後で切れたとき')
    a = agg(lambda d: d['cut'] == 1)
    fb1 = a[6] > 0 and a[7] >= 1.5 * a[8]
    print('  %d 回: 切った手が残りの静的な点の 2 位以内 %.1f%%、今の順で次の 2 手以内 %.1f%%、比 %.2f → %s' %
          (a[6], 100 * a[7] / max(1, a[6]), 100 * a[8] / max(1, a[6]), a[7] / max(1, a[8]), '通る' if fb1 else '通らない'))
    b = agg(lambda d: d['cut'] == 0)
    print('  (参考) all 節点で同じ: %d 回、静的 %.1f%%、今の順 %.1f%%' % (b[6], 100 * b[7] / max(1, b[6]), 100 * b[8] / max(1, b[6])))
    fb2 = enrich('守る: cut・2 手以上切れず・残りの静的な点 2 位以内', lambda r: r['cut'] == 1 and r['rank'] >= 3 and r['srr'] <= 2)[0]
    print('  → FB は %s' % ('通る' if fb1 and fb2 else '通らない'))

    print('\n[TR の前提を効く外れで数え直す (参考)]')
    enrich('順位 4 以上で静的か履歴の順位 3 以内', lambda r: r['rank'] >= 4 and (r['sr'] <= 3 or r['dr'] <= 3))

    if CS and CS[0] > 0:
        n = CS[0]
        print('\n[並べ方の点のばらつき] 静かな手の節点の中の標準偏差の平均 (%d 節点): 静的 %.0f・主の履歴 %.0f・応手の履歴 %.0f・位置によらない応手 %.0f・続けの手 %.0f'
              '、絶対値の平均 静的 %.0f・履歴の和 %.0f' % (n, CS[1] / n, CS[2] / n, CS[3] / n, CS[4] / n, CS[5] / n, CS[6] / n, CS[7] / n))
    if sv_ok:
        print('\n注意: SV− がこの基準を通った。物差しが対局と食い違うので、通った案もこれだけでは作らない (16.139 の固定した決まり)')


def parse(l):
    t = l.split(); r = {k: int(float(v)) for k, v in zip(F, t)}; r['w'] = float(t[0]); return r


if __name__ == '__main__':
    if sys.argv[1] == '--from':
        R, CE, CS, npos = [], {}, [0.0] * 8, 0
        with gzip.open(sys.argv[2], 'rt') as f:
            for l in f:
                t = l.split()
                if t[0] == 'P': npos += 1
                elif t[0] == 'CE':
                    a = CE.setdefault(int(t[1]), [0.0] * 12)
                    for j in range(12): a[j] += float(t[2 + j])
                elif t[0] == 'CS':
                    for j in range(8): CS[j] += float(t[1 + j])
                else: R.append(parse(l))
        analyze(R, CE, CS, npos); sys.exit()
    BIN = sys.argv[1]; P = int(sys.argv[2]); OUT = sys.argv[3] if len(sys.argv) > 3 else None
    lines = [l.rstrip('\n').split('\t') for l in open(os.path.join(D, 'sh_in.txt'))]
    IDX = [int(x) for x in open(os.path.join(D, 'idx486.txt')) if x.strip()]
    R, CE, CS, npos = [], {}, [0.0] * 8, 0
    fo = gzip.open(OUT, 'wt') if OUT else None
    with Pool(P) as p:
        for rv, ce, cs in p.imap(run, [(BIN, lines[i][1]) for i in IDX]):
            if cs is None: continue
            npos += 1
            if fo: fo.write('P\n')
            for l in rv:
                R.append(parse(l))
                if fo: fo.write(l + '\n')
            for k, v in ce.items():
                a = CE.setdefault(k, [0.0] * 12)
                for j in range(12): a[j] += v[j]
                if fo: fo.write('CE %d %s\n' % (k, ' '.join('%.0f' % x for x in v)))
            for j in range(8): CS[j] += cs[j]
            if fo: fo.write('CS %s\n' % ' '.join('%.1f' % x for x in cs))
    if fo: fo.close()
    analyze(R, CE, CS, npos)
