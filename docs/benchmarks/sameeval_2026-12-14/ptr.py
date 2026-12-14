import sys,re,collections
# usage: ptr.py err.txt [iteration]  -> per path ply summary for an iteration (default: last with N lines)
L=open(sys.argv[1]).read().splitlines()
it=None; data=collections.defaultdict(lambda: collections.defaultdict(list)); last=0
for l in L:
    t=l.split()
    if not t: continue
    if t[0] in('RT','N') and 'it' in t: it=int(t[t.index('it')+1]); last=max(last,it)
    if it is None: continue
    if t[0]=='N':
        ply=int(t[4]); d=int(t[6]); data[it][ply].append(('N',d,int(t[t.index('pv')+1])))
    elif t[0]=='M':
        kv=dict(zip(t[1::2],t[2::2])); data[it][int(kv['ply'])].append(('M',kv['i'],kv['r'],kv['ext'],kv['nd'],kv['mcp'],kv['f'],kv['t'],kv['df']))
    elif t[0] in('P','U','X'):
        ply=int(t[t.index('ply')+1]); data[it][ply].append((t[0],t[1] if t[0]=='X' else ' '.join(t[1:8])))
want=int(sys.argv[2]) if len(sys.argv)>2 else last
D=data[want]
print('iteration',want)
for ply in sorted(D):
    ev=D[ply]; Ns=[e for e in ev if e[0]=='N']; Ms=[e for e in ev if e[0]=='M']
    oth=collections.Counter((e[0],e[1].split()[0] if e[0]!='X' else e[1]) for e in ev if e[0] in 'PUX')
    md=max(e[1] for e in Ns) if Ns else None
    mm=max(Ms,key=lambda e:int(e[4])) if Ms else None
    print(f"ply {ply:2d} visits {len(Ns):3d} maxd {md} pv {sum(e[2] for e in Ns)} | " + (f"move i{mm[1]} r{mm[2]} ext{mm[3]} nd{mm[4]} mcp{mm[5]} f{mm[6]}t{mm[7]}df{mm[8]}" if mm else "no move") + " | " + ' '.join(f"{k[0]}:{k[1]}x{v}" for k,v in oth.items()))
