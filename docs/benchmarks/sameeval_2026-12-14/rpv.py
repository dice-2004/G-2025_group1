import sys,time,re
sys.path.insert(0,'/home/user/repo/bench'); sys.path.insert(0,'/home/user/repo/docs/benchmarks/sameeval_2026-12-14')
from engine import Engine
def rapfi_pv(moves, nodes, wrap='/home/user/diag/sw/rb5/pbrain-rapfi'):
    log=[]
    e=Engine(wrap,cwd='/home/user/rapfi-bin',name='r',log=log,pre_delay=0.05)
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
    cv=lambda s:(ord(s[0])-65,int(s[1:])-1)
    return ev,[cv(s) for s in pv] if pv else []
if __name__=='__main__':
    from multiprocessing import Pool
    L=[l.rstrip("\n").split("\t") for l in open(sys.argv[1]) if l.strip() and not l.startswith("#")]
    def w(r):
        mv=[tuple(map(int,x.split(','))) for x in r[0].split()]
        ev,pv=rapfi_pv(mv,1000000)
        return r[2] if len(r)>2 else "",r[0],ev,' '.join('%d,%d'%p for p in pv)
    with Pool(4) as p:
        for x in p.map(w,L): print('\t'.join(map(str,x)),flush=True)
