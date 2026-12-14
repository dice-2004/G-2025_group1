# Rapfi (G2 の評価式) の詰みの読み筋を取り、筋を k 手進めた局面で G2 が詰みを見つけるかを調べる
import sys, os, re, time, subprocess
sys.path.insert(0,'/home/user/repo/bench')
from engine import Engine
from multiprocessing import Pool
def rapfi_pv(moves, nodes):
    log=[]
    e=Engine('/home/user/diag/sw/rb1/pbrain-rapfi',cwd='/home/user/rapfi-bin',name='r',log=log,pre_delay=0.05)
    try:
        e.start(size=15,timeout_turn=600000,rule=4,extra_info={'max_node':nodes})
        n=len(moves)
        e.board([(a,b,1 if (i%2)==(n%2) else 2) for i,(a,b) in enumerate(moves)], time.monotonic()+600)
    finally: e.close()
    pv=None; ev=None
    for l in log:
        m=re.search(r'Bestline (.*)',l)
        if m: pv=m.group(1).split()
        m=re.search(r'Eval (\S+)',l)
        if m: ev=m.group(1)
    def cv(s):  # Rapfi coord like H8 -> x=col letter, y=row
        return (ord(s[0])-65, int(s[1:])-1)
    return ev,[cv(s) for s in pv] if pv else []
def g2_mate(moves, nodes):
    env=dict(os.environ, G2_NODES=str(nodes), G2_VERBOSE='1')
    pos=' '.join('%d,%d'%m for m in moves)
    r=subprocess.run(['/home/user/repo/engine/build/g2-test','timed','renju','60000'],input=pos+'\n',capture_output=True,text=True,env=env,timeout=300)
    best=None
    for l in r.stderr.splitlines():
        m=re.match(r'depth\s+(\d+).*?score\s+(-?\d+)',l)
        if m and abs(int(m.group(2)))>29000: return int(m.group(2))
    last=r.stdout.strip().splitlines()[-1].split() if r.stdout.strip() else []
    if len(last)>1 and abs(int(last[1]))>29000: return int(last[1])
    return 0
def work(line):
    f=line.rstrip('\n').split('\t'); mv=[tuple(map(int,s.split(','))) for s in f[0].split()]
    ev,pv=rapfi_pv(mv,1000000)
    res=[]
    if not ev or 'M' not in ev: return (f[2],ev,'nomate')
    for k in range(0,len(pv),2):   # 攻め側の手番の局面だけ
        v=g2_mate(mv+pv[:k],1000000)
        res.append('%d:%s'%(k,'Y' if v>29000 else 'n'))
        if v>29000: break
    return (f[2],ev,len(pv),' '.join(res))
if __name__=='__main__':
    lines=[l for l in open(sys.argv[1]) if l.strip()]
    with Pool(3) as p:
        for r in p.imap(work,lines): print(*r,sep='\t',flush=True)
