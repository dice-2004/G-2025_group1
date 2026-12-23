import statistics as st, random, collections, sys
ID={}
for l in open('posall.tsv'):
    a=l.rstrip('\n').split('\t'); ID[a[2]]=a[0]
def loadv(f,vcol,mcol):
    X={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        try: X[a[0]]=(a[mcol],max(-3000,min(3000,float(a[vcol]))))
        except: pass
    return X
E={'G2':loadv('c_3000000.tsv',3,2),'sw1':loadv('s_3000000.tsv',2,1)}
M=[l.rstrip('\n').split('\t') for l in open('moves_all.tsv')]
sur={k:collections.defaultdict(list) for k in E}
for gid,who,ply,b,a in M:
    for k,X in E.items():
        ib,ia=ID[b],ID[a]
        if ib in X and ia in X: sur[k][(gid,who)].append(-X[ia][1]-X[ib][1])
games=sorted({g for g,w,*_ in M})
sd={k:st.stdev([x for v in sur[k].values() for x in v]) for k in E}
def z(k,who,gs): 
    v=[x for g in gs for x in sur[k][(g,who)]]; return st.mean(v)/sd[k], len(v)
for who in ('opp','g2'):
    for k in E: print(who,k,'mean z %.3f n %d'%z(k,who,games),'raw %.0f'%(z(k,who,games)[0]*sd[k]))
    random.seed(1); d=[]
    for _ in range(1000):
        gs=[random.choice(games) for _ in games]; d.append(z('G2',who,gs)[0]-z('sw1',who,gs)[0])
    d.sort(); print(who,'G2 - sw1 %.3f [%.3f %.3f]'%(z('G2',who,games)[0]-z('sw1',who,games)[0],d[25],d[974]))
print('sd',sd)
