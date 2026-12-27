# 同じ升 (開局 × 色) の得点の差: python3 pairg.py A.jsonl.gz B.jsonl.gz [A2 B2 ...]   (own の側の得点。SE は升ごとの差から)
import gzip
import json,sys,math
def L(d):
    D={}
    for l in (gzip.open if d.endswith('.gz') else open)(d,'rt'):
        g=json.loads(l); c='black' if g['black']=='own' else 'white'; D[(str(g['opening']),c)]=.5 if g['winner'] in(None,'draw') else float(g['winner']==c)
    return D
P=[]
for a,b in zip(sys.argv[1::2],sys.argv[2::2]):
    A,B=L(a),L(b); k=sorted(set(A)&set(B)); d=[A[x]-B[x] for x in k]; print(a.split('/')[-1],'%.1f/%d'%(sum(A.values()),len(A)),b.split('/')[-1],'%.1f/%d'%(sum(B.values()),len(B)),'組',len(k),'差 %+.3f'%(sum(d)/max(1,len(d)))); P+=d
    for c in('black','white'): e=[A[x]-B[x] for x in k if x[1]==c]; print('  ',c,'%+.1f / %d'%(sum(e),len(e)))
m=sum(P)/len(P); s=math.sqrt(sum((x-m)**2 for x in P)/len(P)/(len(P)-1)); print('全体 %+.3f SE %.3f z %.2f (%d 組)'%(m,s,m/s,len(P)))
