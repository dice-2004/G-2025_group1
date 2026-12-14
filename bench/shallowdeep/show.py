import json,sys
for l in open(sys.argv[1]):
    r=json.loads(l)
    def lastv(t): return t['root'][-1]['v'] if t and t['root'] else None
    st, dt = r.get('S_tr'), r.get('D_tr')
    print(f"#{r['idx']} S {r['S']} D {r['D']} sdep {r['s_depth']} ddep {r['d_depth']} switch {r['d_switch']} | S sh {lastv(st)} deep {r['S_deep']} | D sh {lastv(dt)} deep {r['D_deep']} Drank {dt['root'][-1]['i'] if dt else '?'}")
    print('   its', ' '.join(f"{d}:{m}:{v}" for d,m,v in r['d_best_by_it']))
    for nm in ('S_tr','S_xtr','D_tr','D_xtr'):
        t=r.get(nm)
        if not t: continue
        last=t['steps'][-1] if t['steps'] else {}
        path=' '.join(f"{s['ply']}:{s['k']}" + (f"(i{s['i']},r{s['r']},hm{s['hm']},t{s['t3']}{'f' if s['f'] else ''}{'d' if s['df'] else ''})" if 'i' in s else '') + (f"(s{s.get('searched')},lim{s.get('lim')},hm{s.get('hm')})" if s['k']=='mcp' else '') + (f"(d{s.get('d')})" if s['k'] in ('leaf','tt','fut','end') else '') for s in t['steps'])
        print('   ',nm, 'refu',t['refu'], path)
    print('    abl', ' '.join(k for k,v in r['abl'].items() if v==r['D']))
