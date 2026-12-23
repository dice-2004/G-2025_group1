#!/usr/bin/env python3
"""16.137 手順 2 の集計: 出発点 (G2 対 sw1) と切り替えた版 (G2 対 sw1') を、同じ開局・同じ G2 の色の升で対にして比べる。
使い方: an2.py BASE.jsonl[,BASE2.jsonl] VAR1.jsonl[,..] [VAR2.jsonl ...]
出力: S0、各版の S_v、対にした差 d = S_v - S0 (と SE)、説明できた割合 f = d / (0.5 - S0) (と SE)。"""
import json, gzip, sys, math, collections
def load(spec):
    G = []
    for p in spec.split(','):
        try: G += [json.loads(l) for l in (gzip.open(p, "rt") if p.endswith(".gz") else open(p)) if l.strip()]
        except FileNotFoundError: pass
    return G
def isg2(name): return name.startswith('g2') or 'pbrain-g2' in name
def cells(G):
    # 升 (開局, G2 が黒か) ごとの得点の平均。同じノード数の対局は機械によらず同じ手順になる (16.137) ので、同じ升の繰り返しは 1 局として数える
    c = {}
    for g in G:
        g2b = isg2(g['black'])
        w = g['winner']
        s = 0.5 if w in (None, 'draw') else (1.0 if (w == 'black') == g2b else 0.0)
        c.setdefault((tuple(map(tuple, g['opening'])), g2b), []).append(s)
    return {k: sum(v) / len(v) for k, v in c.items()}
base = cells(load(sys.argv[1]))
S0 = sum(base.values()) / len(base) if base else float('nan')
print('base: %d cells, S0 = %.1f%%' % (len(base), 100 * S0))
for spec in sys.argv[2:]:
    v = cells(load(spec))
    keys = [k for k in v if k in base]
    if not keys:
        print(spec, 'no paired games'); continue
    d = [v[k] - base[k] for k in keys]
    n = len(d); md = sum(d) / n
    sd = math.sqrt(sum((x - md) ** 2 for x in d) / (n - 1)) if n > 1 else float('nan')
    se = sd / math.sqrt(n)
    Sv = sum(v[k] for k in keys) / n; Sb = sum(base[k] for k in keys) / n
    den = 0.5 - Sb
    byc = {c: [v[k] - base[k] for k in keys if k[1] == c] for c in (True, False)}
    print('%s: paired %d  S_v %.1f%% vs S0(same cells) %.1f%%  d %+.1f%% (SE %.1f%%)  f %.2f (SE %.2f)  black d %+.1f/%d  white d %+.1f/%d' % (
        spec, n, 100 * Sv, 100 * Sb, 100 * md, 100 * se, md / den if den > 0 else float('nan'), se / den if den > 0 else float('nan'),
        sum(byc[True]), len(byc[True]), sum(byc[False]), len(byc[False])))
