import sys, os, json
sys.path.insert(0,'/home/user/work/wt_e4/bench/shallowdeep')
os.environ.setdefault('TR','/home/user/work/wt_e4/engine/build/g2-test-trace')
import an
an.NS=an.ND=3000000; an.MS=5000
an.TR=os.environ['TR']
from multiprocessing import Pool
def job(r):
    gid,ply,m,cls,s1,s2,b=r
    try:
        v,pv,cd=an.child(b,m)
        t=an.trace_line(b,[m]+pv[:14])
        return dict(gid=gid,ply=ply,m=m,cls=cls,s1=s1,s2=s2,cv=v,pv=pv[:15],tr=t)
    except Exception as ex:
        return dict(gid=gid,ply=ply,m=m,cls=cls,error=str(ex)[:200])
rows=[l.rstrip('\n').split('\t') for l in open('fellctl.tsv')]
done=set()
if os.path.exists('cls.jsonl'): done={(d['gid'],d['ply']) for d in map(json.loads,open('cls.jsonl'))}
rows=[r for r in rows if (r[0],r[1]) not in done]
with Pool(int(os.environ.get('J','2'))) as p, open('cls.jsonl','a') as f:
    for d in p.imap_unordered(job,rows): f.write(json.dumps(d)+'\n'); f.flush()
