import json
D='/home/user/work/wt_e4/docs/benchmarks/phase_switch_2026-12-23/'
def load(a):
    L={}
    for l in open(D+a+'.jsonl'):
        g=json.loads(l); g2b=g['black']==a
        L.setdefault((tuple(map(tuple,g['opening'])),g2b),[]).append(g)
    for v in L.values(): v.sort(key=lambda g:g['id'])
    return L
F=load('ph_lim'); A=load('ph_e18')
out=open('pos2.tsv','w'); n=0
for st in (6,8,10,12,14,16):
    for k,gl in A.items():
      if not k[1] or k not in F: continue
      for j,(g,f) in enumerate(zip(gl,F[k])):
        s=[]
        for gg in (g,f):
            mv=[list(m) for m in gg['opening']]+gg['moves']
            s.append(' '.join(f'{x},{y}' for x,y in mv[:st]))
        if s[0]==s[1]: continue
        pid=f'{st+1}_{n}'; n+=1
        out.write(f'{pid}\tS\t{s[0]}\n{pid}\tW\t{s[1]}\n')
