import subprocess,collections
exec(open('an3.py').read().split("S=collections")[0])
best=best
rows=[]
for i,m in enumerate(M):
    if i not in F: continue
    gid,mover,col,res,ply,A,B,dr,mv=m; A=int(A);B=int(B);ply=int(ply)
    if abs(A)>=1500 or B<-15000 or res=='D': continue
    a,d=F[i]
    if typ(a,d)!='three': continue
    bm=best.get(pos[i]); 
    if not bm: continue
    st=set(tuple(map(int,x.split(','))) for x in (pos[i]+' '+mv).split())
    x,y=map(int,mv.split(','))
    tgt=None
    for dx in (-1,0,1):
        for dy in (-1,0,1):
            c=(x+dx,y+dy)
            if c not in st and 0<=c[0]<15 and 0<=c[1]<15: tgt=c; break
        if tgt: break
    if tgt is None: continue
    side='los' if (mover=='G')==(res=='L') else 'win'
    rows.append((i,mover,side,'op' if ply<=30 else 'mid',mv!=bm and A-B>=100,pos[i]+' '+mv,'%d,%d'%tgt))
inp=''.join(r[5]+'\t'+r[6]+'\n' for r in rows)
out=subprocess.run(['/home/user/repo/engine/build/g2-test','polfeat','renju'],input=inp,capture_output=True,text=True).stdout
blk=collections.defaultdict(list)
for l in out.splitlines():
    f=l.split(); 
    if int(f[9])>=11: blk[int(f[0])].append(int(f[8]))   # opponent(me here)'s own P4 at mover's flex4/five points
S=collections.defaultdict(lambda:[0,0])
for k,r in enumerate(rows):
    b=blk.get(k,[])
    build = max(b) if b else -1
    cls = 'noblk' if not b else ('blkbuild' if build>=2 else 'blkplain')   # >= BLOCK3
    s=S[(r[1],r[3],cls)]; s[0]+=1; s[1]+=r[4]
for mv in 'GR':
  for ph in ('op','mid'):
    for cls in ('blkbuild','blkplain','noblk'):
      s=S[(mv,ph,cls)]
      if s[0]: print(mv,ph,cls.ljust(9),'n=%4d err=%.3f'%(s[0],s[1]/s[0]))
