import json,sys,collections
rs={l.split()[0]:int(l.split()[3]) for l in open(sys.argv[2])}
C=collections.Counter(); ab=collections.Counter(); n=0; ranks=[]; extra=[]
for l in open(sys.argv[1]):
    r=json.loads(l)
    g=rs.get(r['idx'],0)
    if g<100 or abs(r['S_deep'])>20000 and abs(r['D_deep'])>20000: continue
    n+=1
    its=r['d_best_by_it']; sw=r['d_switch']
    k=[i for i,(d,m,v) in enumerate(its) if d==sw]
    if k and k[0]>0:
        prev=its[k[0]-1][2]; new=its[k[0]][2]
        C['fail_low' if new<prev else 'fail_high']+=1
    for a,v in r['abl'].items():
        if v==r['D']: ab[a]+=1
    ranks.append(r['D_tr']['root'][-1]['i'] if r.get('D_tr') else -1); extra.append((sw or 0)-r['s_depth'])
print('n',n,dict(C)); print('abl',dict(ab)); print('Drank',sorted(ranks)); print('extra plies',sorted(extra))
