import json, sys
from collections import Counter
d=json.load(open('/home/user/diag/ev/all800.json'))+json.load(open('/home/user/diag/ev/all3200.json'))
DIRS=[(1,0),(0,1),(1,1),(1,-1)]
def comps(stones, minst):
    par={}
    def f(a):
        while par.setdefault(a,a)!=a: par[a]=par[par[a]]; a=par[a]
        return a
    def u(a,b): par[f(a)]=f(b)
    for x in range(15):
        for y in range(15):
            for dx,dy in DIRS:
                cells=[(x+i*dx,y+i*dy) for i in range(5)]
                if not all(0<=a<15 and 0<=b<15 for a,b in cells): continue
                cs=[stones.get(c,0) for c in cells]
                b=cs.count(1); w=cs.count(2)
                if (b>=minst and w==0) or (w>=minst and b==0):
                    for c in cells[1:]: u(cells[0],c)
    roots=Counter(f(c) for c in stones if c in par)
    return [n for n in roots.values()]
for minst in (1,2,3):
    hist=Counter(); big=Counter()
    for x in d:
        mv=[tuple(map(int,m.split(','))) for m in x['pos'].split()]
        st={m:(1 if i%2==0 else 2) for i,m in enumerate(mv)}
        c=comps(st,minst)
        hist[len(c)]+=1; big[sum(1 for n in c if n>=3)]+=1
    print('minst',minst,'components',sorted(hist.items())[:8],'with>=3 stones',sorted(big.items())[:6])
