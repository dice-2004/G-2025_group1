#!/usr/bin/env python3
# 「根で選んだ手を、相手の手番で細い読み (案 ME) で確かめ、相手の詰みが見つかれば外す」の上限見積もり (15.48)
#   局面 (相手 = 詰ませる側の手番) を G2 の本体の探索だけで読み、手番側の詰みを見つけるか。
#   根が一本道 (block-five / only-move) なら、その手を打って続きを読む (g2-test timed は一本道の局面を読まずに返すため)。
# usage: mecheck.py in.tsv out.tsv  (in: 1 列目 = 手順、相手の手番)   env NODES (既定 "250000,1000000,4000000"), PARAMS (既定 ME), J, VERIFY (=1 なら主張を sw1 200 万で確かめる)
import sys, os, re, subprocess
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
G2 = os.environ.get('G2TEST', '/home/user/work/bin/g2t-me')
# rs_rl は 15.89 で engine/ から消した。この道具は消す直前のコミット 289b171 の g2-test で動かす
ME = 'vct_pct=0,ts_pct=0,rs_rl=1,rs_mcpf=1,rs_mcx=1'
SETS = {'me': ME, 'def': 'vct_pct=0,ts_pct=0'}

def run1(pos, nodes, params):
    env = dict(os.environ, G2_NODES=str(nodes), G2_VERBOSE='1', G2_PARAMS=params)
    r = subprocess.run([G2, 'timed', 'renju', '3000', '1'], input=pos + '\n', capture_output=True, text=True, env=env, timeout=600)
    sc = [int(m.group(2)) for m in (re.match(r'depth\s+(\d+).*?score\s+(-?\d+)', l) for l in r.stderr.splitlines()) if m]
    f = r.stdout.strip().split()
    return f[0], int(f[1]), f[-1], sc

def mate(pos, nodes, params):
    """1: 手番側 (最初の局面の) が詰みを見つけた, -1: 手番側が詰まされる, 0: どちらでもない"""
    sign, mv = 1, pos.split()
    for _ in range(8):
        m, v, why, sc = run1(' '.join(mv), nodes, params)
        if why in ('block-five', 'only-move'):
            mv.append(m); sign = -sign; continue
        if v > 29000 or any(x > 29000 for x in sc): return sign
        return sign if v > 29000 else -sign if v < -29000 else 0
    return 0

def work(a):
    i, pos, nodes, tag = a
    return i, tag, nodes, mate(pos, nodes, SETS[tag])

if __name__ == '__main__':
    L = [l.rstrip('\n').split('\t')[0] for l in open(sys.argv[1]) if l.strip() and not l.startswith('#')]
    NS = [int(x) for x in os.environ.get('NODES', '250000,1000000,4000000').split(',')]
    TAGS = os.environ.get('TAGS', 'me').split(',')
    jobs = [(i, p, n, t) for t in TAGS for n in NS for i, p in enumerate(L)]
    with Pool(int(os.environ.get('J', 4))) as pl, open(sys.argv[2], 'a') as f:
        for i, t, n, m in pl.imap_unordered(work, jobs):
            f.write(f'{i}\t{t}\t{n}\t{m}\n'); f.flush()
