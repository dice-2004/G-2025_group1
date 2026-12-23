# deep.py in.tsv KIND NODES out.tsv : value (mover view) after good and after bad move, by Rapfi KIND (cl = classical with tables, tl = RAPFI_SWAP=7 tables removed)
import sys,os
from multiprocessing import Pool
sys.path.insert(0,'/home/user/work/wt_e4/bench')
import core_check as cc
cc.ENG['tl']=('/home/user/rapfi-sw1',{'RAPFI_SWAP':'7'},0.15)
K,N=sys.argv[2],int(sys.argv[3])
def job(a):
    tag,i,pos,mv=a
    m,v=cc.ask(K,cc.mv(pos+" "+mv),N)
    return (tag,i,mv,None if v is None else -v)
L=[l.rstrip('\n').split('\t') for l in open(sys.argv[1])]
args=[(t,i,p,g) for t,i,p,g,b in L]+[(t,i,p,b) for t,i,p,g,b in L]
done={}
if os.path.exists(sys.argv[4]):
    for l in open(sys.argv[4]):
        t,i,mv,v=l.rstrip('\n').split('\t'); done[(i,mv)]=v
todo=[a for a in args if (a[1],a[3]) not in done]
print('todo',len(todo),file=sys.stderr)
with open(sys.argv[4],'a') as f, Pool(int(os.environ.get('J','4'))) as p:
    for r in p.imap_unordered(job,todo):
        f.write('\t'.join(map(str,r))+'\n'); f.flush()
