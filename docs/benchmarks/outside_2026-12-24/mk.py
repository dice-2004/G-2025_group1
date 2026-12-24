import json
D='/mnt/project-files/novel-search/runs/cur1221m_r3/games.jsonl'
for gi,l in enumerate(open(D)):
    g=json.loads(l); seq=[tuple(p) for p in g['opening']]; mv=[tuple(p) for p in g['moves']]
    names=(g['black'],g['white']); lines=[]
    for i,m in enumerate(mv):
        n=len(seq)
        if names[n%2]!='rapfi': lines.append(' '.join('%d,%d'%p for p in seq)+'\n')
        seq.append(m)
    open('g%03d.in'%gi,'w').writelines(lines)
