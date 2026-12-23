import sys,math,subprocess
import numpy as np
def I(x):
    try: return int(x)
    except: return None
rows=[]
for f in sys.argv[1:]:
    for l in list(open(f))[1:]:
        p=l.rstrip('\n').split('\t'); v=[I(x) for x in p[5:9]]
        if None in v or p[9]=='None': continue
        d3,d10=v[0]-v[1],v[2]-v[3]
        if d3>=50 and d10>=50: worse=0
        elif d3<=-50 and d10<=-50: worse=1
        else: continue
        rows.append([worse,p[2]+" "+p[3],p[9],-int(p[10])+int(p[11])])
out=subprocess.run(['/home/user/work/wt_e4/engine/build/g2-test','candfeat','renju'],input="".join(r[1]+"\n" for r in rows),capture_output=True,text=True).stdout.splitlines()
data=[]
for r,line in zip(rows,out):
    c=[t for t in line.split() if t.startswith(r[2]+":")]
    if not c: continue
    F=int(int(c[0].split(':')[1])>=3); data.append((r[0],F,max(-3000,min(3000,r[3]))))
n=len(data); print('stable pairs',n,'threat worse',sum(d[0] for d in data))
s1=[d[0] for d in data if d[1]==1]; s0=[d[0] for d in data if d[1]==0]
p1,p0=sum(s1)/len(s1),sum(s0)/len(s0); se=math.sqrt(p1*(1-p1)/len(s1)+p0*(1-p0)/len(s0))
print('F=1 n %d worse %.3f | F=0 n %d worse %.3f | diff %.3f se %.3f z %.2f'%(len(s1),p1,len(s0),p0,p1-p0,se,(p1-p0)/se if se else 0))
X=np.array([[1,d[2]/1000,d[1]] for d in data],float); y=np.array([d[0] for d in data],float); w=np.zeros(3)
for it in range(30):
    pp=1/(1+np.exp(-X@w)); H=X.T@(X*(pp*(1-pp))[:,None])+1e-6*np.eye(3); w+=np.linalg.solve(H,X.T@(y-pp))
se=np.sqrt(np.diag(np.linalg.inv(H)))
for nm,b,s in zip(['const','dg/1000','F'],w,se): print('%-8s %.3f se %.3f z %.2f'%(nm,b,s,b/s))
ok=sum((d[2]<0)==(d[0]==1) for d in data if d[2]!=0); print('G2 1M value picks better: %d/%d'%(ok,sum(1 for d in data if d[2]!=0)))
