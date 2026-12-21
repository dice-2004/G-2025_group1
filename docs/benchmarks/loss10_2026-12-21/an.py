import re,sys
N=sys.argv[1]
tags={}
for l in open('/home/user/diag/t10/d62.txt'):
    pos,i,t=l.rstrip('\n').split('\t'); s,g,r=t.split('|')[:3]; tags[i]=(g,r)
cv={}
for l in open('c16.txt'):
    i,g,r,vg,vr=l.split(); cv[i]=(int(vg),int(vr))
rows=[]
for i,(g,r) in tags.items():
    L=open(f'rd{N}_{i.replace("#","_")}.txt').read().splitlines()
    fin=L[-1].split()[0]
    rd=[x.split() for x in L if x.startswith('RD ')]
    # iterations: group by depth, use last depth where rapfi move appears
    ds=sorted(set(int(x[1]) for x in rd))
    D=ds[-1]
    def get(D,m):
        xs=[x for x in rd if int(x[1])==D and x[3]==m]
        return xs[-1] if xs else None
    tot=sum(int(x[5]) for x in rd if int(x[1])==D)
    gr=get(D,r); gg=get(D,fin)
    if gr is None and len(ds)>1: D2=ds[-2]; gr=get(D2,r)
    nr=len(set(x[3] for x in rd if int(x[1])==D))
    vg,vr=cv[i]
    cls='R' if vr>vg+50 else ('G' if vg>vr+50 else '=')
    rows.append((cls,i,D,fin,g,r,gr[2] if gr else '-',gr[4] if gr else '-',int(gr[5]) if gr else 0,int(gg[5]) if gg else 0,tot,nr,vg,vr))
rows.sort()
for x in rows: print(*x)
