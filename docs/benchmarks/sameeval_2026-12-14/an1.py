# G2 の負け (同じ評価の Rapfi 相手) で、最初に大きく値を落とした G2 の手を探す。審判 = Rapfi の探索 + G2 の評価式 (sw1)
import sys, json
sys.path.insert(0,'/home/user/repo/bench')
import walkin_collect as wc
from multiprocessing import Pool
wc.RAPFI='/home/user/diag/sw/rb1'
N=int(sys.argv[2]); MIN=300
def scan(g):
    mv=[tuple(m) for m in g['opening']+g['moves']]
    gb=g['black'].startswith('g2'); off=len(g['opening'])
    out=[]
    for i in range(off,len(mv)):
        if (i%2==0)!=gb: continue
        pos=mv[:i]
        ev,rm,nn=wc.rapfi(pos,N)
        if ev is None: continue
        if ev < -2000: break   # すでに負け
        if rm==mv[i]: continue
        va=wc.value_after(mv[:i+1],N)
        if va is None: continue
        if ev-va>=MIN:
            out.append((' '.join('%d,%d'%m for m in pos),'%d,%d'%mv[i],'%d,%d'%rm,ev-va,ev,va,'%d#%d'%(g['id'],i)))
            break
    return out
games=[json.loads(l) for l in open('/home/user/diag/res/%s/games.jsonl'%sys.argv[1])]
lost=[g for g in games if g['winner']!=('black' if g['black'].startswith('g2') else 'white')]
with Pool(int(sys.argv[3]) if len(sys.argv)>3 else 3) as p:
    for r in p.imap_unordered(scan,lost):
        for t in r: print('\t'.join(map(str,t)),flush=True)
