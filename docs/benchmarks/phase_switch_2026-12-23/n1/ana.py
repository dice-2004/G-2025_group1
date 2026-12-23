import math, numpy as np
O={}
for l in open('out.tsv'):
    i,r=l.rstrip('\n').split('\t',1)
    v=r.split()
    if len(v)==10: O[int(i)]=list(map(int,v))
M=[l.rstrip('\n').split('\t') for l in open('a_meta.tsv')]
rows=[]
for k,m in enumerate(M):
    x,y=2*k+1,2*k+2   # line ids (1-based): after-move, pass
    if x in O and y in O:
        X,Y=O[x],O[y]
        dF=Y[1]-X[1]; dev=X[5]-Y[5]; d=[X[j]-Y[j] for j in (6,7,8,9)]
        rows.append((int(m[1]), m[4]=='fell', dF, dev, *d))
print('A pairs',len(rows),'fell',sum(r[1] for r in rows))
def cmp(R,tag):
    f=[r[2] for r in R if r[1]]; c=[r[2] for r in R if not r[1]]
    if len(f)<2 or len(c)<2: print(tag,'few'); return
    mf,mc=np.mean(f),np.mean(c); se=math.sqrt(np.var(f,ddof=1)/len(f)+np.var(c,ddof=1)/len(c))
    print(f'{tag}: fell dF {mf:.2f} (n{len(f)}) ctl {mc:.2f} (n{len(c)}) diff {mf-mc:.2f} se {se:.2f} z {(mf-mc)/se:.2f}')
cmp(rows,'all'); cmp([r for r in rows if r[0]%2==0],'even'); cmp([r for r in rows if r[0]%2==1],'odd')
def logit(X,y):
    X=np.hstack([np.ones((len(X),1)),X]); b=np.zeros(X.shape[1])
    for _ in range(50):
        p=1/(1+np.exp(-X@b)); W=p*(1-p); H=X.T@(X*W[:,None])+1e-6*np.eye(len(b)); b+=np.linalg.solve(H,X.T@(y-p))
    p=1/(1+np.exp(-X@b)); W=p*(1-p); cov=np.linalg.inv(X.T@(X*W[:,None])); se=np.sqrt(np.diag(cov)); return b,se
try:
    pass
    Xm=np.array([[r[2],r[3]/100,*r[4:]] for r in rows],float); yv=np.array([r[1] for r in rows],float)
    b,se=logit(Xm,yv); z=b[1]/se[1]; p=math.erfc(abs(z)/math.sqrt(2))
    print('logit dF coef %.4f se %.4f z %.2f p %.4f'%(b[1],se[1],z,p))
except Exception as e: print('logit err',e)
