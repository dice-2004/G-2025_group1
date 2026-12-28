import sys,itertools,numpy as np
sys.path.insert(0,'bench');import factorial_elo as F
names,G=F.load(sys.argv[1]);B=int(sys.argv[2]);P=list(itertools.combinations(range(len(names)),2))
e,b=F.run(G,lambda x:x+[2*x[i]*x[j] for i,j in P],B)
n=len(names);print('局',len(G),'升',len({g[1] for g in G}),'平均',round(100*np.mean([g[2] for g in G]),1),'(組の効きを全部入れた当てはめ)')
def show(t,v,s): print('%-34s %+5.0f (SE %3.0f, z %+.1f)'%(t,v,s,v/s))
for i in range(n): show(names[i]+' 主効果',e[i],b[:,i].std())
for k,(i,j) in enumerate(P): show('%s×%s'%(names[i],names[j]),e[n+k],b[:,n+k].std())
for sg,t in((1,'ほかは全部 決め直しの側'),(-1,'ほかは全部 元の側')):
    for i in range(n):
        f=lambda a:a[...,i]+sg*sum(a[...,n+k] for k,p in enumerate(P) if i in p)
        show(names[i]+' '+t,f(e),f(b).std())
iC=names.index('CU');iP=names.index('PT');k=P.index((iP,iC)) 
show('PT (CU 決め直しの側)',e[iP]+e[n+k],(b[:,iP]+b[:,n+k]).std())
show('全部 決め直し − 全部 元',e[:n].sum(),b[:,:n].sum(1).std())
for c in sorted({tuple(g[0]) for g in G}):
    y=[g[2] for g in G if tuple(g[0])==c]; print(''.join('R' if v>0 else 'o' for v in c),round(100*np.mean(y),1),len(y),end='  ')
print()
