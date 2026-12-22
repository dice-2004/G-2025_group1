# 木の形の比較 (16.131): 局面ごとに G2 (make rdump) と Rapfi (G2 の評価式、RAPFI_SHDUMP) を同じノードで読み、SH/KM/PS の行を集める
import sys,subprocess,json,re
from multiprocessing import Pool
G2BIN='/home/user/diag/bin/sh/g2-test-rdump'
def parse(err):
    d={'SH':{}, 'KM':{}, 'PS':[]}
    for l in err.splitlines():
        t=l.split()
        if not t: continue
        if t[0]=='SH': d['SH'][int(t[1])]=[float(x) for x in t[2:]]
        elif t[0]=='KM': d['KM']['%s %s'%(t[1],t[2])]=[float(x) for x in t[3:]]
        elif t[0]=='PS': d['PS'].append([int(t[2]),int(t[3])])
        elif t[0]=='EK': d.setdefault('EK',{})['%s %s'%(t[1],t[2])]=[float(x) for x in t[3:]]
    return d
def run_g2(args):
    pos,N,params=args
    o=subprocess.run([G2BIN,'timed','renju','600000','1'],input=pos+'\n',capture_output=True,text=True,env={'G2_NODES':str(N),'G2_PARAMS':'vct_pct=0,ts_pct=0'+(','+params if params else '')})
    d=parse(o.stderr); d['move']=o.stdout.strip().splitlines()[-1].split()[0] if o.stdout.strip() else ''
    return d
def run_rapfi(args):
    pos,N,wrap=args
    mv=[tuple(map(int,x.split(','))) for x in pos.split()]
    n=len(mv)
    inp='START 15\nINFO timeout_turn 600000\nINFO timeout_match 100000000\nINFO time_left 100000000\nINFO rule 4\nINFO max_node %d\nBOARD\n'%N
    inp+=''.join('%d,%d,%d\n'%(a,b,1 if (i%2)==(n%2) else 2) for i,(a,b) in enumerate(mv))+'DONE\n'
    import tempfile
    with tempfile.TemporaryFile(mode='w+') as ef:
        p=subprocess.Popen([wrap],cwd='/home/user/rapfi-bin',stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=ef,text=True)
        p.stdin.write(inp); p.stdin.flush()
        move=''
        for l in p.stdout:
            l=l.strip()
            if re.fullmatch(r'\d+,\d+',l): move=l; break
        p.stdin.write('END\n'); p.stdin.close(); p.wait()
        ef.seek(0); d=parse(ef.read())
    d['move']=move
    return d
if __name__=='__main__':
    eng,N,out=sys.argv[1],int(sys.argv[2]),sys.argv[3]
    extra=sys.argv[4] if len(sys.argv)>4 else ''
    lines=[l.rstrip('\n').split('\t') for l in open(sys.argv[5] if len(sys.argv)>5 else '/home/user/diag/t14/sh_in.txt')]
    if eng=='g2': jobs=[(l[1],N,extra) for l in lines]; f=run_g2
    else: jobs=[(l[1],N,extra or '/home/user/diag/sw/s1sh.sh') for l in lines]; f=run_rapfi
    with Pool(4) as p, open(out,'w') as fo:
        for d in p.imap(f,jobs):
            fo.write(json.dumps(d)+'\n'); fo.flush()
