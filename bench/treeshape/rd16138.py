#!/usr/bin/env python3
"""16.138 案 SV・TR・RE の否定の試験: make rdump の計測版 G2 で 16.131 の 486 局面を 100 万ノード読み、SV/TR/RE の行を集めて判定の数を出す。
使い方: [RD_OUT=表.tsv] rd16138.py BIN P [K]   K を付けると G2_SV=K (削った読みが alpha 以下の手を K 手に 1 手、元の深さで確かめる)。
  1 回目は K なしで TR・RE (確かめで本探索が変わらないように)、2 回目は K=4 で SV を数える。
  深い節点 (残り 6 手より深い) の確かめは 1 手ごとに割合を半分にし、1 回 300 万ノードまで。外れの率は割合の重みを戻して数え、「200 回以上」は重みなしの確かめの数で見る。"""
import sys, subprocess
from multiprocessing import Pool
BIN = sys.argv[1]; P = int(sys.argv[2]); K = sys.argv[3] if len(sys.argv) > 3 else ''
import os
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'docs', 'benchmarks', 'treeshape_2026-12-22')
IN = os.path.join(D, 'sh_in.txt')
IDX = [int(x) for x in open(os.path.join(D, 'idx486.txt')) if x.strip()]   # 16.131 で G2 と Rapfi の両方に結果のあった 486 局面
def run(pos):
    env = {'G2_NODES': '1000000', 'G2_PARAMS': 'vct_pct=0,ts_pct=0'}
    if K: env['G2_SV'] = K
    o = subprocess.run([BIN, 'timed', 'renju', '600000', '1'], input=pos + '\n', capture_output=True, text=True, env=env)
    sv, tr, re_, svn = {}, {}, None, 0.0
    for l in o.stderr.splitlines():
        t = l.split()
        if not t: continue
        if t[0] == 'SV': sv[int(t[1])] = [float(x) for x in t[2:6]]
        elif t[0] == 'SVN': svn = float(t[1])
        elif t[0] == 'TR': tr[int(t[1])] = [float(x) for x in t[2:9]]
        elif t[0] == 'RE': re_ = [float(x) for x in t[1:9]]
    return sv, svn, tr, re_
def dec(i):
    rb = i % 3; i //= 3; mc = i % 4; i //= 4; rk = i % 4; i //= 4; db = i % 3; i //= 3; side = i % 2; i //= 2; ot = i % 2; i //= 2; cut = i % 2
    return dict(cut=cut, ot=ot, side=side, db=db, rk=rk, mc=mc, rb=rb)
NAMES = dict(cut=['all', 'cut'], ot=['脅威なし', '相手の脅威'], side=['根の側', '相手の側'], db=['深さ2-3', '4-6', '7+'],
             rk=['順位2-3', '4-6', '7-12', '13+'], mc=['四', '三', '受け', '静か'], rb=['削り1', '2', '3+'])
