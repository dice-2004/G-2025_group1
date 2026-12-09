import json,sys
def agg(res,key):
    a={}
    for r in res:
        for k,v in r[key].items():
            k=eval(k); a[k]=[x+y for x,y in zip(a.get(k,[0]*6),v)]
    return a
def show(path,label):
    res=json.load(open(path))
    for key in ('g2','rp'):
        a=agg(res,key)
        tot=sum(v[0] for v in a.values())
        print('==',label,key,'internal nodes %.0f'%tot)
        print('t d | share%  loop%  mv/loop  drop/mv  cut%  1st%')
        for t in range(3):
            for d in range(0,24):
                if (t,d) not in a: continue
                E,L,M,D,C,F=a[(t,d)]
                if E<tot*0.002: continue
                print('%s %2d | %5.1f %5.1f %6.2f %6.2f %5.1f %5.1f'%('PCA'[t],d,100*E/tot,100*L/E,M/max(L,1),D/max(M,1),100*C/max(L,1),100*F/max(C,1)))
show(sys.argv[1],sys.argv[1])
