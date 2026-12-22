import collections,subprocess
best={}
for l in open('/home/user/repo/engine/cache/drops_labels.tsv'):
    p=l.rstrip('\n').split('\t')
    if len(p)<2: continue
    x=p[1].split()
    if len(x)>1: best[p[0]]=x[1]
M=[l.rstrip('\n').split('\t') for l in open('moves.tsv')]
pos=[l.split('\t')[0] for l in open('pf_in.txt')]
F={}
for l in open('pf_al.txt'):
    x=l.split(); F[int(x[0])]=(int(x[8]),int(x[9]))
def typ(a,d):
    if a>=8: return 'four'
    if d>=12: return 'forced'
    if d>=8: return 'blk4'
    if a>=5: return 'three'
    if d>=5: return 'blk3'
    return 'other'
sel=[]
for i,m in enumerate(M):
    if i not in F: continue
    gid,mover,col,res,ply,A,B,dr,mv=m; A=int(A);B=int(B);ply=int(ply)
    if abs(A)>=1500 or B<-15000 or res=='D': continue
    bm=best.get(pos[i])
    if not bm or bm==mv or A-B<100: continue
    side='los' if (mover=='G')==(res=='L') else 'win'
    st=[tuple(map(int,x.split(','))) for x in pos[i].split()]; tx,ty=map(int,bm.split(','))
    if not any(max(abs(tx-a),abs(ty-b))<=2 for a,b in st): continue
    sel.append((i,mover,side,'op' if ply<=30 else 'mid',typ(*F[i]),bm))
inp=''.join(pos[i]+'\t'+bm+'\n' for i,_,_,_,_,bm in sel)
out=subprocess.run(['/home/user/repo/engine/build/g2-test','polfeat','renju'],input=inp,capture_output=True,text=True).stdout
rows=[l.split() for l in out.splitlines() if l.split()[6]=='1']
assert len(rows)==len(sel),(len(rows),len(sel))
C=collections.Counter()
for (i,mover,side,ph,t,bm),r in zip(sel,rows):
    C[(mover,side,ph,t,typ(int(r[8]),int(r[9])))]+=1
for k,v in sorted(C.items(),key=lambda x:-x[1])[:40]: print(v,*k)
