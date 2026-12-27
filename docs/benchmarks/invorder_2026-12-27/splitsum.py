# split.py の集計: 主効果 (決め直しの形にしたときの負けの証明の割合の変化) と、開局ごとのブートストラップの SE
import sys,json,random;from collections import defaultdict
import gzip
D='docs/benchmarks/'
F=[D+'coefloss_2026-12-27/lost_pairs.jsonl',D+'invorder_2026-12-27/pos/r2_188.jsonl',D+'invorder_2026-12-27/pos/r3_111.jsonl']
pos=[json.loads(l) for f in F for l in open(f)]
grp=defaultdict(list)
for i,p in enumerate(pos): grp[p['open']].append(i)
def go(f,names):
    R=[json.loads(l) for l in gzip.open(f,'rt')]; C=sorted({r['c'] for r in R}); D={(r['c'],r['i']):r for r in R}
    ok=[i for i in range(len(pos)) if all(D.get((c,i),{}).get('u') is not None for c in C)]
    print(f,'局面',len(ok),'組',len(C))
    for N in (300000,1000000):
        y={(c,i):float(D[c,i]['u']>=29000 and D[c,i]['n']<=N) for c in C for i in ok}
        def eff(k): return {i:sum(y[c,i]*(1 if (c[k]=='1' if len(C)>2 else c=='L') else -1) for c in C)/(len(C)/2) for i in ok}
        print(' N',N,'両端', {c:round(sum(y[c,i] for i in ok)/len(ok),3) for c in (C[0],C[-1])})
        for k,n in enumerate(names):
            e=eff(k); g=[[e[i] for i in v if i in e] for v in grp.values()]; g=[x for x in g if x]
            rng=random.Random(1);B=[]
            for _ in range(500):
                s=[x for _ in g for x in rng.choice(g)];B.append(sum(s)/len(s))
            m=sum(B)/500; se=(sum((b-m)**2 for b in B)/500)**.5; d=sum(e.values())/len(e)
            part=[sum(e[i] for i in ok if lo<=i<hi)/max(1,sum(lo<=i<hi for i in ok)) for lo,hi in((0,84),(84,272),(272,999))]
            print('   %-6s %+.3f (SE %.3f) z %+.1f   局面の組ごと %s'%(n,d,se,d/se,' '.join('%+.3f'%p for p in part)))
for f,n in ((D+'invorder_2026-12-27/reads/split_one.jsonl.gz',['L']),(D+'invorder_2026-12-27/reads/split_ord.jsonl.gz','U T R M E'.split()),(D+'invorder_2026-12-27/reads/split_rest.jsonl.gz','EVAL ROOT LEAF EXT5'.split())):
    try: go(f,n)
    except Exception as x: print(f,repr(x))
