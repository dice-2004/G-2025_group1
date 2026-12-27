#!/usr/bin/env python3
"""負けの証明の割合: 負けが確かな手の後の局面で、相手の勝ちを N ノードで証明できる割合を版ごとに比べる (THINKING_LOG 16.144)。

  python3 bench/proofrate.py [-n 300000] [-j 2] [--bin engine/build/g2-test] [--pairs FILE] 名前=PARAMS [名前=PARAMS ...]

PARAMS は G2_PARAMS と同じ書き方 (例: cs=1,cs_lm_a=0.5)。空なら既定のまま。最初の版を対照にして、同じ局面どうしの差と SE を出す。
SE は開局ごとのブートストラップ (同じ開局の局面は似ているため)。局面は docs/benchmarks/coefloss_2026-12-27/lost_pairs.jsonl
(既定の G2 が負けた対局から bench/lostpairs.py で作った)。ノード数で止めるので、どの機械でも同じ結果になる。
強さそのものではない。候補を 2〜3 通りに絞るために使い、決めるのは 250 万ノードか 3 秒の対局にする。"""
import argparse, json, os, random, sys
from collections import defaultdict
from multiprocessing import Pool
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'bench', 'eqdepth'))
import eqd

def job(a):
    binary, params, moves, nodes = a
    eqd.G2BIN = binary
    r = eqd.g2_search(moves, nodes=nodes, params=params)
    if not r or r.get('score') is None: return None
    return float(r['score'] >= 29000)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('variants', nargs='+')
    ap.add_argument('-n', '--nodes', type=int, default=300000)
    ap.add_argument('-j', type=int, default=2)
    ap.add_argument('--bin', default=os.path.join(ROOT, 'engine', 'build', 'g2-test'))
    ap.add_argument('--pairs', default=os.path.join(ROOT, 'docs', 'benchmarks', 'coefloss_2026-12-27', 'lost_pairs.jsonl'))
    a = ap.parse_args()
    pos = [json.loads(l) for l in open(a.pairs)]
    vs = [(v.split('=', 1) + [''])[:2] for v in a.variants]
    jobs = [(a.bin, p, [tuple(m) for m in r['bad']], a.nodes) for _, p in vs for r in pos]
    with Pool(a.j) as pl: out = pl.map(job, jobs, chunksize=4)
    res = [out[i * len(pos):(i + 1) * len(pos)] for i in range(len(vs))]
    ok = [i for i in range(len(pos)) if all(r[i] is not None for r in res)]
    grp = defaultdict(list)
    for i in ok: grp[pos[i]['open']].append(i)
    keys, rng = sorted(grp), random.Random(1)
    print('局面 %d (読めなかった局面 %d) ノード %d' % (len(ok), len(pos) - len(ok), a.nodes))
    for (name, _), r in zip(vs, res):
        d = lambda ix: sum(r[i] - res[0][i] for i in ix) / len(ix)
        bs = [d([i for k in (rng.choice(keys) for _ in keys) for i in grp[k]]) for _ in range(500)]
        m = sum(bs) / len(bs); se = (sum((x - m) ** 2 for x in bs) / len(bs)) ** .5
        print('%-16s 証明 %.3f  対照との差 %+.3f (SE %.3f)' % (name, sum(r[i] for i in ok) / len(ok), d(ok), se))

if __name__ == '__main__': main()
