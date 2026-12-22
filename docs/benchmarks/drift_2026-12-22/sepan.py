import sys,subprocess,json,os
sys.path.insert(0,'/home/user/diag/tr')
from rpv import rapfi_pv
from multiprocessing import Pool
L=[l.rstrip('\n').split('\t') for l in open('sep_in.txt')]
engs=sys.argv[1:]
ch={e:[l.split()[1] for l in open('sep_%s.txt'%e)] for e in engs}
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
J='sep_judge.json'
jd=json.load(open(J)) if os.path.exists(J) else {}
need=set()
for e in engs:
    for r,m in zip(L,ch[e]):
        k=r[1]+' '+m
        if k not in cache and k not in jd: need.add(k)
def lab(k):
    mv=[tuple(map(int,x.split(','))) for x in k.split()]
    for t in range(3):
        try:
            ev,pv=rapfi_pv(mv,300000,wrap='/home/user/rapfi-bin/pbrain-rapfi')
            if ev is None: continue
            return k,(20000 if ev.startswith('+') else -20000) if 'M' in ev else int(ev)
        except Exception: pass
    return k,None
with Pool(4) as p:
    for k,v in p.imap_unordered(lab,sorted(need)): jd[k]=v
json.dump(jd,open(J,'w'))
def val(k): return cache.get(k, jd.get(k))
# three check via polfeat
def threes(e):
    inp=''.join(r[1]+'\t'+m+'\n' for r,m in zip(L,ch[e]))
    out=subprocess.run(['/home/user/repo/engine/build/g2-test','polfeat','renju'],input=inp,capture_output=True,text=True).stdout
    res={}
    for l in out.splitlines():
        f=l.split()
        if f[6]=='1': res[int(f[0])]=5<=int(f[8])<=7
    return [res.get(i) for i in range(len(L))]  # assumes all chosen moves near
for e in engs:
    th=threes(e)
    for tag in 'ECN':
        n=t3=er=same=bst=0; dsum=0
        for i,(r,m) in enumerate(zip(L,ch[e])):
            if r[0]!=tag: continue
            n+=1; t3+=bool(th[i]); same+=m==r[2]; bst+=m==r[3]
            A=cache.get(r[1]); b=val(r[1]+' '+m)
            if A is not None and b is not None:
                d=A+b  # A - (-b)
                er+= (m!=r[3] and d>=100)
        print(e.ljust(8),tag,'n=%3d three=%.2f err=%.3f same_as_g2game=%.2f judge_best=%.2f'%(n,t3/n,er/n,same/n,bst/n))
