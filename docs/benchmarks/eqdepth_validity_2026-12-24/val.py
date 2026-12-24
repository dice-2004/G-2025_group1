import sys, json, math, collections
S='/mnt/project-files/novel-search/eqdepth/'
sys.path.insert(0,'/home/user/eqd3'); import an, eqd
class A: pass
a=A(); a.pos=S+'pos_use.tsv'; a.cache=['judge_all.jsonl','judge_rc_all.jsonl']
a.base=[S+'r_g2.jsonl',S+'r_sw.jsonl',S+'r_g2n.jsonl',S+'r_swn.jsonl']
judges=['g2','sw:0','rc']
P,J,U,child=an.load(a,judges)
files={'base':S+'r_g2n.jsonl'}
import glob,os
for f in glob.glob('r3_*.jsonl'): files[os.path.basename(f)[3:-6]]=f
G={'B':-9.9,'rl':-8.2,'ov4':-6.8,'evbl2':-6.8,'oh128':-5.7,'evbl1':-5.4,'ov8':-5.1,'B0':-4.3,'tr1':-2.8,'ov64':-1.4,'ov32':-1.1,'tr2':-0.3,'rlm':-0.3,'def26':0.6}
L={}; W={}
for k,f in files.items():
    d={}; w={}
    for l in open(f):
        r=json.loads(l)
        if r['pid'] not in U or not r.get('move'): continue
        ls=an.losses(J,child,judges,r['pid'],r['move'])
        if ls is None: continue
        d[r['pid']]=an.mid(ls)
        w[r['pid']]=1 if sorted(ls)[1]>=2999 else 0
    L[k]=d; W[k]=w
base=L['base']
def st(k):
    ps=[p for p in base if p in L[k]]
    dif=[L[k][p]-base[p] for p in ps]; n=len(dif); m=sum(dif)/n
    sd=math.sqrt(sum((x-m)**2 for x in dif)/(n-1)); 
    wd=[W[k][p]-W['base'][p] for p in ps]
    return n,sum(L[k][p] for p in ps)/n,m,sd/math.sqrt(n),sum(wd)/n
print('usable',len(U))
rows=[]
for k in sorted(files, key=lambda k:G.get(k,9)):
    n,lm,m,se,wd=st(k)
    print('%-6s n %3d loss %6.1f  diff %+6.1f SE %5.1f z %+5.2f  walkin diff %+.3f  game %s'%(k,n,lm,m,se,m/se if se else 0,wd,G.get(k,'-')))
    if k in G: rows.append((k,m,G[k],se))
def rank(v):
    o=sorted(range(len(v)),key=lambda i:v[i]); r=[0]*len(v)
    i=0
    while i<len(o):
        j=i
        while j+1<len(o) and v[o[j+1]]==v[o[i]]: j+=1
        for t in range(i,j+1): r[o[t]]=(i+j)/2
        i=j+1
    return r
x=rank([-r[1] for r in rows]); y=rank([r[2] for r in rows])
n=len(rows); mx=sum(x)/n; my=sum(y)/n
rho=sum((a-mx)*(b-my) for a,b in zip(x,y))/math.sqrt(sum((a-mx)**2 for a in x)*sum((b-my)**2 for b in y))
print('Spearman rho (more loss <-> lower d):',round(rho,3),'n',n)
clear=['B','rl','ov4','evbl1','evbl2']
print('clear losers worse:',sum(1 for r in rows if r[0] in clear and r[1]>0),'beyond 1SE:',sum(1 for r in rows if r[0] in clear and r[1]>r[3]))
