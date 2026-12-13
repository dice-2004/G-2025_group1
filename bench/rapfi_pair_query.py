#!/usr/bin/env python3
# 表あり Rapfi (rapfi-bin) と表なし Rapfi (rapfi-tl, RAPFI_SWAP=15) の手と値を並べる (設計スレッド 16.90)
# usage: rq.py nodes "moves" ["moves" ...]  -> per position: rapfi(tables) ev/move, tl ev/move (side to move)
import sys, os
sys.path.insert(0, '/home/user/repo/bench')
from multiprocessing import Pool
import walkin_collect as wc
def pm(s): return [tuple(map(int,m.split(','))) for m in s.split()]
def q(a):
    pos, kind, nodes = a
    if kind=='tl': os.environ['RAPFI_SWAP']='15'; wc.RAPFI='/home/user/rapfi-tl'
    else: os.environ.pop('RAPFI_SWAP',None); wc.RAPFI='/home/user/rapfi-bin'
    ev,mv,nn=wc.rapfi(pm(pos),nodes); return ev,'%d,%d'%mv
if __name__=='__main__':
    n=int(sys.argv[1]); ps=sys.argv[2:]
    if len(ps)==1 and os.path.exists(ps[0]): ps=[l.strip() for l in open(ps[0]) if l.strip()]
    jobs=[(p,k,n) for p in ps for k in ('rapfi','tl')]
    with Pool(4) as pool: r=pool.map(q,jobs)
    for i,p in enumerate(ps):
        a,b=r[2*i],r[2*i+1]
        print(f"{len(p.split()):3d} rapfi {a[0]:6} {a[1]:6} tl {b[0]:6} {b[1]:6} | {p.split()[-1] if p else ''}")
