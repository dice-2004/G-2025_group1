import math, numpy as np, sys
O={}
for l in open('out.tsv'):
    i,r=l.rstrip('\n').split('\t',1); v=r.split()
    if len(v)==10: O[int(i)]=list(map(int,v))
def logit(X,y):
    X=np.hstack([np.ones((len(X),1)),X]); b=np.zeros(X.shape[1])
    for _ in range(50):
        p=1/(1+np.exp(-X@b)); W=p*(1-p); b+=np.linalg.solve(X.T@(X*W[:,None])+1e-6*np.eye(len(b)),X.T@(y-p))
    p=1/(1+np.exp(-X@b)); W=p*(1-p); se=np.sqrt(np.diag(np.linalg.inv(X.T@(X*W[:,None])))); return b,se
for name,start,n in (('unbiased',669,98),('selected',865,172)):
    ok=bad=tie=0; X=[];Y=[]
    for k in range(n):
        g,b_=O.get(start+2*k),O.get(start+2*k+1)
        if not g or not b_: continue
        if g[1]<b_[1]: ok+=1
        elif g[1]>b_[1]: bad+=1
        else: tie+=1
        # random orientation: features of (first-second); label first is good
        s=1 if k%2==0 else -1
        A,B=(g,b_) if s==1 else (b_,g)
        X.append([A[1]-B[1], (-A[5]+B[5])/100]); Y.append(1 if s==1 else 0)
    m=ok+bad; r=ok/m if m else 0; se=math.sqrt(0.25/m) if m else 0
    b,se2=logit(np.array(X,float),np.array(Y,float))
    print(f'{name}: good has fewer opp safe {ok}, more {bad}, tie {tie}; rate {r:.3f} (z {(r-0.5)/se:.2f}); logit safe-diff coef {b[1]:.4f} z {b[1]/se2[1]:.2f}, eval coef z {b[2]/se2[2]:.2f}')
