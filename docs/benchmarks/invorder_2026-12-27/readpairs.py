# 版 × 局面を N ノードで読み、初めの 2 つの版との差 (SE は開局ごとのブートストラップ) を出す。リポジトリの直下で:
# python3 docs/benchmarks/invorder_2026-12-27/readpairs.py OUT PAIRS ノード数 並列数 名前=PARAMS ...   (環境変数 BIN = g2-test。OUT(.gz も可) にある分は読み直さない)
import sys,json,random,os,gzip;sys.path[:0]=['bench','bench/eqdepth']
import eqd
from collections import defaultdict
from multiprocessing import Pool
def job(a):
    c,p,i,m,n=a; eqd.G2BIN=os.environ.get('BIN','engine/build/g2-test')
    r=eqd.g2_search(m,nodes=n,params=p) or {}
    return dict(c=c,i=i,u=r.get('score'),n=r.get('nodes'),ms=r.get('ms'))
if __name__=='__main__':
    out,pf,n,P=sys.argv[1],sys.argv[2],int(sys.argv[3]),int(sys.argv[4]); V=[v.split('=',1) for v in sys.argv[5:]]
    pos=[json.loads(l) for l in open(pf)]; done={}
    if os.path.exists(out):
        for l in (gzip.open if out.endswith('.gz') else open)(out,'rt'): r=json.loads(l); done[r['c'],r['i']]=r
    J=[(c,p,i,[tuple(x) for x in q['bad']],n) for i,q in enumerate(pos) for c,p in V if (c,i) not in done]
    if J:
      with Pool(P) as pl,open(out,'a') as f:
          for r in pl.imap_unordered(job,J): done[r['c'],r['i']]=r; f.write(json.dumps(r)+'\n'); f.flush()
    C=[c for c,_ in V]; ok=[i for i in range(len(pos)) if all(done[c,i]['u'] is not None for c in C)]
    grp=defaultdict(list)
    for i in ok: grp[pos[i]['open']].append(i)
    keys=sorted(grp); print('局面',len(ok),'開局',len(keys),'ノード',n)
    for N in sorted({min(300000,n),n}):
        y={(c,i):float(done[c,i]['u']>=29000 and done[c,i]['n']<=N) for c in C for i in ok}
        for c in C:
            t=''
            for ref in C[:2]:
                rng=random.Random(1);B=[]
                for _ in range(500):
                    s=[y[c,i]-y[ref,i] for _ in keys for i in grp[rng.choice(keys)]];B.append(sum(s)/len(s))
                mm=sum(B)/500;t+='  対%s %+.3f (%.3f)'%(ref,sum(y[c,i]-y[ref,i] for i in ok)/len(ok),(sum((b-mm)**2 for b in B)/500)**.5)
            print(' %7d %-6s %.3f'%(N,c,sum(y[c,i] for i in ok)/len(ok)),t)
