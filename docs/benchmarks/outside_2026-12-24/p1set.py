import json,sys
exec(open('/home/user/work/inst.py').read().split('cnt=collections.Counter()')[0])
D='/mnt/project-files/novel-search/runs/cur1221m_r3/games.jsonl'
out=[]
for l in open(D):
    g=json.loads(l); op=[tuple(p) for p in g['opening']]; mv=[tuple(p) for p in g['moves']]; t=g['times']
    names=(g['black'],g['white']); st={}
    seq=list(op)
    for i,p in enumerate(op): st[p]=i%2
    for i,m in enumerate(mv):
        n=len(op)+i; col=n%2
        if names[col]!='rapfi' and t[i]<0.2 and 8<=n+1<=34 and m in fourpt(st,1-col) and i+2<len(mv):
            if not (m in fourpt(st,col)):
                p1=seq+[m]; p2=p1+[mv[i+1]]
                # skip if next G2 turn is itself forced block
                st2=dict(st); st2[m]=col; st2[mv[i+1]]=1-col
                if mv[i+2] not in fourpt(st2,1-col) and t[i+2]>=0.2:
                    out.append((p1,p2,mv[i+1]))
        st[m]=col; seq.append(m)
f=lambda s:' '.join('%d,%d'%p for p in s)
with open('/home/user/work/p1set.tsv','w') as o:
    for p1,p2,r in out: o.write(f(p1)+'\t'+f(p2)+'\t%d,%d\n'%r)
print(len(out))
