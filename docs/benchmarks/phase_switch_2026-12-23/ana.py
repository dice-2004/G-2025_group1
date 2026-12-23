import json,sys,statistics as st
B={'ph_e18':18,'ph_l18':18,'ph_e32':32,'ph_l32':32,'ph_full':None,'ph_lim':None}
for arm,N in B.items():
    try: L=[json.loads(l) for l in open(f'{arm}.jsonl')]
    except: continue
    gt=[];ot_pre=[];ot_post=[];plies=[];lossply=[]
    for g in L:
        g2b = g['black']==arm; op=len(g['opening'])
        for i,t in enumerate(g['times']):
            ply=op+i+1; blackmove = ply%2==1
            if blackmove==g2b: gt.append(t)
            elif N: (ot_pre if ply<=N else ot_post).append(t)
        n=op+len(g['moves']); plies.append(n)
        won = (g['winner']=='black')==g2b if g['winner'] in('black','white') else None
        if won is False: lossply.append(n)
    q=lambda a: [sorted(a)[int(len(a)*p)] for p in (.25,.5,.75)] if a else []
    print(arm,len(L),'G2 s/move %.2f'%st.mean(gt),'plies q',q(plies),'loss plies q',q(lossply),
          'opp pre %.2f post %.2f'%(st.mean(ot_pre),st.mean(ot_post)) if N else '')
