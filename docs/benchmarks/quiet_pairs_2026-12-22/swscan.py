# swscan.py set.tsv NODES out.tsv  -> sw1 (Rapfi search + G2 eval) best move per pair; 1 good, -1 bad, 0 other
import sys
from multiprocessing import Pool
sys.path.insert(0,'/home/user/work/wt_e4/bench')
import core_check as cc
N=int(sys.argv[2])
def job(l):
    i,pos,g,b=l.rstrip('\n').split('\t')
    m,v=cc.ask('sw1',cc.mv(pos),N)
    return "%s\t%s\t%d"%(i,m,1 if m==g else -1 if m==b else 0)
L=open(sys.argv[1]).readlines()
with Pool(int(__import__('os').environ.get('J','2'))) as p: res=p.map(job,L)
open(sys.argv[3],'w').write("\n".join(res)+"\n")
s=[int(r.split('\t')[2]) for r in res]
print(sys.argv[3],'good',s.count(1),'bad',s.count(-1),'other',s.count(0),'net',s.count(1)-s.count(-1))
