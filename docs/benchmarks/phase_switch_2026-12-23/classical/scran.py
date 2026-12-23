import statistics as st, random, sys
ID={}
for l in open('posu.tsv'):
    a=l.rstrip('\n').split('\t'); ID[a[2]]=a[0]
def lv(f):
    X={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        try: X[a[0]]=max(-3000,min(3000,float(a[3])))
        except: pass
    return X
V={'def':lv('c_3000000.tsv')}
for f in sys.argv[1:]: V[f]=lv(f)
M=[l.rstrip('\n').split('\t') for l in open('moves.tsv')]
keys=[(g,ID[b],ID[a]) for g,c,p,m,b,a in M]
keys=[k for k in keys if all(k[1] in X and k[2] in X for X in V.values())]
games=sorted({k[0] for k in keys})
def sur(X,ks): return [-X[a]-X[b] for g,b,a in ks]
def rates(X,ks):
    s=sur(X,ks); mu=st.mean(s); return sum(x>=300 for x in s)/len(s), sum((x-mu)>=300 for x in s)/len(s)
print('moves',len(keys))
for nm,X in V.items(): print(nm,'rate>=300 %.3f  centered %.3f  mean %.0f'%(*rates(X,keys),st.mean(sur(X,keys))))
random.seed(4)
for nm in sys.argv[1:]:
    d1=[];d2=[]
    for _ in range(1000):
        gs=[random.choice(games) for _ in games]; ks=[k for g in gs for k in keys if k[0]==g]
        r0=rates(V['def'],ks); r1=rates(V[nm],ks); d1.append(r1[0]-r0[0]); d2.append(r1[1]-r0[1])
    d1.sort(); d2.sort()
    print(nm,'weak - default: raw [%.3f %.3f]  centered [%.3f %.3f]'%(d1[25],d1[974],d2[25],d2[974]))
