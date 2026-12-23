import json,random
L=[json.loads(l) for l in open('/mnt/project-files/novel-search/runs/cur1221m_r3/games.jsonl')]
random.seed(7); G=random.sample(L,60)
mv_out=open('moves.tsv','w'); pos=set()
for g in G:
    g2b=g['black']=='cur1221m_r3'; mv=[list(m) for m in g['opening']]+g['moves']
    for ply in range(8,33):          # ply = 1-based index of the opponent's move
        if (ply%2==1)==g2b: continue  # G2's own move
        if ply>len(mv)-1: break
        before=' '.join(f'{x},{y}' for x,y in mv[:ply-1]); after=' '.join(f'{x},{y}' for x,y in mv[:ply])
        m=f'{mv[ply-1][0]},{mv[ply-1][1]}'
        mv_out.write(f"{g['id']}\t{'B' if g2b else 'W'}\t{ply}\t{m}\t{before}\t{after}\n"); pos.add(before); pos.add(after)
open('posu.tsv','w').write(''.join(f'c{i}\tX\t{p}\n' for i,p in enumerate(sorted(pos))))
print(sum(1 for _ in open('moves.tsv')), len(pos))
