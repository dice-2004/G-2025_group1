import json,math,sys
L=[l.rstrip('\n').split('\t') for l in open('sep_in.txt')]
ch={e:[l.split()[1] for l in open('sep_%s.txt'%e)] for e in tuple(sys.argv[2:4])}
cache={}
for l in open('/home/user/repo/engine/cache/drops_labels.tsv'):
    p=l.rstrip('\n').split('\t')
    if len(p)<2: continue
    v=p[1].split()[0]
    if 'M' in v: v=20000 if v.startswith('+') else -20000
    else:
        try: v=int(v)
        except: continue
    cache[p[0]]=v
jd=json.load(open('sep_judge.json'))
val=lambda k: cache.get(k, jd.get(k))
TH=int(sys.argv[1]) if len(sys.argv)>1 else 100
def err(e,i):
    r=L[i]; m=ch[e][i]; A=cache.get(r[1]); b=val(r[1]+' '+m)
    if A is None or b is None: return None
    return int(m!=r[3] and A+b>=TH)
rows=[]
for tag in ('G','R','GR'):
    idx=[i for i in range(len(L)) if L[i][0] in tag]
    gs=[(err(sys.argv[2],i),err(sys.argv[3],i)) for i in idx]; gs=[x for x in gs if None not in x]
    n=len(gs); g=sum(a for a,b in gs); s=sum(b for a,b in gs)
    go=sum(a and not b for a,b in gs); so=sum(b and not a for a,b in gs)
    se=math.sqrt(go+so)/n
    print('th%d %-2s n=%d g2 %.3f s1 %.3f diff %+.3f ±%.3f (g2only %d s1only %d)'%(TH,tag,n,g/n,s/n,(g-s)/n,se,go,so))
