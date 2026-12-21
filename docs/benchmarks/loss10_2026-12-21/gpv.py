import sys
sys.path.insert(0,'/home/user/diag/tr')
from rpv import rapfi_pv
from multiprocessing import Pool
tags={}
for l in open('/home/user/diag/t10/d62.txt'):
    pos,i,t=l.rstrip('\n').split('\t'); s,g,r=t.split('|')[:3]; tags[i]=(pos,g,r)
ids=[l.split()[1] for l in open('a16.txt') if l.split()[0] in sys.argv[2:]]
def w(i):
    pos,g,r=tags[i]
    mv=[tuple(map(int,x.split(','))) for x in pos.split()]+[tuple(map(int,g.split(',')))]
    ev,pv=rapfi_pv(mv,int(sys.argv[1]),wrap='/home/user/rapfi-bin/pbrain-rapfi')
    return i,ev,' '.join('%d,%d'%p for p in pv)
with Pool(4) as p:
    for x in p.imap(w,ids): print('\t'.join(map(str,x)),flush=True)
