# 木の形の比較の集計 (16.131)。使い方: python3 an.py A.jsonl B.jsonl [...]
import sys,json,math
def load(f):
    D=[json.loads(l) for l in open(f)]
    return [d for d in D if d['SH']]
def agg(D):
    S={}; K={}
    for d in D:
        for p,v in d['SH'].items():
            p=int(p); a=S.setdefault(p,[0.0]*24)
            for i,x in enumerate(v): a[i]+=x
        for k,v in d['KM'].items():
            a=K.setdefault(k,[0.0]*8)
            for i,x in enumerate(v): a[i]+=x
    return S,K
def tot(S,k,lo=1,hi=99): return sum(v[k] for p,v in S.items() if lo<=p<=hi)
def r(a,b): return a/b if b else float('nan')
names=sys.argv[1:]
# 全部の結果がある局面だけを比べる (G2 は即答の局面で読まないことがある)
raw={n:[json.loads(l) for l in open(n)] for n in names}
common=[i for i in range(min(len(v) for v in raw.values())) if all(raw[n][i]['SH'] for n in names)]
R={n:([raw[n][i] for i in common],) for n in names}
rows=[]
def line(lbl,vals,fmt='%.3f'): print('%-44s'%lbl+''.join(('%14s'%(fmt%v)) for v in vals))
print('%-44s'%''+''.join('%14s'%n.split('/')[-1][:13] for n in names))
st={}
for n in names:
    D=R[n][0]; S,K=agg(D); st[n]=(D,S,K)
P=len(names)
line('positions',[len(st[n][0]) for n in names],'%d')
line('interior entries / pos',[tot(st[n][1],0)/len(st[n][0]) for n in names],'%.0f')
line('horizon leaves / pos',[tot(st[n][1],1)/len(st[n][0]) for n in names],'%.0f')
# ply distribution of interior entries
for n in names:
    S=st[n][1]; E=tot(S,0)
    cum=0; q={}
    for p in sorted(S):
        if p<1: continue
        cum+=S[p][0]
        for qq in (0.5,0.9,0.99):
            if qq not in q and cum>=qq*E: q[qq]=p
    st[n]=st[n]+({'mean':sum(p*S[p][0] for p in S if p>=1)/E,'q':q,'leafmean':r(sum(p*S[p][1] for p in S if p>=1),tot(S,1))},)
line('mean ply of interior nodes',[st[n][3]['mean'] for n in names],'%.2f')
line('ply 50/90/99% of interior nodes',[ '%d/%d/%d'%(st[n][3]['q'][0.5],st[n][3]['q'][0.9],st[n][3]['q'][0.99]) for n in names],'%s')
line('mean ply of horizon leaves',[st[n][3]['leafmean'] for n in names],'%.2f')
def frac(k,lbl):
    line(lbl,[r(tot(st[n][1],k),tot(st[n][1],0)) for n in names])
