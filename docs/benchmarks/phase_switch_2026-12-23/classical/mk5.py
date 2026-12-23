import json,random
L=[json.loads(l) for l in open('/mnt/project-files/novel-search/runs/cur1221m_r3/games.jsonl')]
random.seed(7); G=random.sample(L,60)
have={l.split('\t')[2].rstrip('\n') for l in open('posu.tsv')}
out=open('moves_all.tsv','w'); new=set()
for g in G:
    g2b=g['black']=='cur1221m_r3'; mv=[list(m) for m in g['opening']]+g['moves']
    for ply in range(8,33):
        if ply>len(mv)-1: break
        who='g2' if (ply%2==1)==g2b else 'opp'
        before=' '.join(f'{x},{y}' for x,y in mv[:ply-1]); after=' '.join(f'{x},{y}' for x,y in mv[:ply])
        out.write(f"{g['id']}\t{who}\t{ply}\t{before}\t{after}\n")
        for p in (before,after):
            if p not in have: new.add(p)
open('posx.tsv','w').write(''.join(f'd{i}\tX\t{p}\n' for i,p in enumerate(sorted(new))))
print(len(new))
