# 実現確率 (RPS) の下調べ (THINKING_LOG 16.93): g2-test candfeat の出力と、局面ごとの Rapfi の手 / G2 の手 (/tmp/lab.txt: 'pos | r | g') から条件付きロジットを当てはめる。
# usage: python3 bench/rps/fit_candfeat.py r|g
import numpy as np, sys
lab=[l.rstrip('\n').split(' | ') for l in open('/tmp/lab.txt')]
cf=[l.split() for l in open('/tmp/cf.txt')]
def db(d): return min(d,4)-1 if d<99 else 3   # 0..3 : dist 1,2,3,4+
NF=13+13+8+8
def feats(t):
    xy,a,d,d1,a1,d2,a2=t.split(':'); a,d,d1,a1,d2,a2=map(int,(a,d,d1,a1,d2,a2))
    return xy,[a, 13+d, 26+db(d1)*2+a1, 34+db(d2)*2+a2]
LBL=sys.argv[1] if len(sys.argv)>1 else "r"
X=[];Y=[];G=[]
for (pos,r,g),c in zip(lab,cf):
    rows=[feats(t) for t in c]
    xs=[x for x,_ in rows]
    tgt = r if LBL=="r" else g
    if tgt not in xs or g not in xs or r not in xs: continue
    X.append(np.array([f for _,f in rows])); Y.append(xs.index(tgt)); G.append(xs.index(g) if g in xs else -1)
print('positions',len(X))
idx=np.arange(len(X)); rng=np.random.default_rng(1); rng.shuffle(idx); tr=idx[:3000]; te=idx[3000:]
w=np.zeros(NF)
def run(ids,w,grad=True):
    L=0; g=np.zeros(NF); acc=0; rk=[]
    for i in ids:
        F=X[i]; s=w[F].sum(1); s-=s.max(); p=np.exp(s); p/=p.sum()
        L-=np.log(p[Y[i]]); 
        if np.argmax(s)==Y[i]: acc+=1
        rk.append((s>s[Y[i]]).sum())
        if grad:
            np.add.at(g,F.ravel(),np.repeat(p,4)); np.add.at(g,F[Y[i]],-1)
    return L/len(ids),g/len(ids),acc/len(ids),np.array(rk)
lr=0.5
for it in range(300):
    L,g,acc,_=run(tr,w); w-=lr*(g+1e-3*w)
    if it%50==0: print(it,round(L,3),acc)
L,_,acc,rk=run(te,w,False)
print('test L',round(L,3),'top1',acc,'top3',(rk<3).mean(),'top5',(rk<5).mean(),'mean rank',rk.mean())
np.save('/home/user/diag/rps/w_'+LBL+'.npy',w)
names=['N','F2','B3','F2x2','B3+','F3','F3+','F3x2','B4','B4+','B4F3','F4','5']
print('own',[ (n,round(w[i],2)) for i,n in enumerate(names)])
print('opp',[ (n,round(w[13+i],2)) for i,n in enumerate(names)])
print('dlast',[round(x,2) for x in w[26:34]]); print('down',[round(x,2) for x in w[34:42]])
# G!=R: does the model prefer R over G?
wr=np.load('/home/user/diag/rps/w_r.npy')
win=tot=tie=0
for i in te:
    if G[i]<0 or G[i]==Y[i]: continue
    F=X[i]; s=wr[F].sum(1)
    tot+=1; win+= s[Y[i]]>s[G[i]]+1e-9; tie+=abs(s[Y[i]]-s[G[i]])<1e-9
print('G!=R test',tot,'model prefers R',win,'tie',tie)
