import json,sys
for d in sys.argv[1:]:
    s=n=to=0; col={'black':[0,0],'white':[0,0]}
    for l in open('/home/user/diag/res/%s/games.jsonl'%d):
        g=json.loads(l)
        me='black' if g['black'] not in ('sw0_n1m','sw0-n1m') else 'white'
        if g['reason']=='timeout': to+=1; continue
        n+=1
        r=1 if g['winner']==me else 0.5 if g['winner'] in (None,'draw') else 0
        s+=r; col[me][0]+=r; col[me][1]+=1
    print(d, '%.1f/%d (%.1f%%)'%(s,n,100*s/max(n,1)), 'B %.1f/%d W %.1f/%d'%(col['black'][0],col['black'][1],col['white'][0],col['white'][1]), 'timeouts',to)
