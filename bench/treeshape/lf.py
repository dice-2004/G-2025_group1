# 下調べ 16.132: 孤立した四 (四だけで他の線に何も作らない四) にどれだけノードを使っているか
import sys,subprocess
from multiprocessing import Pool
BIN='/home/user/diag/bin/lf/g2-test-rdump'
def run(pos):
    o=subprocess.run([BIN,'timed','renju','600000','1'],input=pos+'\n',capture_output=True,text=True,env={'G2_NODES':'1000000','G2_PARAMS':'vct_pct=0,ts_pct=0'+(','+sys.argv[3] if len(sys.argv)>3 else '')})
    lf={}; lfo=0; tot=0
    for l in o.stderr.splitlines():
        t=l.split()
        if not t: continue
        if t[0]=='LF': lf[(int(t[1]),int(t[2]))]=[float(x) for x in t[3:]]
        elif t[0]=='LFO': lfo=float(t[1])
        elif t[0]=='SH': tot+=float(t[2])
    return lf,lfo,tot
if __name__=='__main__':
    n=int(sys.argv[1]); P=int(sys.argv[2])
    L=[l.rstrip('\n').split('\t')[1] for l in open('sh_in.txt')][:n]
    S={}; LFO=0; TOT=0; k=0
    with Pool(P) as p:
        for lf,lfo,tot in p.imap(run,L):
            if tot==0: continue
            k+=1; LFO+=lfo; TOT+=tot
            for key,v in lf.items():
                a=S.setdefault(key,[0,0,0,0])
                for i in range(4): a[i]+=v[i]
    print('positions',k,'total interior nodes',TOT,'under outermost lone four %.3f'%(LFO/TOT if TOT else 0))
    names=['lone4','other4','three/def','quiet']
    for t in (0,1):
        for c in range(4):
            a=S.get((t,c),[0,0,0,0])
            if a[0]: print('%s %-9s n=%8d nodes/move %7.1f raise %.3f leaf %.3f share_of_child_nodes %.3f'%('nonPV' if t else 'PV   ',names[c],a[0],a[1]/a[0],a[2]/a[0],a[3]/a[0],a[1]/max(1,sum(S.get((t,cc),[0,0,0,0])[1] for cc in range(4)))))
