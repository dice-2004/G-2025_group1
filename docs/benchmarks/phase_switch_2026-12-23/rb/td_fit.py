# 16.94: refit eval.c weights (line/combo/threat/opp_scale/tempo) to classical Rapfi (tables) 300k values of 4000 current-game positions
# usage: python3 bench/evalrefit/fit_rapfi_values.py [--l2 0.1] [--fix-tempo] [--only line,combo]  (data: 16.90 の all800/all3200.json、THINKING_LOG 16.94)
TRAINPAR=0
import json, subprocess, sys, numpy as np, importlib.util, argparse
ap=argparse.ArgumentParser(); ap.add_argument('--l2',type=float,default=0.01); ap.add_argument('--iters',type=int,default=4000)
ap.add_argument('--lr',type=float,default=0.5); ap.add_argument('--lk',type=float,default=300); ap.add_argument('--fixed',default='0,1')
ap.add_argument('--fix-tempo',action='store_true'); ap.add_argument('--only',default='')
a=ap.parse_args()
ENG='/home/user/work/wt_e4/engine'
src=open(ENG+'/tests/tune_eval.py').read()
# reuse definitions (stop before argparse)
ns={'__file__':ENG+'/tests/tune_eval.py'}; exec(src[:src.index('ap = argparse.ArgumentParser()')], ns)
import collections
P={}
for l in open('/home/user/work/cl/posall.tsv'):
    k,_,p=l.rstrip('\n').split('\t'); P[k]=p
V=collections.defaultdict(list)
for f in ('/home/user/work/cl/c_3000000.tsv','/home/user/work/cl/c_4500000.tsv'):
    for l in open(f):
        r=l.rstrip('\n').split('\t')
        try: V[P[r[0]]].append(max(-3000,min(3000,float(r[3]))))
        except: pass
V={k:sum(v)/len(v) for k,v in V.items() if len(v)==2}
G={}
for l in open('/home/user/work/cl/moves_all.tsv'):
    gid,who,ply,b_,a_=l.rstrip('\n').split('\t')
    if gid not in G or len(a_)>len(G[gid]): G[gid]=a_
lines=[];lab=[];key=[]
for gid,full in G.items():
    if int(gid)%2!=TRAINPAR: continue
    mv=full.split()
    for n in range(7,20):
        p=' '.join(mv[:n]); q=' '.join(mv[:n+6]) if n+6<=len(mv) else None
        if q is None or q not in V: continue
        m=mv[:n]; occ=set(m)
        dummies=[c for c in ('0,0','14,14','0,14','14,0','1,1','13,13') if c not in occ][:3]
        lines.append('0 '+' '.join(m+dummies)); lab.append((n,V[q])); key.append(gid)
print('train positions',len(lines))
out=subprocess.run([ENG+'/build/g2-test','features','4'],input='\n'.join(lines)+'\n',capture_output=True,text=True,check=True).stdout
A=[[int(v) for v in r.split(',')] for r in out.split()]
NW,NT,NTK=ns['NW'],ns['NT'],ns['NTK']
rows=[];y=[];grp=[]
for r in A:
    g,i=r[0],r[1]
    if i!=lab[g][0]: continue
    ev=lab[g][1]
    t=1.0 if ev>=29000 else 0.0 if ev<=-29000 else 1/(1+np.exp(-ev/a.lk))
    rows.append(r); y.append(2*t-1); grp.append(key[g])
