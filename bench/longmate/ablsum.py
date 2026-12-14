import sys,collections,math
R=collections.defaultdict(dict)
for l in open(sys.argv[1]):
    i,c,m,ev=l.rstrip('\n').split('\t'); R[c][int(i)]=int(m)
names={'0':'基準','1':'葉の VCF なし','2':'VCF の razoring なし','4':'futility なし','8':'手数の枝刈りなし','16':'方策の削り・刈りなし','32':'singular なし','64':'null move なし','128':'fail-high の削りなし','256':'相手の四への延長なし','512':'LMR なし','2048':'三・受けの手の LMR なし','4096':'三・受けの手の手数の枝刈りなし','8192':'四の LMR なし','16384':'自分の三の LMR なし','32768':'受けの手の LMR なし'}
for sw in ('1','5'):
    base=R.get(f'{sw}:0')
    if not base: continue
    print(f'sw{sw}')
    for c in sorted([c for c in R if c.startswith(sw+':')], key=lambda c:int(c.split(':')[1])):
        r=R[c]; n=len(r); k=sum(r.values())
        up=sum(1 for i in r if r[i] and not base.get(i)); dn=sum(1 for i in r if not r[i] and base.get(i))
        d=k-sum(base[i] for i in r); se=math.sqrt(up+dn)
        print(f"  {c:8s} {names[c.split(':')[1]]:22s} {k:3d}/{n}  diff {d:+4d} (+{up} -{dn}, ±{se:.1f})")
