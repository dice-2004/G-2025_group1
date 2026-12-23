import math, numpy as np
def logit(X,y):
    X=np.hstack([np.ones((len(X),1)),X]); b=np.zeros(X.shape[1])
    for _ in range(50):
        p=1/(1+np.exp(-X@b)); W=p*(1-p); b+=np.linalg.solve(X.T@(X*W[:,None])+1e-6*np.eye(len(b)),X.T@(y-p))
    p=1/(1+np.exp(-X@b)); W=p*(1-p); se=np.sqrt(np.diag(np.linalg.inv(X.T@(X*W[:,None])))); return b,se
GN={}
for l in open('gn.tsv'):
    r=l.rstrip('\n').split('\t'); vals=[]
    for x in r[1:]:
        try: vals.append(max(-3000,min(3000,int(x.split('=')[1]))))
        except: pass
    if vals: b=max(vals); GN[r[0]]=sum(v>=b-100 for v in vals)
# A
N1={}
for l in open('/home/user/work/n1/out.tsv'):
    i,r=l.rstrip('\n').split('\t',1); v=r.split()
    if len(v)==10: N1[int(i)]=list(map(int,v))
C={}
P={}
for l in open('/home/user/work/cl/posall.tsv'):
    k,_,p=l.rstrip('\n').split('\t'); P[p]=k
for l in open('/home/user/work/cl/c_3000000.tsv'):
    r=l.rstrip('\n').split('\t')
    try: C[r[0]]=max(-3000,min(3000,float(r[3])))
    except: pass
rows=[]
for i,l in enumerate(open('/home/user/work/cl/fellctl.tsv')):
    r=l.rstrip('\n').split('\t'); k='a%d'%i
    if k not in GN: continue
    q=r[6]+' '+r[2]; f=N1.get(2*i+1)
    rows.append((int(r[0]),r[3]=='fell',GN[k],C[P[q]]/100,f[5]/100,f[6],f[7],f[8],f[9]))
def cmp(R,tag):
    a=[r[2] for r in R if r[1]]; c=[r[2] for r in R if not r[1]]
    if len(a)<2 or len(c)<2: return print(tag,'few')
    se=math.sqrt(np.var(a,ddof=1)/len(a)+np.var(c,ddof=1)/len(c)); d=np.mean(a)-np.mean(c)
    print(f'{tag}: fell GN {np.mean(a):.2f} (n{len(a)}) ctl {np.mean(c):.2f} (n{len(c)}) diff {d:.2f} se {se:.2f} z {d/se:.2f}')
print('A n',len(rows)); cmp(rows,'all'); cmp([r for r in rows if r[0]%2==0],'even'); cmp([r for r in rows if r[0]%2==1],'odd')
if len(rows)>30:
    b,se=logit(np.array([r[2:] for r in rows],float),np.array([r[1] for r in rows],float)); print('logit GN z %.2f (coef %.3f)'%(b[1]/se[1],b[1]))
# B
BB={}
for l in open('b_base.tsv'):
    r=l.rstrip('\n').split('\t')
    try: BB[r[0]]=max(-3000,min(3000,int(r[3])))
    except: pass
for name,start,n in (('unbiased',0,98),('selected',196,172)):
    ok=bad=tie=0; X=[];Y=[]
    for k in range(n):
        g,bb='b%d'%(start+2*k),'b%d'%(start+2*k+1)
        if g not in GN or bb not in GN or g not in BB or bb not in BB: continue
        if GN[g]<GN[bb]: ok+=1
        elif GN[g]>GN[bb]: bad+=1
        else: tie+=1
        s=k%2==0; A,B=(g,bb) if s else (bb,g)
        X.append([GN[A]-GN[B],(-BB[A]+BB[B])/100]); Y.append(1 if s else 0)
    m=ok+bad
    if m<5: print(name,'few'); continue
    r=ok/m; b,se=logit(np.array(X,float),np.array(Y,float))
    print(f'{name}: good fewer opp GN {ok} more {bad} tie {tie} rate {r:.3f} z {(r-.5)/math.sqrt(.25/m):.2f}; logit GN z {b[1]/se[1]:.2f}, G2 3M value z {b[2]/se[2]:.2f}')
