import sys, subprocess
sys.path.insert(0,'/home/user/diag/sw')
from pv import rapfi_pv
from multiprocessing import Pool
NAMES=['-','F2','B3','F2x2','B3+','F3','F3+','F3x2','B4','B4+','B4F3','F4','5']
def pat(moves, q):
    pos=' '.join('%d,%d'%m for m in moves)
    r=subprocess.run(['/home/user/repo/engine/build/g2-test','candfeat','renju'],input=pos+'\n',capture_output=True,text=True)
    for tok in r.stdout.split():
        p=tok.split(':')
        if len(p)>=3 and p[0]=='%d,%d'%q: return NAMES[int(p[1])]+'/'+NAMES[int(p[2])]
    return '?'
def work(line):
    f=line.rstrip('\n').split('\t'); mv=[tuple(map(int,s.split(','))) for s in f[0].split()]
    ev,pv=rapfi_pv(mv,1000000)
    if not ev or 'M' not in ev: return (f[2],ev)
    out=[]
    for k in range(min(len(pv),12)):
        out.append(('A' if k%2==0 else 'D')+':'+pat(mv+pv[:k],pv[k]))
    return (f[2],ev,' '.join(out))
if __name__=='__main__':
    lines=[l for l in open(sys.argv[1]) if l.strip()]
    with Pool(3) as p:
        for r in p.imap(work,lines): print(*r,sep='\t',flush=True)
