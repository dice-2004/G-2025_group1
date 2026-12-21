import sys,json
sys.path.insert(0,'/home/user/diag/tr')
from rpv import rapfi_pv
from multiprocessing import Pool
NODES=int(sys.argv[1]) if len(sys.argv)>1 else 2000000
W='/home/user/rapfi-bin/pbrain-rapfi'
def val(ev):
    if ev is None: return None
    if 'M' in ev: return 30000 if ev.startswith('+') else -30000
    return int(ev)
cache={}
for l in open('/home/user/repo/engine/cache/drops_labels.tsv'):
    p=l.rstrip('\n').split('\t')
    if len(p)<2: continue
    v=p[1].split()[0]
    try: v=int(v)
    except: v=30000 if not v.startswith('-') else -30000
    cache[p[0]]=v
def ev(mv):
    e,pv=rapfi_pv(mv,NODES,wrap=W); return val(e),(pv[0] if pv else None)
def work(item):
    k,g=item
    c=0 if g['black'].startswith('mh10') else 1
    mv=[tuple(x) for x in g['opening']+g['moves']]
    idx=[i for i in range(len(g['opening']),len(mv)) if i%2==c]
    vs=[cache.get(' '.join('%d,%d'%m for m in mv[:i])) for i in idx]
    ok=[j for j,v in enumerate(vs) if v is not None and v>=-250]
    if not ok: return (k,'BW'[c],'none','')
    j=ok[-1]; seen=set(); log=[]
    for step in range(14):
        if j<0 or j>=len(idx) or j in seen: break
        seen.add(j); i=idx[j]
        A,rm=ev(mv[:i]); B,_=ev(mv[:i+1]); B=-B if B is not None else None
        gm=mv[i]; log.append((i+1,A,B,gm,rm))
        if A is None or B is None: break
        if A < -300 or (A-B>=150 and rm==gm): j-=1; continue
        if A-B>=150 and rm!=gm:
            return (k,'BW'[c],'dec',json.dumps({'ply':i+1,'A':A,'B':B,'gm':gm,'rm':rm,'pos':' '.join('%d,%d'%m for m in mv[:i]),'log':log}))
        j+=1
    return (k,'BW'[c],'unclear',json.dumps(log))
U={l.split('\t')[0] for l in open('dec.tsv') if l.split('\t')[2]=='unclear'}
games=[]
for f in ('r1','r2'):
    for l in open(f+'/games.jsonl'):
        g=json.loads(l)
        if g['winner'] in ('black','white') and not g[g['winner']].startswith('mh10') and (f+'#'+str(g['id'])) in U: games.append((f+'#'+str(g['id']),g))
with Pool(4) as p:
    for r in p.imap_unordered(work,games): print('\t'.join(r),flush=True)