A=np.array(rows,dtype=float); y=np.array(y)
fm,fo=A[:,4:4+NW],A[:,4+NW:4+2*NW]; bits=A[:,4+2*NW:4+2*NW+2*NTK]
fx=np.zeros((len(A),NT)); black=A[:,2]==1
fx[black,:2*NTK]=bits[black]; fx[~black,2*NTK:]=bits[~black]
fm=np.hstack([fm,fx])
print('positions',len(y),'groups',len(set(grp)))
w0,s0,t0=ns['current_params'](); theta0=np.concatenate([w0,[s0,t0]]); ns['theta0']=theta0
lg=ns['loss_grad']
rng=np.random.default_rng(1); gs=np.array(sorted(set(grp))); vg=set(rng.choice(gs,size=len(gs)//4,replace=False))
vm=np.array([g in vg for g in grp])
best=None
for K in [100,150,200,300,400,600,800,1200]:
    l,_=lg(theta0,fm[~vm],fo[~vm],y[~vm],K,0)
    if best is None or l<best[0]: best=(l,K)
K=best[1]; print('K',K,'current train %.5f val %.5f'%(best[0],lg(theta0,fm[vm],fo[vm],y[vm],K,0)[0]))
NP=ns['NP']; P4=ns['P4_NAMES']
fixed=[int(v) for v in a.fixed.split(',') if v!='']+[NP+P4.index('F4'),NP+P4.index('FIVE'),9,10,11]
if a.fix_tempo: fixed.append(len(theta0)-1)
if a.only:  # only these groups free: line,combo,threat,scale,tempo
    free=set()
    for o in a.only.split(','):
        if o=='line': free|=set(range(NP))
        if o=='combo': free|=set(range(NP,NW))
        if o=='threat': free|=set(range(NW,NW+NT))
        if o=='scale': free.add(len(theta0)-2)
        if o=='tempo': free.add(len(theta0)-1)
    fixed+= [i for i in range(len(theta0)) if i not in free]
theta=theta0.copy(); scale=np.maximum(np.abs(theta0),5.0); scale[NW:NW+NT]=np.maximum(scale[NW:NW+NT],50.0); scale[-2]=0.1
m=np.zeros_like(theta); v=np.zeros_like(theta)
for it in range(1,a.iters+1):
    l,g=lg(theta,fm[~vm],fo[~vm],y[~vm],K,a.l2); g=g*scale; g[fixed]=0
    m=0.9*m+0.1*g; v=0.999*v+0.001*g*g
    theta-=a.lr*0.01*(m/(1-0.9**it))/(np.sqrt(v/(1-0.999**it))+1e-8)*scale
    theta[:NW]=np.maximum(theta[:NW],0); theta[-2]=min(max(theta[-2],0.3),1.5)
    if it%1000==0: print('iter',it,'train %.5f val %.5f'%(l,lg(theta,fm[vm],fo[vm],y[vm],K,0)[0]))
w=np.round(theta[:-2]).astype(int)
LN=ns['LINE_NAMES']; TN=ns['THREAT_NAMES']
print('line :',' '.join('%s=%d->%d'%(n,o,x) for n,o,x in zip(LN,w0[:NP],w[:NP])))
print('combo:',' '.join('%s=%d->%d'%(n,o,x) for n,o,x in zip(P4,w0[NP:NW],w[NP:NW])))
for c in range(2):
    for s in range(2):
        j=NW+(c*2+s)*NTK; print('threat',c,s,' '.join('%s=%d->%d'%(n,o,x) for n,o,x in zip(TN,theta0[j:j+NTK],w[j:j+NTK])))
print('opp_scale %d -> %d, tempo %d -> %d'%(s0*64,round(theta[-2]*64),t0,round(theta[-1])))
info=['line%d=%d'%(i,x) for i,x in enumerate(w[:NP]) if x!=round(w0[i])]+['combo%d=%d'%(i,x) for i,x in enumerate(w[NP:NW]) if x!=round(w0[NP+i])]
info+=['threat%d%d%d=%d'%(c,s,k,w[NW+(c*2+s)*NTK+k]) for c in range(2) for s in range(2) for k in range(NTK) if w[NW+(c*2+s)*NTK+k]!=round(theta0[NW+(c*2+s)*NTK+k])]
if round(theta[-2]*64)!=round(s0*64): info.append('opp_scale=%d'%round(theta[-2]*64))
if round(theta[-1])!=round(t0): info.append('tempo=%d'%round(theta[-1]))
print('G2_PARAMS',','.join(info))
