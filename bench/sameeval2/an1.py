#!/usr/bin/env python3
"""16.137 手順 1 の集計: G2 の得点 (先後別)、終わり方、1 手の平均時間。引数: games.jsonl のパス (複数可、まとめて数える)"""
import json, gzip, sys, math, collections
G = []
for p in sys.argv[1:]:
    try:
        G += [json.loads(l) for l in (gzip.open(p, "rt") if p.endswith(".gz") else open(p)) if l.strip()]
    except FileNotFoundError:
        pass
def isg2(name): return name.startswith('g2') or 'pbrain-g2' in name
sc = collections.defaultdict(float); n = collections.Counter(); reasons = collections.Counter()
tm = collections.defaultdict(list)
for g in G:
    g2b = isg2(g['black'])
    col = 'B' if g2b else 'W'
    w = g['winner']
    s = 0.5 if w in (None, 'draw', 0) else (1.0 if (w == 'black') == g2b else 0.0)
    sc[col] += s; n[col] += 1; reasons[g['reason']] += 1
    times = g.get('times') or []
    for i, t in enumerate(times):
        # times は開局の後の手だけ。開局の石の数が奇数なら最初は白番 (bench/match.py の summarize と同じ)
        side_black = ((len(g['opening']) + i) % 2 == 0)
        who = 'g2' if side_black == g2b else 'op'
        if t is not None: tm[who].append(t)
N = n['B'] + n['W']; S = sc['B'] + sc['W']
if N:
    p = S / N
    print('games %d  G2 score %.1f/%d = %.1f%% (SE %.1f%%)  black %.1f/%d  white %.1f/%d' % (N, S, N, 100*p, 100*math.sqrt(p*(1-p)/N), sc['B'], n['B'], sc['W'], n['W']))
    print('reasons', dict(reasons))
    for k in ('g2', 'op'):
        if tm[k]: print('%s move time mean %.3f s (n %d, max %.2f)' % (k, sum(tm[k])/len(tm[k]), len(tm[k]), max(tm[k])))
