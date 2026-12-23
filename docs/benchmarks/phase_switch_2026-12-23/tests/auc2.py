import sys,random
def load(f):
    V={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        if len(a)<4 or a[3]=='': continue
        V[(a[0],a[1])]=float(a[3])
    return V
V=load(sys.argv[1]); plies=sorted({int(k[0].split('_')[0]) for k in V})
for p in plies:
    r=[]
    for (pid,g) in V:
        if g!='S' or int(pid.split('_')[0])!=p or (pid,'W') not in V: continue
        s,w=V[(pid,'S')],V[(pid,'W')]; r.append(1 if w>s else .5 if w==s else 0)
    random.seed(1); m=sorted(sum(random.choice(r) for _ in r)/len(r) for _ in range(2000))
    print(p,len(r),'%.3f [%.3f %.3f]'%(sum(r)/len(r),m[50],m[1949]))
