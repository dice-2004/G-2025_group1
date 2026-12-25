#!/usr/bin/env python3
"""cref.py の結果から段ごとの基準の表を作る。
  cran.py tree P300K.jsonl [PD8.jsonl]   届く深さ・木の大きさ・節点の種類ごとの幅・1 手目で切れる率
  cran.py games A:B:DIR[,DIR2] ...        段の版どうしの対局 (A = 新しい段)。得点率・SE・16.142 の判定
  cran.py auc RUN.jsonl LAB.txt          踏み込みの見分け (手の後の相手の値の AUC、LAB = "pid lab" 1 行ずつ、RUN と同じ順の局面)
"""
import sys, json, math, statistics as stt
ORDER = ['C0', 'C1', 'C2', 'C3', 'C4', 'C5', 'C6', 'sw1']
def load(f):
    R = {}
    for l in open(f):
        r = json.loads(l)
        if r.get('move'): R[(r['st'], r['pid'])] = r
    return R
def eb_sum(rows):
    # EB 行: 種類 (0 PV / 1 cut / 2 all), 残りの深さ, 入った, 手の回しに来た, 読んだ手, 最初の読みの深さの減り, beta 切り, 1 手目で切り
    S = {}
    for r in rows:
        for e in r['eb']:
            t, d = int(e[0]), int(e[1])
            a = S.setdefault((t, d), [0.0] * 6)
            for i in range(6): a[i] += e[2 + i]
    return S
def tree(f, fd8=None):
    R = load(f); D8 = load(fd8) if fd8 else {}
    print('段   深さ(中央) 選択(平均) | d8 ノード比(対 C6, 幾何平均) | 読んだ手/節点 PV cut all | 1 手目で切れる率 (PV でない、d>=2) | beta 切り率 cut all')
    base = {p: r['nodes'] for (s, p), r in D8.items() if s == 'C6'}
    for st in ORDER:
        rows = [r for (s, p), r in R.items() if s == st]
        if not rows: continue
        dep = stt.median(r['depth'] for r in rows); sel = stt.mean(r['sel'] for r in rows)
        rat = [math.log(r['nodes'] / base[p]) for (s, p), r in D8.items() if s == st and p in base and base[p] > 0 and r['nodes'] > 0]
        g = math.exp(stt.mean(rat)) if rat else float('nan')
        S = eb_sum(rows)
        w = []
        for t in range(3):
            reach = sum(v[1] for (tt, d), v in S.items() if tt == t and d >= 1); mv = sum(v[2] for (tt, d), v in S.items() if tt == t and d >= 1)
            w.append(mv / reach if reach else float('nan'))
        bc = sum(v[4] for (t, d), v in S.items() if t > 0 and d >= 2); fc = sum(v[5] for (t, d), v in S.items() if t > 0 and d >= 2)
        cr = []
        for t in (1, 2):
            reach = sum(v[1] for (tt, d), v in S.items() if tt == t and d >= 2); b = sum(v[4] for (tt, d), v in S.items() if tt == t and d >= 2)
            cr.append(b / reach if reach else float('nan'))
        print('%-4s %6.1f %8.1f | %8.2f (%d 局面) | %5.2f %5.2f %5.2f | %.3f | %.3f %.3f' % (st, dep, sel, g, len(rat), w[0], w[1], w[2], fc / bc if bc else float('nan'), cr[0], cr[1]))
def auc(f, lab):
    R = load(f); L = [tuple(map(int, l.split())) for l in open(lab) if l.strip()]
    for st in ORDER:
        bad, good = [], []
        for i, (pid, y) in enumerate(L):
            r = R.get((st, str(i)))
            if not r: continue
            (bad if y else good).append(r['score'])
        if not bad or not good: continue
        a = sum((b > g) + 0.5 * (b == g) for b in bad for g in good) / (len(bad) * len(good))
        print('%-4s AUC %.2f (踏み込み %d、良い手 %d)' % (st, a, len(bad), len(good)))
def games(specs):
    tot = 0.0
    for sp in specs:
        a, b, dirs = sp.split(':', 2)
        sc = []
        for d in dirs.split(','):
            try: G = [json.loads(l) for l in open(d.rstrip('/') + '/games.jsonl') if l.strip()]
            except FileNotFoundError: continue
            for g in G:
                ab = ('rc-%s-' % a) in g['black']; w = g['winner']
                sc.append(0.5 if w in (None, 'draw') else (1.0 if (w == 'black') == ab else 0.0))
        if not sc: continue
        n = len(sc); m = sum(sc) / n; se = stt.pstdev(sc) / math.sqrt(n) if n > 1 else float('nan')
        g = m - 0.5; z = g / se if se else float('nan')
        v = '力が付く' if z >= 2 else '弱くなる' if z <= -2 else '差が見えない' if abs(z) < 1 else '小さい差'
        elo = -400 * math.log10(1 / m - 1) if 0 < m < 1 else float('nan')
        tot += elo if elo == elo else 0
        print('%s 対 %s: %d 局 得点 %.1f%% g %+.1f%% (SE %.1f%%, z %.1f) Elo %+.0f -> %s' % (a, b, n, 100 * m, 100 * g, 100 * se, z, elo, v))
    print('Elo の和 %+.0f' % tot)

if __name__ == '__main__':
    if sys.argv[1] == 'tree': tree(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    elif sys.argv[1] == 'auc': auc(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == 'games': games(sys.argv[2:])
