import json,sys,collections
rs={l.split()[0]:int(l.split()[3]) for l in open(sys.argv[2])} if len(sys.argv)>2 else {}
rows=[json.loads(l) for l in open(sys.argv[1])]
C=collections.Counter(); out=[]
for r in rows:
    if 'error' in r: print('ERR',r['idx']); continue
    gain=rs.get(r['idx'])
    st,dt=r.get('S_tr'),r.get('D_tr')
    if not st or not dt: continue
    ssh,dsh=st['root'][-1]['v'],dt['root'][-1]['v']
    dS,dD=r['S_deep']-ssh, r['D_deep']-dsh
    if abs(r['S_deep'])>20000 or abs(r['D_deep'])>20000: side='mate'
    else: side='S_fall' if -dS>dD else 'D_rise'
    line = st if side=='S_fall' else (r.get('D_xtr') or dt)
    if side=='mate': line = st if r['S_deep']<-20000 else (r.get('D_xtr') or dt)
    ev=None
    for s in line['steps']:
        if s['k'] not in ('full','forced'): ev=s; break
    if ev is None: ev={'k':'allfull','ply':len(line['steps'])}
    k=ev['k']
    if k=='lmr':
        typ='four' if ev['f'] else 'three' if ev['t3'] else 'defend' if ev['df'] else 'quiet'
        k=f"lmr_{typ}"+('_HN' if ev['hm']>=0 and ev['searched']>=ev['hm'] else '')
    drank=dt['root'][-1]['i']
    extra=(r['d_switch'] or 0)-r['s_depth']
    abl=[a.split('=')[0] for a,v in r['abl'].items() if v==r['D']]
    out.append((r['idx'],gain,side,k,ev.get('ply'),ev.get('i'),ev.get('r'),drank,extra,abl))
    big = gain is not None and gain>=100
    C[('big' if big else 'small',side,k)]+=1
for o in sorted(out,key=lambda o:-(o[1] or 0)): print(*o)
print()
for k,v in sorted(C.items()): print(k,v)
