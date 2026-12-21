import sys,collections
N=15
D=[(1,0),(0,1),(1,1),(1,-1)]
def board(pos):
    b={}
    for i,m in enumerate(pos.split()):
        x,y=map(int,m.split(',')); b[(x,y)]=i%2   # 0 black 1 white
    return b
def at(b,x,y):
    if not(0<=x<N and 0<=y<N): return 'X'
    return b.get((x,y),'.')
def lines(b,q,s):
    # returns (fours, open threes) made by s at q
    x0,y0=q; f=t=0
    for dx,dy in D:
        # five-windows through q
        best4=False
        for k in range(-4,1):
            cells=[(x0+(k+j)*dx,y0+(k+j)*dy) for j in range(5)]
            vals=[s if c==q else at(b,*c) for c in cells]
            if 'X' in vals or (1-s) in vals: continue
            if vals.count(s)==4: best4=True
        if best4: f+=1; continue
        three=False
        for k in range(-4,0):
            cells=[(x0+(k+j)*dx,y0+(k+j)*dy) for j in range(6)]
            if q not in cells[1:5]: continue
            vals=[s if c==q else at(b,*c) for c in cells]
            if vals[0]!='.' or vals[5]!='.': continue
            inner=vals[1:5]
            if (1-s) in inner or 'X' in inner: continue
            if inner.count(s)==3: three=True
        if three: t+=1
    return f,t
def kind(pos,mv):
    b=board(pos); s=len(pos.split())%2; q=tuple(map(int,mv.split(',')))
    f,t=lines(b,q,s); of,ot=lines(b,q,1-s)
    if f and t: return 'F4T3'
    if f: return 'F4' if not (of or ot) else 'F4def'
    if of: return 'blk4'
    if t: return 'T3' if not ot else 'T3def'
    if ot: return 'blk3'
    return 'quiet'
if __name__=='__main__':
    c=collections.Counter(); pair=collections.Counter()
    for l in open(sys.argv[1]):
        p=l.rstrip('\n').split('\t')
        pos,gm,rm=p[0],p[1],p[2]; col=p[8]; ply=int(p[7])
        kg=kind(pos,gm); kr=kind(pos,rm)
        pair[(kg,kr)]+=1; c[(col,kg)]+=1
    print('G2 move kind by color',sorted(c.items()))
    for k,v in pair.most_common(): print(k,v)
