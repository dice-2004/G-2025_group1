import subprocess,random,sys,time
G2='/home/user/work/wt_e4/engine/build/g2-test'
def game(pos,seed,maxp=60):
    rnd=random.Random(seed); mv=pos.split(); stm0=len(mv)%2
    pr=subprocess.Popen([G2,'timed','renju','150'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,bufsize=1,
        env={'G2_NODES':str(rnd.randint(2000,4000))})
    res=0.5
    try:
      for k in range(maxp):
        pr.stdin.write(' '.join(mv)+'\n'); pr.stdin.flush()
        o=pr.stdout.readline().split()
        if len(o)<5: res=None; break
        m,v=o[0],int(o[1]); side=len(mv)%2
        if abs(v)>=20000 and o[-1] not in('block-five','only-move'):
            win = side if v>0 else 1-side; res=1.0 if win==stm0 else 0.0; break
        mv.append(m)
    finally:
        pr.kill()
    return res
if __name__=='__main__':
    t=time.time(); p=open('pos.tsv').readline().split('\t')[2].strip()
    print([game(p,s) for s in range(4)], time.time()-t)
