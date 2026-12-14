#!/usr/bin/env python3
# 長い詰みの局面集で、G2 の本体の探索だけ (vct_pct=0,ts_pct=0) の決まったノード数で詰みを見つける数を、探索の値ごとに数える (15.47)
# usage: sweep.py set.txt out.tsv "params1" "params2" ...   ("" = 既定。params は G2_PARAMS の書式 a=1,b=2)   env NODES (既定 4000000), J
import sys, os
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check import g2_mate
N = int(os.environ.get('NODES', 4000000))
def work(a):
    i, pos, p = a
    pp = 'vct_pct=0,ts_pct=0' + (',' + p if p else '')
    return i, p, g2_mate(pos, N, pp)
if __name__ == '__main__':
    L = [l.split('\t')[0] for l in open(sys.argv[1]) if l.strip()]
    jobs = [(i, pos, p) for p in sys.argv[3:] for i, pos in enumerate(L)]
    with Pool(int(os.environ.get('J', 4))) as pl, open(sys.argv[2], 'a') as f:
        for i, p, m in pl.imap_unordered(work, jobs):
            f.write(f'{i}\t{p}\t{m}\n'); f.flush()
