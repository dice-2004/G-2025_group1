import collections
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
S=collections.defaultdict(lambda:[0,0,0,0])  # n, err(n!=best & drop>=100), samebest n, samebest drop>=100
for i,m in enumerate(M):
    if i not in F: continue
    gid,mover,col,res,ply,A,B,dr,mv=m; A=int(A);B=int(B);ply=int(ply)
    if abs(A)>=1500 or B<-15000 or res=='D': continue
    a,d=F[i]; bm=best.get(pos[i])
    if bm is None: continue
    mcol = col if mover=='G' else ('W' if col=='B' else 'B')
    side='los' if (mover=='G')==(res=='L') else 'win'
    ph='op' if ply<=30 else 'mid'
    t=typ(a,d); same= mv==bm; big=(A-B)>=100
    for k in [(side,mcol,ph,mover),(side,'*',ph,mover,t),('*',mcol,ph,mover)]:
        s=S[k]; s[0]+=1
        if not same and big: s[1]+=1
        if same: s[2]+=1; s[3]+=big
def pr(k):
    s=S[k]
    if s[0]<20: return
    print(' '.join(map(str,k)).ljust(26),'n=%5d err=%.3f agree=%.2f noise(same&drop)=%.3f'%(s[0],s[1]/s[0],s[2]/s[0],s[3]/max(1,s[2])))
for sd in ('los','win','*'):
  for col in 'BW':
    for ph in ('op','mid'):
      for mv in 'GR': pr((sd,col,ph,mv))
print()
for sd in ('los','win'):
  for ph in ('op','mid'):
    for t in ['four','forced','blk4','three','blk3','other']:
      for mv in 'GR': pr((sd,'*',ph,mv,t))
