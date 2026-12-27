#!/usr/bin/env python3
"""要因計画の対局から、部分ごとの効きを Elo で出す (THINKING_LOG 16.144)。
  fit.py DIR[,DIR2...] [--boot 400]
升 (開局 × 色) ごとの当たりやすさ (弱い罰則つき) と部分の主効果 (on = 1/2、off = −1/2) のロジスティック回帰。SE は升ごとのブートストラップ。
2 つの部分の組の効きは、主効果に 1 つずつ足して見る。"""
import sys, os, json, gzip, math, itertools, random
import numpy as np
def load(dirs):
    G = {}; names = None
    for d in dirs.split(','):
        cfg = json.load(open(os.path.join(d, 'config.json')))
        f = os.path.join(d, 'games.jsonl')
        for l in (open(f) if os.path.exists(f) else gzip.open(f + '.gz', 'rt')):
            g = json.loads(l); lv = g['levels']
            names = names or (list(lv) if isinstance(lv, dict) else [f['name'] for f in cfg['plan']['factors']])
            x = [float(v) for v in (lv.values() if isinstance(lv, dict) else lv)]
            w = g['winner']; me = g['g2']
            G[(g['cfg'], g['cell'])] = ([0.5 if v > 0 else -0.5 for v in x], g['cell'], 0.5 if w in (None, 'draw') else float(w == me))
    return names, list(G.values())
def fit(X, c, y, lam=0.5):
    nc = c.max() + 1; Z = np.zeros((len(y), nc)); Z[np.arange(len(y)), c] = 1
    A = np.hstack([np.ones((len(y), 1)), X, Z]); P = np.zeros(A.shape[1]); P[1 + X.shape[1]:] = lam
    b = np.zeros(A.shape[1])
    for _ in range(30):
        p = 1 / (1 + np.exp(-A @ b)); H = (A * (p * (1 - p))[:, None]).T @ A + np.diag(P + 1e-9)
        s = np.linalg.solve(H, A.T @ (y - p) - P * b); b += s
        if abs(s).max() < 1e-7: break
    return b[1:1 + X.shape[1]] * 400 / math.log(10)
def run(G, cols, B, seed=1):
    X = np.array([cols(g[0]) for g in G]); cell = np.array([g[1] for g in G]); y = np.array([g[2] for g in G])
    ids = sorted(set(cell)); ix = {k: np.where(cell == k)[0] for k in ids}
    def go(ks):
        r = np.concatenate([ix[k] for k in ks]); c = np.concatenate([[i] * len(ix[k]) for i, k in enumerate(ks)])
        return fit(X[r], c, y[r])
    rng = random.Random(seed); e = go(ids); b = np.array([go([rng.choice(ids) for _ in ids]) for _ in range(B)])
    return e, b
if __name__ == '__main__':
    names, G = load(sys.argv[1]); B = int(sys.argv[sys.argv.index('--boot') + 1]) if '--boot' in sys.argv else 300
    print('局 %d 升 %d 平均得点 %.1f%%' % (len(G), len({g[1] for g in G}), 100 * np.mean([g[2] for g in G])))
    e, b = run(G, lambda x: x, B)
    for n, v, s in zip(names, e, b.std(0)): print('%-6s %+6.0f Elo (SE %3.0f, z %+.1f)' % (n, v, s, v / s))
    t = b.sum(1); print('和     %+6.0f Elo (SE %3.0f)' % (e.sum(), t.std()))
    o = np.argsort(e); d = b[:, o[1]] - b[:, o[0]]; print('1 位 %s と 2 位 %s の差 %.0f (SE %.0f)' % (names[o[0]], names[o[1]], e[o[1]] - e[o[0]], d.std()))
    for i, j in itertools.combinations(range(len(names)), 2):
        e2, b2 = run(G, lambda x: x + [x[i] * x[j] * 2], max(60, B // 4)); s = b2[:, -1].std()
        if abs(e2[-1] / s) >= 1.5: print('組 %s×%s %+5.0f (SE %3.0f, z %+.1f)' % (names[i], names[j], e2[-1], s, e2[-1] / s))
