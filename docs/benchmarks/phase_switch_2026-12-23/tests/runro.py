import sys
from multiprocessing import Pool
from ro import game
N=int(sys.argv[1]); out=sys.argv[2]
P=[l.rstrip('\n').split('\t') for l in open('pos.tsv')]
def job(p):
    r=[game(p[2],1000*int(p[0])+(0 if p[1]=='S' else 500)+s) for s in range(N)]
    r=[x for x in r if x is not None]
    return p[0],p[1],sum(r)/len(r) if r else 0.5,len(r)
with Pool(4) as pool:
    with open(out,'w') as f:
        for a in pool.imap_unordered(job,P):
            f.write('%s\t%s\t-\t%.4f\t%d\n'%a); f.flush()
