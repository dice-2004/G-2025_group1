import csv,json,sys,os
from multiprocessing import Pool
sys.path.insert(0,'/home/user/work/wt_e4/bench'); sys.path.insert(0,'/home/user/work/wt_e4/engine/tests')
import deepjudge as dj
rows=list(csv.DictReader(open('/home/user/work/dj/pilot.tsv'),delimiter='\t'))
G={json.loads(l)['id']:json.loads(l) for l in open('/home/user/work/drops/n10.jsonl')}
def I(x):
    try: return int(x)
    except: return None
items=[]
for r in rows:
    b=I(r['before_10000000'])
    if b is None or not -800<b<800: continue
    if r['move']==r['best_10000000'] or r['move']==r['best_3000000']: continue
    g=G[int(r['id'])]; mv=["%d,%d"%tuple(m) for m in g['opening']+g['moves']]
    i=int(r['ply'])-1; pos=" ".join(mv[:i]); assert mv[i]==r['move']
    items.append((r,pos))
NODES=[3000000,10000000]
cache={}
for n in NODES:
    p='/home/user/work/wt_e4/engine/cache/judge_%d.tsv'%n; c={}
    for l in open(p):
        k,v=l.rstrip('\n').split('\t'); c[k]=v
    cache[n]=c
todo=[]
for r,pos in items:
    k=pos+" "+r['best_10000000']
    for n in NODES:
        if k not in cache[n]: todo.append((n,k))
print('todo',len(todo),file=sys.stderr)
with Pool(4) as pool:
    fs={n:open('/home/user/work/wt_e4/engine/cache/judge_%d.tsv'%n,'a') for n in NODES}
    for (n,k),v in zip(todo,pool.imap(dj.lab,todo)):
        cache[n][k]=v; fs[n].write("%s\t%s\n"%(k,v)); fs[n].flush()
out=open('/home/user/work/dj/pairs.tsv','w')
out.write('id\tply\tmover\tpos\tplayed\tjudge\tplayed_3m\tjudge_3m\tplayed_10m\tjudge_10m\n')
for r,pos in items:
    k=pos+" "+r['best_10000000']; vals=[]
    for n in NODES:
        j=dj.val(cache[n][k].split()[0]); vals.append((r['after_%d'%n], None if j is None else -j))
    out.write('\t'.join([r['id'],r['ply'],r['mover'],pos,r['move'],r['best_10000000'],vals[0][0],str(vals[0][1]),vals[1][0],str(vals[1][1])])+'\n')
