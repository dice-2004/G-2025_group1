import json
D='/home/user/work/wt_e4/docs/benchmarks/phase_switch_2026-12-23/'
def load(a):
    L={}
    for l in open(D+a+'.jsonl'):
        g=json.loads(l); g2b=g['black']==a
        L.setdefault((tuple(map(tuple,g['opening'])),g2b),[]).append(g)
    for v in L.values(): v.sort(key=lambda g:g['id'])
    return L
F=load('ph_lim'); A=load('ph_e18'); out=open('pos3.tsv','w'); seen=set(); n=0
for k,gl in A.items():
  if not k[1] or k not in F: continue
  for g,f in zip(gl,F[k]):
    for grp,gg in (('S',g),('W',f)):
        mv=[list(m) for m in gg['opening']]+gg['moves']
        for s in range(6,19):
            pos=' '.join(f'{x},{y}' for x,y in mv[:s])
            out.write(f'{n}_{s}\t{grp}\t{pos}\n')
    n+=1
