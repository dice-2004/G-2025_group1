#!/usr/bin/env python3
# usage: ABL=<RAPFI_ABL のビット> python3 bench/early_rapfi.py <局面 tsv (white_early_probe の形)> <Rapfi のディレクトリ> <RAPFI_SWAP (空 = 表あり)> <ノード数> > out.tsv
# 序盤の形勢の悪手の局面を、Rapfi の変種にノード数を決めて解かせ、手の損を古典 Rapfi 30 万で測る
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from multiprocessing import Pool
import walkin_collect as wc
rows=[l.rstrip('\n').split('\t') for l in open(sys.argv[1]) if l.strip()]
d, swap, nodes = sys.argv[2], sys.argv[3], int(sys.argv[4])
def pm(s): return [tuple(map(int,m.split(','))) for m in s.split()]
def play(r):
    os.environ['RAPFI_ABL']=os.environ.get('ABL','0')
    if swap: os.environ['RAPFI_SWAP']=swap
    else: os.environ.pop('RAPFI_SWAP',None)
    wc.RAPFI=d
    ev,mv,nn=wc.rapfi(pm(r[0]),nodes)
    return mv
def lab(mv):
    os.environ.pop('RAPFI_SWAP',None); wc.RAPFI='/home/user/rapfi-bin'
    ev,_,_=wc.rapfi(mv,300000); return ev
with Pool(4) as p:
    moves=p.map(play,rows)
    need=[pm(r[0])+[m] for r,m in zip(rows,moves)]
    evs=p.map(lab,need)
tot=0; ok=0
for r,m,e in zip(rows,moves,evs):
    s='%d,%d'%m
    loss=0 if s==r[2] else int(r[3])+max(-20000,min(20000,e))
    tot+=min(loss,2000); ok+= loss<100
    print('\t'.join([r[0],s,str(loss),r[-1]]))
print('n',len(rows),'loss<100',ok,'mean',tot/len(rows),file=sys.stderr)