if __name__ == '__main__':
    lines = [l.rstrip('\n').split('\t') for l in open(IN)]
    jobs = [lines[i][1] for i in IDX]
    SV, TR, RE, SVN, npos = {}, {}, [0.0] * 8, 0.0, 0
    with Pool(P) as p:
        for sv, svn, tr, re_ in p.imap(run, jobs):
            if re_ is None: continue
            npos += 1; SVN += svn
            for k, v in sv.items():
                a = SV.setdefault(k, [0.0, 0.0, 0.0, 0.0])
                for j in range(4): a[j] += v[j]
            for k, v in tr.items():
                a = TR.setdefault(k, [0.0] * 7)
                for j in range(7): a[j] += v[j]
            for j in range(8): RE[j] += re_[j]
    print('局面', npos, 'G2_SV', K or '-')
    if K:
        red = sum(v[0] for v in SV.values()); ver = sum(v[1] for v in SV.values()); mis = sum(v[2] for v in SV.values())
        rate = mis / ver if ver else 0
        raw = sum(v[3] for v in SV.values())
        print('SV: 削った読みが alpha 以下 %d、確かめ %d (抜き取りの重みを戻すと %.0f)、外れ (重みつき) %.0f = %.2f%%、確かめのノード %.0f (本探索 1 局面 100 万の %.2f 倍)' % (red, raw, ver, mis, 100 * rate, SVN, SVN / max(1, npos) / 1e6))
        for dim in ['cut', 'ot', 'side', 'db', 'rk', 'mc', 'rb']:
            agg = {}
            for k, v in SV.items():
                d = dec(k)[dim]; a = agg.setdefault(d, [0.0, 0.0]); a[0] += v[1]; a[1] += v[2]
            print('  %-5s ' % dim + '  '.join('%s %.2f%% (%d)' % (NAMES[dim][d], 100 * a[1] / a[0] if a[0] else 0, a[0]) for d, a in sorted(agg.items())))
        big = [(v[2] / v[1], k, v) for k, v in SV.items() if v[3] >= 200]
        hi = sorted([x for x in big if x[0] >= 2 * rate], reverse=True)
        print('  200 回以上確かめた文脈 %d、そのうち全体の 2 倍以上 %d (確かめの数の %.1f%%)' % (len(big), len(hi), 100 * sum(x[2][1] for x in hi) / ver if ver else 0))
        print('  そのうち外れ (重みつき) の %.1f%% がこの文脈に集まる' % (100 * sum(x[2][2] for x in hi) / mis if mis else 0))
        if os.environ.get('RD_OUT'):   # 文脈ごとの表 (重みなしの確かめ・重みつきの確かめ・外れ) を書き出す
            with open(os.environ['RD_OUT'], 'w', encoding='utf-8') as f:
                f.write('idx\tcut\tot\tside\tdb\trk\tmc\trb\treduced_low\tver_raw\tver_w\tmiss_w\n')
                for k in sorted(SV):
                    v = SV[k]; d = dec(k)
                    f.write('%d\t' % k + '\t'.join(NAMES[x][d[x]] for x in ['cut', 'ot', 'side', 'db', 'rk', 'mc', 'rb']) + '\t%.0f\t%.0f\t%.0f\t%.0f\n' % (v[0], v[3], v[1], v[2]))
        for r_, k, v in hi[:12]:
            d = dec(k); print('    %.2f%% (確かめ %d) ' % (100 * r_, v[3]) + ' '.join(NAMES[x][d[x]] for x in ['cut', 'ot', 'side', 'db', 'rk', 'mc', 'rb']))
        verdict = 'SV を捨てる' if rate < 0.01 or not hi else 'SV は通る'
        print('  判定 (固定: 全体 1%% 未満か、2 倍に届く文脈なしなら捨てる): %s' % verdict)
    else:
        t = [sum(v[j] for v in TR.values()) for j in range(7)]
        print('TR: 混ぜた順位 4 以降の beta 切り %d、式だけで 3 以内 %.1f%%、表だけで 3 以内 %.1f%%、どちらかで 3 以内 %.1f%%' % (
            t[0], 100 * t[1] / max(1, t[0]), 100 * t[2] / max(1, t[0]), 100 * t[3] / max(1, t[0])))
        print('    削った手の抜き取り %d、合議で削りが減る手 %.1f%%、減る量の平均 %.2f 手' % (t[4], 100 * t[5] / max(1, t[4]), t[6] / max(1, t[5])))
        for k in sorted(TR):
            v = TR[k]
            if v[0] >= 200:
                cut = k // 12; ot = (k // 6) % 2; side = (k // 3) % 2; db = k % 3
                print('    %s %s %s %s: 切り %d どちらかで 3 以内 %.1f%%' % (NAMES['cut'][cut], NAMES['ot'][ot], NAMES['side'][side], NAMES['db'][db], v[0], 100 * v[3] / v[0]))
        print('  判定 (固定: どちらかで 3 以内が 25%% 未満なら捨てる): %s' % ('TR を捨てる' if t[3] / max(1, t[0]) < 0.25 else 'TR は通る'))
        r = RE
        print('RE: 覚えた %d、後の反復で決着 %d、1 番目の手で決着 %d、それ以外 %d: 手間の手 %d (%.1f%%)、2 番目に読んだ手 %d (%.1f%%)、手間の手 = 2 番目 %d、手間の手 = 1 番目 %d' % (
            r[7], r[0], r[1], r[2], r[3], 100 * r[3] / max(1, r[2]), r[4], 100 * r[4] / max(1, r[2]), r[5], r[6]))
        print('  判定 (固定: 手間の手の率が 2 番目の手の率より高くなければ捨てる): %s' % ('RE を捨てる' if r[3] <= r[4] else 'RE は通る'))
