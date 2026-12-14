#!/usr/bin/env python3
# 局面 (1 列目 = 手順) を審判 sw1 (Rapfi + G2 の評価式) で読み、手番側から見た値を書く (15.48)
# usage: sw1val.py in.tsv out.tsv  env NODES (既定 2000000), J
import sys, os
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collect
N = int(os.environ.get('NODES', 2000000))
def work(a):
    i, pos = a
    mv = [tuple(map(int, s.split(','))) for s in pos.split()]
    ev, m, nn = collect.rapfi(mv, N)
    return i, ev, m
if __name__ == '__main__':
    L = [l.rstrip('\n').split('\t')[0] for l in open(sys.argv[1]) if l.strip()]
    with Pool(int(os.environ.get('J', 4))) as pl, open(sys.argv[2], 'w') as f:
        for i, ev, m in pl.imap_unordered(work, list(enumerate(L))):
            f.write(f'{i}\t{ev}\t{m}\n'); f.flush()
