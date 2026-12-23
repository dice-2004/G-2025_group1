import math
def I(x):
    try: return int(x)
    except: return None
P=[l.rstrip('\n').split('\t') for l in list(open('tpairs.tsv'))[1:]]
G={}
for l in open('t_g1m.tsv'):
    f=l.rstrip('\n').split('\t'); G[int(f[0])]=f
A=open('t_after.txt').read().splitlines()
rows=[]
for k,p in enumerate(P):
    pos,t,q=p[2],p[3],p[4]; v=[I(x) for x in p[5:9]]
    assert A[2*k]==pos+" "+t and A[2*k+1]==pos+" "+q, k
    if None in v: continue
    d3,d10=v[0]-v[1],v[2]-v[3]   # threat - quiet
    if d3>=50 and d10>=50: worse=0
    elif d3<=-50 and d10<=-50: worse=1
    else: continue
    gt,gq=G[2*k],G[2*k+1]
    if len(gt)<4 or not gt[3] or not gt[2] or len(gq)<3 or not gq[2]: continue
    F=int(int(gt[3].split(':')[1])>=3)
    dg=-int(gt[2])+int(gq[2])   # mover view: threat - quiet
    dg=max(-3000,min(3000,dg))
    rows.append((worse,F,dg))
n=len(rows); print('stable pairs',n,'threat worse',sum(r[0] for r in rows))
for f in (0,1):
    s=[r[0] for r in rows if r[1]==f]; print('F=%d n %d threat-worse %.3f'%(f,len(s),sum(s)/max(len(s),1)))
s1=[r[0] for r in rows if r[1]==1]; s0=[r[0] for r in rows if r[1]==0]
p1,p0=sum(s1)/len(s1),sum(s0)/len(s0); se=math.sqrt(p1*(1-p1)/len(s1)+p0*(1-p0)/len(s0))
print('diff %.3f se %.3f z %.2f'%(p1-p0,se,(p1-p0)/se))
# logistic regression worse ~ dg/1000 + F
import numpy as np
X=np.array([[1,r[2]/1000,r[1]] for r in rows]); y=np.array([r[0] for r in rows])
w=np.zeros(3)
for it in range(50):
    p=1/(1+np.exp(-X@w)); W=p*(1-p); H=X.T@(X*W[:,None]); g=X.T@(y-p); w+=np.linalg.solve(H,g)
cov=np.linalg.inv(H); se=np.sqrt(np.diag(cov))
for nm,b,s in zip(['const','dg/1000','F'],w,se): print('%-8s %.3f se %.3f z %.2f'%(nm,b,s,b/s))
# G2 1M accuracy alone
ok=sum((r[2]<0)==(r[0]==1) for r in rows if r[2]!=0); print('G2 1M value picks better: %d/%d'%(ok,sum(1 for r in rows if r[2]!=0)))
