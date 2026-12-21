import sys,subprocess
from multiprocessing import Pool
N=sys.argv[1]; K=int(sys.argv[2])
tags={}
for l in open('/home/user/diag/t10/d62.txt'):
    pos,i,t=l.rstrip('\n').split('\t'); s,g,r=t.split('|')[:3]; tags[i]=(pos,g,r)
jobs=[]
for l in open('gpv.tsv'):
    i,ev,pv=l.rstrip('\n').split('\t'); pv=pv.split()
    for k in range(0,min(K,len(pv))+1): jobs.append((i,k,tags[i][0]+' '+tags[i][1]+(' '+' '.join(pv[:k]) if k else '')))
def run(j):
    i,k,p=j
    o=subprocess.run(['/home/user/repo/engine/build/g2-test','timed','renju','600000','1'],input=p+'\n',capture_output=True,text=True,env={'G2_NODES':N,'G2_PARAMS':'vct_pct=0,ts_pct=0'}).stdout.strip().splitlines()[-1].split()
    v=int(o[1]); v= -v if k%2==0 else v
    return i,k,v,o[0]
with Pool(4) as pl:
    for x in pl.imap(run,jobs): print(*x,flush=True)
