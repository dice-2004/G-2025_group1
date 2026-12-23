import statistics as st, collections, random
U={}
for l in open('pos3u.tsv'):
    a=l.rstrip('\n').split('\t'); U[a[2]]=a[0]
def loadv(f,vcol,mcol):
    X={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        try: X[a[0]]=(a[mcol],max(-3000,min(3000,float(a[vcol]))))
        except: pass
    return X
E={'G2_10M':loadv('x_10000000.tsv',3,2),'G2_3M':loadv('x_3000000.tsv',3,2),'sw1_3M':loadv('sw1_3m.tsv',2,1),'cl_3M':loadv('cl_3m.tsv',2,1)}
games=collections.defaultdict(dict)
for l in open('pos3.tsv'):
    pid,grp,pos=l.rstrip('\n').split('\t'); n,s=pid.split('_'); games[(n,grp)][int(s)]=pos
pairs=sorted({n for (n,g) in games})
for name,X in E.items():
    sur={'S':[],'W':[]}; top={'S':[0,0],'W':[0,0]}
    for (n,g),P in games.items():
        for s in range(7,18,2):
            if s not in P or s+1 not in P: continue
            a,b=U[P[s]],U[P[s+1]]
            if a not in X or b not in X: continue
            played=P[s+1].split()[-1]
            sur[g].append(-X[b][1]-X[a][1]); top[g][0]+=X[a][0]==played; top[g][1]+=1
    sd=st.stdev(sur['W']); dm=st.mean(sur['S'])-st.mean(sur['W'])
    print('%-7s surprise S %+.0f W %+.0f  diff %+.0f  sdW %.0f  effect %.2f  top S %d/%d W %d/%d'%(name,st.mean(sur['S']),st.mean(sur['W']),dm,sd,dm/sd,*top['S'],*top['W']))
    row=[]
    for s in range(6,19,2):
        r=[]
        for n in pairs:
            if s in games[(n,'S')] and s in games[(n,'W')]:
                ps,pw=games[(n,'S')][s],games[(n,'W')][s]
                if ps==pw: continue
                a,b=U[ps],U[pw]
                if a in X and b in X:
                    vs,vw=X[a][1],X[b][1]; r.append(1 if vw>vs else .5 if vw==vs else 0)
        row.append('%d:%.2f(%d)'%(s+1,sum(r)/len(r),len(r)) if r else '')
    print('        AUC by ply',' '.join(row))
# bootstrap over pairs: effect(G2) - effect(other)
def eff_by_game(X):
    out={}
    for (n,g),P in games.items():
        v=[]
        for s in range(7,18,2):
            if s in P and s+1 in P:
                a,b=U[P[s]],U[P[s+1]]
                if a in X and b in X: v.append(-X[b][1]-X[a][1])
        out[(n,g)]=v
    return out
EG={k:eff_by_game(X) for k,X in E.items()}
def eff(k,ns):
    S=[x for n in ns for x in EG[k][(n,'S')]]; W=[x for n in ns for x in EG[k][(n,'W')]]
    return (st.mean(S)-st.mean(W))/st.stdev(W)
random.seed(3)
for o in ('sw1_3M','cl_3M','G2_3M'):
    d=[]
    for _ in range(1000):
        ns=[random.choice(pairs) for _ in pairs]; d.append(eff('G2_10M',ns)-eff(o,ns))
    d.sort(); print('G2 effect - %s effect: %.2f [%.2f %.2f]'%(o,eff('G2_10M',pairs)-eff(o,pairs),d[25],d[974]))
for k in E:
    d=sorted(eff(k,[random.choice(pairs) for _ in pairs]) for _ in range(1000)); print(k,'effect CI [%.2f %.2f]'%(d[25],d[974]))
