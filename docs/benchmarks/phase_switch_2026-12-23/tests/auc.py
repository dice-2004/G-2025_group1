import sys,random
def load(f):
    V={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        if len(a)<4 or a[3]=='': continue
        V[(int(a[0]),a[1])]=float(a[3])
    return V
P={int(l.split('\t')[0]):l.split('\t')[1] for l in open('pairs.tsv')}
def pa(V,col=None):
    r=[]
    for i,c in P.items():
        if col and c!=col: continue
        if (i,'S') in V and (i,'W') in V:
            s,w=V[(i,'S')],V[(i,'W')]; r.append(1 if w>s else .5 if w==s else 0)
    return r
def ci(r,B=2000):
    random.seed(1); m=[sum(random.choice(r) for _ in r)/len(r) for _ in range(B)]; m.sort()
    return sum(r)/len(r),m[int(B*.025)],m[int(B*.975)]
for f in sys.argv[1:]:
    V=load(f)
    for col in (None,'B','W'):
        r=pa(V,col)
        if r: print(f,col or 'all',len(r),'%.3f [%.3f %.3f]'%ci(r))
