import json,collections,math
C={'fell':collections.Counter(),'ctl':collections.Counter()}; N=collections.Counter(); err=0
for d in map(json.loads,open('cls.jsonl')):
    if 'error' in d or not d.get('tr'): err+=1; continue
    st=d['tr']['steps']; last=st[-1] if st else {'k':'none','ply':0}
    k=last['k']; ply=last['ply']
    if k in ('end','full','forced'): key='read-to-end'
    else:
        side='def' if ply%2==1 else 'att'
        band='1' if ply==1 else '2-3' if ply<=3 else '4+'
        key=f'{k}/{side}/{band}'
    C[d['cls']][key]+=1; N[d['cls']]+=1
keys=sorted(set(C['fell'])|set(C['ctl']),key=lambda k:-(C['fell'][k]+C['ctl'][k]))
print('n fell',N['fell'],'ctl',N['ctl'],'err',err)
for k in keys:
    p1=C['fell'][k]/N['fell']; p2=C['ctl'][k]/N['ctl']
    se=math.sqrt(p1*(1-p1)/N['fell']+p2*(1-p2)/N['ctl'])
    print('%-22s fell %3d (%.2f)  ctl %3d (%.2f)  diff %+.2f se %.2f'%(k,C['fell'][k],p1,C['ctl'][k],p2,p1-p2,se))
# coarser: kind only, side only
for f in (lambda k:k.split('/')[0], lambda k:'/'.join(k.split('/')[:2])):
    A=collections.Counter(); B=collections.Counter()
    for k in keys: A[f(k)]+=C['fell'][k]; B[f(k)]+=C['ctl'][k]
    print(' | '.join('%s %.2f/%.2f'%(k,A[k]/N['fell'],B[k]/N['ctl']) for k in sorted(A|B,key=lambda k:-(A[k]+B[k]))))
