import sys,collections,math
R=collections.defaultdict(dict)
for l in open(sys.argv[1]):
    i,p,m=l.rstrip('\n').split('\t'); R[p][int(i)]=int(m)
base=R['']
for p in R:
    r=R[p]; up=sum(1 for i in r if r[i] and not base.get(i)); dn=sum(1 for i in r if not r[i] and base.get(i))
    print(f"{p or '(既定)':28s} {sum(r.values()):3d}/{len(r)}  {sum(r.values())-sum(base[i] for i in r):+4d} (+{up} -{dn}, ±{math.sqrt(up+dn):.1f})")
