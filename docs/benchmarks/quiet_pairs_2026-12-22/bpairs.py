# Threat-vs-quiet pairs: in quiet positions, pick one random quiet candidate that is a threat (VCT if opponent passes) and one that is not; judge both at 3M and 10M.
import csv,json,sys,random,subprocess
from multiprocessing import Pool
sys.path.insert(0,'/home/user/work/wt_e4/bench'); sys.path.insert(0,'/home/user/work/wt_e4/engine/tests')
import deepjudge as dj
random.seed(20261223)
G2T='/home/user/work/wt_e4/engine/build/g2-test'; TSS='/home/user/work/wt_e4/engine/build/g2-tss'
pilot_ids={r['id'] for r in csv.DictReader(open('/home/user/work/dj/pilot.tsv'),delimiter='\t')}
pos_list=[]
for l in open('/home/user/work/drops/n10.jsonl'):
    g=json.loads(l)
    if str(g['id']) in pilot_ids: continue
    mv=["%d,%d"%tuple(m) for m in g['opening']+g['moves']]
    for ply in range(8,min(len(mv),70),6): pos_list.append((str(g['id']),str(ply)," ".join(mv[:ply-1])))
random.shuffle(pos_list); print('total',len(pos_list),file=sys.stderr); pos_list=pos_list[900:900+int(sys.argv[1])]; random.seed(20261228)
out=subprocess.run([G2T,'candfeat','renju'],input="\n".join(p[2] for p in pos_list)+"\n",capture_output=True,text=True).stdout.splitlines()
def root(pos):
    o=subprocess.run([G2T,'timed','renju','20000'],input=pos+"\n",capture_output=True,text=True,env=dict(__import__('os').environ,G2_NODES='1000000')).stdout.split()
    return int(o[1]) if len(o)>=2 else 99999
with Pool(4) as p: RV=p.map(root,[x[2] for x in pos_list])
cand=[]
for (i,ply,pos),line,rv in zip(pos_list,out,RV):
    if abs(rv)>=500: continue
    cs=[t.split(':') for t in line.split()]
    if any(int(c[1])>=11 or int(c[2])>=11 for c in cs): continue
    q=[c[0] for c in cs if int(c[1])<8 and int(c[2])<8]
    if len(q)<6: continue
    cand.append((i,ply,pos,random.sample(q,6)))
NODES=[3000000,10000000]; cache={}
for nn in NODES:
    c={}
    for l in open('/home/user/work/wt_e4/engine/cache/judge_%d.tsv'%nn):
        kk,v=l.rstrip('\n').split('\t'); c[kk]=v
    cache[nn]=c
def run(nn,keys):
    todo=[(nn,kk) for kk in dict.fromkeys(keys) if kk not in cache[nn]]
    print('todo',nn,len(todo),file=sys.stderr)
    f=open('/home/user/work/wt_e4/engine/cache/judge_%d.tsv'%nn,'a')
    with Pool(4) as pool:
        for (x,kk),v in zip(todo,pool.imap(dj.lab,todo)):
            cache[nn][kk]=v; f.write("%s\t%s\n"%(kk,v)); f.flush()
def mv_val(nn,pos,m):
    j=dj.val(cache[nn][pos+" "+m].split()[0]); return None if j is None else -j
run(3000000,[pos+" "+m for i,ply,pos,c in cand for m in c])
items=[]
for i,ply,pos,c in cand:
    v={m:mv_val(3000000,pos,m) for m in c}
    ms=[m for m in c if v[m] is not None and abs(v[m])<15000]
    pr=[(x,y) for x in ms for y in ms if x<y and abs(v[x]-v[y])>400]
    if pr: x,y=random.choice(pr); items.append((i,ply,pos,x,y))
print('big pairs',len(items),file=sys.stderr)
run(10000000,[pos+" "+m for i,ply,pos,x,y in items for m in (x,y)])
o=open('/home/user/work/dj/bpairs.tsv','w'); o.write('id\tply\tpos\ta\tb\ta_3m\tb_3m\ta_10m\tb_10m\n')
for i,ply,pos,a,b in items:
    o.write('\t'.join(map(str,[i,ply,pos,a,b,mv_val(3000000,pos,a),mv_val(3000000,pos,b),mv_val(10000000,pos,a),mv_val(10000000,pos,b)]))+'\n')
