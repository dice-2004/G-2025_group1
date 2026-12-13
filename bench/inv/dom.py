import sys; K=int(sys.argv[1])
import json
from collections import Counter
d=json.load(open('/home/user/diag/ev/all800.json'))+json.load(open('/home/user/diag/ev/all3200.json'))
DIRS=[(1,0),(0,1),(1,1),(1,-1)]
WIN=[]
for x in range(15):
    for y in range(15):
        for dx,dy in DIRS:
            c=[(x+i*dx,y+i*dy) for i in range(5)]
            if all(0<=a<15 and 0<=b<15 for a,b in c): WIN.append(c)
tot=Counter()
for x in d:
    mv=[tuple(map(int,m.split(','))) for m in x['pos'].split()]
    st={m:(1 if i%2==0 else 2) for i,m in enumerate(mv)}
    W={}
    for wi,c in enumerate(WIN):
        cs=[st.get(p,0) for p in c]
        if 1 in cs and 2 in cs: continue   # dead for both
        if max(cs.count(1),cs.count(2))<K: continue
        for p in c:
            if p not in st: W.setdefault(p,set()).add(wi)
    near=[(a,b) for a in range(15) for b in range(15) if (a,b) not in st and any((a+i,b+j) in st for i in range(-2,3) for j in range(-2,3))]
    nearW=near
    dead=[q for q in near if not W.get(q)]
    dom=[]
    for q in near:
        Wq=W.get(q,set())
        if not Wq: continue
        for p in near:
            if p!=q and Wq < W.get(p,set()): dom.append(q); break
    tot['pos']+=1; tot['near']+=len(near); tot['dead']+=len(dead); tot['dom']+=len(dom)
    r=tuple(map(int,x['r'].split(','))) if x['r'] else None; g=tuple(map(int,x['g'].split(',')))
    tot['r_dom']+= r in dom; tot['g_dom']+= g in dom; tot['r_dead']+=r in dead; tot['g_dead']+=g in dead
print(tot, 'dom frac %.3f dead frac %.3f'%(tot['dom']/tot['near'],tot['dead']/tot['near']))
