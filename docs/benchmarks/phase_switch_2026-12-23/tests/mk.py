import json
D='/home/user/work/wt_e4/docs/benchmarks/phase_switch_2026-12-23/'
def load(a):
    L={}
    for l in open(D+a+'.jsonl'):
        g=json.loads(l); g2b=g['black']==a
        L.setdefault((tuple(map(tuple,g['opening'])),g2b),[]).append(g)
    for v in L.values(): v.sort(key=lambda g:g['id'])
    return L
def res(g,g2b):
    if g['winner'] not in('black','white'): return 0.5
    return 1.0 if (g['winner']=='black')==g2b else 0.0
F=load('ph_lim')
out=open('pairs.tsv','w'); n=0
for arm,col,stones in (('ph_e18',True,18),('ph_e32',False,31)):
    A=load(arm)
    for k,gl in A.items():
      if k[1]!=col or k not in F: continue
      for g,f in zip(gl,F[k]):
        seqs=[]
        for gg in (g,f):
            mv=[list(m) for m in gg['opening']]+gg['moves']
            if len(mv)<=stones: break
            seqs.append(' '.join(f'{x},{y}' for x,y in mv[:stones]))
        if len(seqs)<2: continue
        if seqs[0]==seqs[1]: print('same',k); continue
        out.write(f"{n}\t{'B' if col else 'W'}\t{seqs[0]}\t{seqs[1]}\t{res(g,col)}\t{res(f,col)}\n"); n+=1
print(n)
