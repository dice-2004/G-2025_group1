# Rapfi の詰みの筋に沿って、G2 (100 万ノード) が筋の手を節点の何番目に読んだか (最後に記録された M 行) を集める
import sys,os,subprocess,re
sys.path.insert(0,'/home/user/diag/sw')
from pv import rapfi_pv
from multiprocessing import Pool
def work(line):
    f=line.rstrip('\n').split('\t')
    mv=[tuple(map(int,s.split(','))) for s in f[0].split()]
    ev,pv=rapfi_pv(mv,1000000)
    if not ev or 'M' not in ev: return (f[2],ev)
    path=['%d,%d'%m for m in pv]
    env=dict(os.environ,G2_NODES='1000000',G2_TRPATH=' '.join(path))
    p=subprocess.run(['/home/user/repo/engine/build/g2-test-trace','timed','renju','60000','1'],input=f[0]+'\n',capture_output=True,text=True,env=env)
    last={}
    for l in p.stderr.splitlines():
        m=re.match(r'M ply (\d+) d (\d+) i (\d+) searched \d+ n (\d+) r (-?\d+) ext (-?\d+)',l)
        if m: last[int(m.group(1))]=(int(m.group(3)),int(m.group(4)),int(m.group(5)),int(m.group(6)),int(m.group(2)))
    out=[]
    for k in sorted(last):
        if k>12: break
        i,n,r,e,d=last[k]; out.append('%s%d:%d/%d r%d'%('A' if k%2 else 'D',k,i,n,r))
    return (f[2],ev,p.stdout.split()[0] if p.stdout else '?',path[0],' '.join(out))
if __name__=='__main__':
    lines=[l for l in open(sys.argv[1]) if l.strip()]
    with Pool(3) as pl:
        for r in pl.imap(work,lines): print(*r,sep='\t',flush=True)
