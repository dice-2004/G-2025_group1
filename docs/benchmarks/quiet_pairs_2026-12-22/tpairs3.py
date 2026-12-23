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
random.shuffle(pos_list); print('total',len(pos_list),file=sys.stderr); pos_list=pos_list[:int(sys.argv[1])]; random.seed(20261227)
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
    q=[c[0] for c in cs if int(c[1])<5 and int(c[2])<5]
    if len(q)<8: continue
    cand.append((i,ply,pos,random.sample(q,8)))
def thr(arg):
    pos,m=arg
    o=subprocess.run([TSS,'dfpnopp','renju','100000'],input=pos+" "+m+"\n",capture_output=True,text=True).stdout
    return o.startswith('win')
args=[(pos,m) for i,ply,pos,c in cand for m in c]
with Pool(4) as p: T=p.map(thr,args)
def g1(arg):
    pos,m=arg
    o=subprocess.run([G2T,'timed','renju','20000'],input=pos+" "+m+"\n",capture_output=True,text=True,env=dict(__import__('os').environ,G2_NODES='1000000')).stdout.split()
    return (o[0],int(o[1])) if len(o)>=2 else (None,None)
with Pool(4) as p: GV=p.map(g1,args)
items=[];k=0
for i,ply,pos,c in cand:
    t=T[k:k+8]; gv=GV[k:k+8]; k+=8
    best=None
    for ma,xa,ga in zip(c,t,gv):
        for mb,xb,gb in zip(c,t,gv):
            if xa and not xb and ga[1] is not None and gb[1] is not None:
                d=abs(ga[1]-gb[1])   # values from opponent view, same scale
                if d<300 and (best is None or d<best[0]): best=(d,ma,mb,ga,gb)
    if best: items.append((i,ply,pos,best[1],best[2],best[3],best[4]))
print('positions',len(cand),'pairs',len(items),file=sys.stderr)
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
keys=[pos+" "+m for i,ply,pos,a,b,ga,gb in items for m in (a,b)]
run(3000000,keys); run(10000000,keys)
o=open('/home/user/work/dj/tpairs3.tsv','w'); o.write('id\tply\tpos\tthreat\tquiet\tt_3m\tq_3m\tt_10m\tq_10m\tt_reply\tt_g2\tq_g2\n')
for i,ply,pos,a,b,ga,gb in items:
    o.write('\t'.join(map(str,[i,ply,pos,a,b,mv_val(3000000,pos,a),mv_val(3000000,pos,b),mv_val(10000000,pos,a),mv_val(10000000,pos,b),ga[0],ga[1],gb[1]]))+'\n')