frac(2,'TT cutoff / entries')
line('pruned w/o moves / entries (k3+k15)',[r(tot(st[n][1],3)+tot(st[n][1],15),tot(st[n][1],0)) for n in names])
frac(17,'opp-five forced / entries')
frac(4,'move loop / entries')
line('terminal (rest) / entries',[r(tot(st[n][1],0)-sum(tot(st[n][1],k) for k in (2,3,4,15,17)),tot(st[n][1],0)) for n in names])
line('moves searched / loop node',[r(tot(st[n][1],5),tot(st[n][1],4)) for n in names],'%.2f')
line('fail-high / loop node',[r(tot(st[n][1],6),tot(st[n][1],4)) for n in names])
line('fail-low / loop node',[r(tot(st[n][1],7),tot(st[n][1],4)) for n in names])
line('cut at 1st move / fail-high',[r(tot(st[n][1],13),tot(st[n][1],6)) for n in names])
line('moves searched until cut',[r(tot(st[n][1],14),tot(st[n][1],6)) for n in names],'%.2f')
line('reduced searches / moves searched',[r(tot(st[n][1],8),tot(st[n][1],5)) for n in names])
line('re-search / reduced search',[r(tot(st[n][1],9),tot(st[n][1],8)) for n in names])
line('PV full re-search / pos',[tot(st[n][1],10)/len(st[n][0]) for n in names],'%.1f')
line('revisit same pass / entries',[r(tot(st[n][1],11),tot(st[n][1],0)) for n in names])
line('revisit earlier pass / entries',[r(tot(st[n][1],12),tot(st[n][1],0)) for n in names])
line('singular (skip move) entries / entries',[r(tot(st[n][1],16),tot(st[n][1],0)) for n in names])
print('--- by ply band (1-2,3-4,5-6,7-8,9-12,13+): entries share | TT cut | pruned | moves/loop | fail-high | revisit same | revisit prev')
bands=[(1,2),(3,4),(5,6),(7,8),(9,12),(13,99)]
for lo,hi in bands:
    vals=[]
    for n in names:
        S=st[n][1]; E=tot(S,0)
        e=tot(S,0,lo,hi)
        vals.append('%.2f|%.2f|%.2f|%.1f|%.2f|%.2f|%.2f'%(e/E, r(tot(S,2,lo,hi),e), r(tot(S,3,lo,hi)+tot(S,15,lo,hi),e), r(tot(S,5,lo,hi),tot(S,4,lo,hi)), r(tot(S,6,lo,hi),tot(S,4,lo,hi)), r(tot(S,11,lo,hi),e), r(tot(S,12,lo,hi),e)))
    print('%-8s'%('%d-%d'%(lo,hi))+'  '.join('%40s'%v for v in vals))
print('--- Knuth-Moore type x band: share of entries | TT cut | pruned | loop: fail-high | fail-low | moves/loop')
for t,tn in ((0,'PV'),(1,'CUT'),(2,'ALL')):
    for g in range(6):
        vals=[]
        for n in names:
            K=st[n][2]; E=sum(v[0] for v in K.values()); a=K.get('%d %d'%(t,g),[0]*8)
            vals.append('%.3f|%.2f|%.2f|%.2f|%.2f|%.1f'%(a[0]/E, r(a[1],a[0]), r(a[2],a[0]), r(a[4],a[3]), r(a[5],a[3]), r(a[6],a[3])))
        print('%-8s'%('%s b%d'%(tn,g))+'  '.join('%40s'%v for v in vals))
print('--- iterations: passes/pos | aspiration-repeat nodes share | final(incomplete) pass share | last completed iter share | EBF (median of nodes(d)/nodes(d-1), completed)')
for n in names:
    D=st[n][0]; np_=0; rep=0; fin=0; last=0; tt=0; ebf=[]
    for d in D:
        ps=d['PS']; 
        if not ps: continue
        T=max(1, (ps[-1][1]*1.0)/0.9 if False else None or 0)
        total=None
        # total nodes: G2 c->nodes ~ given budget; use 1e6 for both
        total=1e6
        np_+=len(ps)
        seg=[]
        for i,(dep,nd) in enumerate(ps):
            end=ps[i+1][1] if i+1<len(ps) else total
            seg.append((dep,max(0,end-nd)))
        tt+=total
        fin+=seg[-1][1]
        for i in range(1,len(seg)):
            if seg[i][0]==seg[i-1][0]: rep+=seg[i][1]
        # per-depth nodes (completed depths = all but final depth)
        bydep={}
        for dep,x in seg: bydep[dep]=bydep.get(dep,0)+x
        deps=sorted(bydep)
        if len(deps)>=3:
            last+=bydep[deps[-2]]
            for i in range(len(deps)-3, len(deps)-1):
                if i>=1 and bydep[deps[i-1]]>0: ebf.append(bydep[deps[i]]/bydep[deps[i-1]])
    ebf.sort()
    print('%-14s passes %.1f  asp-repeat %.3f  final %.3f  last-completed %.3f  EBF %.2f'%(n.split('/')[-1][:13], np_/len(D), rep/tt, fin/tt, last/tt, ebf[len(ebf)//2] if ebf else float('nan')))
