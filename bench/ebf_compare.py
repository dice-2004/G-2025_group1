# 節点の種類 (PV/cut/all) x 残りの深さごとの分岐数: G2 (make rdump) 対 Rapfi (ローカル改造版 RAPFI_EBDUMP、リポジトリ外)。usage: ebf_compare.py tsv N_g2 N_rapfi abl [g2params] > json (THINKING_LOG 16.55)
import sys, os, json
sys.path.insert(0,'/home/user/repo/bench')
from multiprocessing import Pool
import root_order as ro
tsv,NG,NR,ABL=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),sys.argv[4]
GP=sys.argv[5] if len(sys.argv)>5 else ''
GP='vct_pct=0,ts_pct=0'+(','+GP if GP else '')
def eb(lines):
    a={}
    for l in lines:
        f=l.split()
        if f and f[0]=='EB':
            k=(int(f[1]),int(f[2])); v=list(map(float,f[3:9]))
            a[k]=[x+y for x,y in zip(a.get(k,[0]*6),v)]
    return a
def iters(lines):
    d=ro.parse(lines); return {int(k):d[k+0.5] for k in d if isinstance(k,int)}
def job(pos):
    os.environ['RAPFI_SWAP']='15'; os.environ['RAPFI_ABL']=ABL; os.environ['RAPFI_EBDUMP']='1'
    gm,gl=ro.g2((pos,NG,GP)); rm,rl=ro.rapfi((pos,NR))
    return {'g2':{str(k):v for k,v in eb(gl).items()},'rp':{str(k):v for k,v in eb(rl).items()},'gi':iters(gl),'ri':iters(rl)}
rows=[l.split('\t')[0] for l in open(tsv) if l.strip()]
with Pool(int(os.environ.get('J','4'))) as p: res=p.map(job,rows)
json.dump(res,sys.stdout)
