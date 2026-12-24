import json,sys,collections
D=sys.argv[1] if len(sys.argv)>1 else ""
def fourpt(st,col):
    pts=set()
    for (x,y),c in st.items():
        if c!=col: continue
        for dx,dy in((1,0),(0,1),(1,1),(1,-1)):
            for s in range(-4,1):
                cells=[(x+(s+k)*dx,y+(s+k)*dy) for k in range(5)]
                if any(not(0<=a<15 and 0<=b<15) for a,b in cells): continue
                v=[st.get(p) for p in cells]
                if v.count(col)==4 and v.count(None)==1: pts.add(cells[v.index(None)])
    return pts
cnt=collections.Counter()
for l in open(D):
    g=json.loads(l); op=[tuple(p) for p in g['opening']]; mv=[tuple(p) for p in g['moves']]; t=g['times']
    names=(g['black'],g['white']); st={}
    for i,p in enumerate(op): st[p]=i%2
    for i,m in enumerate(mv):
        n=len(op)+i; col=n%2; eng=names[col]
        if eng!='rapfi':
            ply=n+1
            ph='early' if ply<=32 else 'late'
            blk = m in fourpt(st,1-col)
            win = m in fourpt(st,col)
            kind='win' if win else 'block' if blk else 'other'
            cnt[(ph,kind,t[i]<0.2)]+=1
            if kind=="other" and t[i]<0.2 and ply<=32: cnt[("oply",ply)]+=1
        st[m]=col
for k in sorted(cnt): print(k,cnt[k])
