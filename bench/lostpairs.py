#!/usr/bin/env python3
"""負けの手と良い手の組を対局の記録から作る (THINKING_LOG 16.144、bench/proofrate.py の局面)。

  python3 bench/lostpairs.py OUT DIR[,DIR...] [-n 300] [-j 2]     (DIR は bench/factorial.py run の出力)

既定の側が五で負けた対局を後ろからたどり、「打った手の後は負けが証明できる (NODES ノードの読みで詰み) が、
その前の自分の番の局面では証明できない」境目の手を探す。手が 1 つしか無い局面は飛ばして前へ戻る。
同じ親で NODES ノードの読みが選んだ手を良い手とする (負けが見つからなかっただけで、良いとは証明していない)。
詰みまで 9 手未満の組、良い手が打った手と同じ組、重なった局面は捨てる。"""
import argparse, json, os, random, sys
from multiprocessing import Pool
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'bench', 'eqdepth'))
import eqd
NODES, WIN = 3000000, 29000

def search(moves):
    eqd.G2BIN = os.path.join(ROOT, 'engine', 'build', 'g2-test')
    return eqd.g2_search(moves, nodes=NODES) or {}

def find(g):
    moves, no = [tuple(m) for m in g['opening'] + g['moves']], len(g['opening'])
    me = 0 if g['g2'] == 'white' else 1        # 既定 (相手) の側の手番: 黒なら 0
    lost = None                                # (手数, 詰みまでの手数)
    for p in range(len(moves), no, -1):
        if (p - 1) % 2 != me: continue
        s = search(moves[:p]).get('score')
        if s is None and lost is None: continue
        if s is None or s < WIN: break
        lost = (p, 30000 - s)
    if lost is None: return None
    p, n = lost
    while p > no:                              # 親の局面でも負けが証明できるなら、1 つ前の自分の手がすでに負け
        a = search(moves[:p - 1])
        if a.get('score') is None: return None
        forced = a['nodes'] == 0 and tuple(a['move']) == moves[p - 1]
        if not forced and a['score'] > -WIN:
            if n < 9 or tuple(a['move']) == moves[p - 1]: return None
            return dict(open=g['cell'] // 2, ply=p, mate=n, bad=moves[:p], good=a['move'])
        n = n + 2 if forced else 30000 + a['score'] + 2
        p -= 2
    return None

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('out'); ap.add_argument('dirs')
    ap.add_argument('-n', type=int, default=300); ap.add_argument('-j', type=int, default=2)
    a = ap.parse_args()
    games = [json.loads(l) for d in a.dirs.split(',') for l in open(os.path.join(d, 'games.jsonl'))]
    games = [g for g in games if g['winner'] == g['g2'] and g['reason'] == 'five']
    random.Random(7).shuffle(games)
    seen = set()
    with Pool(a.j) as pl, open(a.out, 'w') as f:
        for r in pl.imap_unordered(find, games[:a.n]):
            if r and str(r['bad']) not in seen:
                seen.add(str(r['bad'])); f.write(json.dumps(r) + '\n'); f.flush()

if __name__ == '__main__': main()
