import sys,os
from multiprocessing import Pool
sys.path.insert(0,'/home/user/work/wt_e4/bench')
import core_check as cc
kind=sys.argv[1]; N=int(sys.argv[2]); out=sys.argv[3]
have=set()
if os.path.exists(out): have={l.split('\t')[0] for l in open(out)}
L=[l.rstrip('\n').split('\t') for l in open('pos3u.tsv')]
L=[l for l in L if l[0] not in have]
def job(l):
    m,v=cc.ask(kind,cc.mv(l[2]),N); return '%s\t%s\t%s'%(l[0],m,v)
with Pool(2) as p, open(out,'a') as f:
    for r in p.imap_unordered(job,L): f.write(r+'\n'); f.flush()
