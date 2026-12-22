import sys,subprocess
sys.path.insert(0,'/home/user/diag/tr')
from rpv import rapfi_pv
from multiprocessing import Pool
eng=sys.argv[1]; N=int(sys.argv[2])
L=[l.rstrip('\n').split('\t') for l in open('/home/user/diag/t13/sep_in.txt')]
def run(r):
    tag,pos,pl,bm=r
    mv=[tuple(map(int,x.split(','))) for x in pos.split()]
    if eng=='g2':
        o=subprocess.run(['/home/user/repo/engine/build/g2-test','timed','renju','600000','1'],input=pos+'\n',capture_output=True,text=True,env={'G2_NODES':str(N),'G2_PARAMS':'vct_pct=0,ts_pct=0'+(','+sys.argv[3] if len(sys.argv)>3 else '')}).stdout.strip().splitlines()[-1].split()[0]
        return o
    w={'s0':'/home/user/diag/sw/s0.sh','s1':'/home/user/diag/sw/s1.sh'}[eng]
    for t in range(3):
        try:
            ev,pv=rapfi_pv(mv,N,wrap=w)
            if pv: return '%d,%d'%pv[0]
        except Exception as e: pass
    return '-'
with Pool(4) as p:
    for r,o in zip(L,p.map(run,L)): print(r[0],o,flush=True)
