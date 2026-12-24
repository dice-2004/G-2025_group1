import json,glob,collections,random
D='/mnt/project-files/novel-search/runs/cur1221m_r3/games.jsonl'
ev=[]
for gi,l in enumerate(open(D)):
    try: out=open('g%03d.out'%gi).read().split('\n')
    except: continue
    g=json.loads(l); seq=[tuple(p) for p in g['opening']]; mv=[tuple(p) for p in g['moves']]
    names=(g['black'],g['white']); turns=[]
    for i,m in enumerate(mv):
        n=len(seq)
        if names[n%2]!='rapfi': turns.append((n,i,list(seq)))
        seq.append(m)
    out=[o for o in out if o.strip()]
    if len(out)!=len(turns): continue
    for k in range(len(turns)-1):
        n,i,pos=turns[k]; f=out[k].split(); f2=out[k+1].split()
        if f[5]!='search' or f2[5]!='search': continue
        if i+1>=len(mv): continue
        played=mv[i]; reply=mv[i+1]
        if f[0]!='%d,%d'%played: continue
        pv=f[7:] if len(f)>7 else []
        if len(pv)<2: continue
        v1=int(f[1]); v2=int(f2[1])
        if abs(v1)>=3000 or abs(v2)>=3000: continue
        ply=turns[k+1][0]+1
        if not 7<=ply<=32: continue
        pred = pv[1]=='%d,%d'%reply
        drop=v1-v2
        typ=None
        dx,dy=reply[0]-played[0],reply[1]-played[1]
        a,b=sorted((abs(dx),abs(dy)))
        ev.append(dict(g=gi,ply=ply,pred=pred,drop=drop,pos=' '.join('%d,%d'%p for p in turns[k+1][2]),move=f2[0],typ=(a,b)))
sur=[e for e in ev if not e['pred'] and e['drop']>=150]
prd=[e for e in ev if e['pred']]
print('turns',len(ev),'surprised',len(sur),'predicted',len(prd),'unpred small',len(ev)-len(sur)-len(prd))
json.dump({'sur':sur,'prd':prd,'all':ev},open('ev.json','w'))
# P3 recurrence
tc=collections.Counter(e['typ'] for e in ev if not e['pred'])
tot=sum(tc.values())
bygame=collections.defaultdict(list)
for e in sur: bygame[e['g']].append(e)
hit=0;exp=0;n=0
for g,L in bygame.items():
    L.sort(key=lambda e:e['ply'])
    for j in range(1,len(L)):
        prev=set(e['typ'] for e in L[:j])
        n+=1; hit+= L[j]['typ'] in prev
        exp+= sum(tc[t] for t in prev)/tot
print('P3: later surprise events',n,'match earlier type',hit,'expected',round(exp,1))
