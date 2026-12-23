# Unbiased quiet pairs: random quiet candidates (not related to the played move), judged by classical Rapfi 3M then 10M.
import csv,json,sys,random,subprocess
from multiprocessing import Pool
sys.path.insert(0,'/home/user/work/wt_e4/bench'); sys.path.insert(0,'/home/user/work/wt_e4/engine/tests')
import deepjudge as dj
random.seed(20261223)
G2T='/home/user/work/wt_e4/engine/build/g2-test'
rows=list(csv.DictReader(open('/home/user/work/dj/pilot.tsv'),delimiter='\t'))
G={json.loads(l)['id']:json.loads(l) for l in open('/home/user/work/drops/n10.jsonl')}
def I(x):
    try: return int(x)
    except: return None
pos_list=[]
for r in rows:
    b=I(r['before_10000000'])
    if b is None or not -800<b<800 or int(r['ply'])<8: continue
    g=G[int(r['id'])]; mv=["%d,%d"%tuple(m) for m in g['opening']+g['moves']]
    pos_list.append((r['id'],r['ply']," ".join(mv[:int(r['ply'])-1])))
random.shuffle(pos_list); pos_list=pos_list[320:320+int(sys.argv[1])]; random.seed(20261224)
inp="\n".join(p[2] for p in pos_list)+"\n"
out=subprocess.run([G2T,'candfeat','renju'],input=inp,capture_output=True,text=True).stdout.splitlines()
items=[]
for (i,ply,pos),line in zip(pos_list,out):
    cs=[t.split(':') for t in line.split()]
    if any(int(c[1])>=11 or int(c[2])>=11 for c in cs): continue   # forced or won position
    q=[c[0] for c in cs if int(c[1])<5 and int(c[2])<5]
    if len(q)<6: continue
    items.append((i,ply,pos,random.sample(q,6)))
print('positions',len(items),file=sys.stderr)
NODES=[3000000,10000000]
cache={}
for n in NODES:
    c={}
    for l in open('/home/user/work/wt_e4/engine/cache/judge_%d.tsv'%n):
        k,v=l.rstrip('\n').split('\t'); c[k]=v
    cache[n]=c
def run(n,keys):
    todo=[(n,k) for k in dict.fromkeys(keys) if k not in cache[n]]
    print('todo',n,len(todo),file=sys.stderr)
    f=open('/home/user/work/wt_e4/engine/cache/judge_%d.tsv'%n,'a')
    with Pool(4) as pool:
        for (nn,k),v in zip(todo,pool.imap(dj.lab,todo)):
            cache[n][k]=v; f.write("%s\t%s\n"%(k,v)); f.flush()
def mv_val(n,pos,m):   # value for the mover
    j=dj.val(cache[n][pos+" "+m].split()[0]); return None if j is None else -j
run(3000000,[pos+" "+m for i,ply,pos,c in items for m in c])
sel=[]
for i,ply,pos,c in items:
    v={m:mv_val(3000000,pos,m) for m in c}
    pr=[(a,b) for a in c for b in c if a<b and v[a] is not None and v[b] is not None and 50<=abs(v[a]-v[b])<=400]
    if pr: a,b=random.choice(pr); sel.append((i,ply,pos,a,b))
print('pairs in band',len(sel),file=sys.stderr)
run(10000000,[pos+" "+m for i,ply,pos,a,b in sel for m in (a,b)])
o=open('/home/user/work/dj/upairs2.tsv','w'); o.write('id\tply\tpos\ta\tb\ta_3m\tb_3m\ta_10m\tb_10m\n')
for i,ply,pos,a,b in sel:
    o.write('\t'.join(map(str,[i,ply,pos,a,b,mv_val(3000000,pos,a),mv_val(3000000,pos,b),mv_val(10000000,pos,a),mv_val(10000000,pos,b)]))+'\n')
