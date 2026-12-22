# build per-move table for mh10 games: gid mover g2col res ply A B drop
import json
cache={}
for l in open('/home/user/repo/engine/cache/drops_labels.tsv'):
    p=l.rstrip('\n').split('\t')
    if len(p)<2: continue
    v=p[1].split()[0]
    if 'M' in v: v=20000 if v.startswith('+') else -20000
    else:
        try: v=int(v)
        except: continue
    cache[p[0]]=v
out=open('moves.tsv','w'); pf=open('pf_in.txt','w')
for f in ('r1','r2'):
    for l in open('/home/user/diag/t10/'+f+'/games.jsonl'):
        g=json.loads(l); gid=f+'#'+str(g['id'])
        g2c=0 if g['black'].startswith('mh10') else 1
        w=g['winner']; res='D' if w not in('black','white') else ('W' if (w=='black')==(g2c==0) else 'L')
        mv=['%d,%d'%tuple(m) for m in g['opening']+g['moves']]
        for i in range(len(g['opening']),len(mv)):
            a=cache.get(' '.join(mv[:i])); b=cache.get(' '.join(mv[:i+1]))
            if a is None or b is None: continue
            B=-b; mover='G' if i%2==g2c else 'R'
            out.write('\t'.join(map(str,[gid,mover,'BW'[g2c],res,i+1,a,B,a-B,mv[i]]))+'\n')
            pf.write(' '.join(mv[:i])+'\t'+mv[i]+'\n')
