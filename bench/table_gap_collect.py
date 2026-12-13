#!/usr/bin/env python3
# usage: table_gap_collect.py <局面 tsv (手順 TAB 対局の G2 の手)> all.json cand.json
# 表あり Rapfi・表なし Rapfi の 30 万ノードの手を求め、G2 の手 == 表なしの手 != 表ありの手 の局面で、両方の手の値 (表あり 30 万、value_after) を付ける (設計スレッド 16.90)
import sys, os, json
sys.path.insert(0, '/home/user/repo/bench')
from multiprocessing import Pool
import walkin_collect as wc
def pm(s): return [tuple(map(int,m.split(','))) for m in s.split()]
def q(a):
    pos, kind = a
    if kind=='tl': os.environ['RAPFI_SWAP']='15'; wc.RAPFI='/home/user/rapfi-tl'
    else: os.environ.pop('RAPFI_SWAP',None); wc.RAPFI='/home/user/rapfi-bin'
    try:
        ev,mv,nn=wc.rapfi(pm(pos),300000); return ev,'%d,%d'%mv
    except Exception as e: return None,None
def va(a):
    pos, m = a
    os.environ.pop('RAPFI_SWAP',None); wc.RAPFI='/home/user/rapfi-bin'
    try: return wc.value_after(pm(pos)+[tuple(map(int,m.split(',')))],300000)
    except Exception: return None
rows=[l.rstrip('\n').split('\t') for l in open(sys.argv[1])]
with Pool(4) as pool:
    r=pool.map(q,[(p,k) for p,_ in rows for k in ('rapfi','tl')])
    out=[]
    for i,(p,g) in enumerate(rows):
        (re_,rm),(te,tm)=r[2*i],r[2*i+1]
        out.append(dict(pos=p,g=g,r=rm,t=tm,rev=re_,tev=te))
    json.dump(out,open(sys.argv[2],'w'))
    cand=[o for o in out if o['r'] and o['g']==o['t'] and o['g']!=o['r']]
    vals=pool.map(va,[(o['pos'],m) for o in cand for m in (o['g'],o['r'])])
    for i,o in enumerate(cand): o['vg'],o['vr']=vals[2*i],vals[2*i+1]
    json.dump(cand,open(sys.argv[3],'w'))
print(len(out), 'G==T!=R', len(cand), 'drop>=100', sum(1 for o in cand if o['vg'] is not None and o['vr'] is not None and o['vr']-o['vg']>=100))
