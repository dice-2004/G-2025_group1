import sys,json
A=[json.loads(l) for l in open(sys.argv[1])]; B=[json.loads(l) for l in open(sys.argv[2])]
inp=[l.rstrip('\n').split('\t') for l in open('sh_in.txt')]
idx=[i for i in range(len(inp)) if A[i]['SH'] and B[i]['SH']]
print('common',len(idx))
def per_ply(D,ids):
    S={}
    for i in ids:
        for p,v in D[i]['SH'].items():
            a=S.setdefault(int(p),[0.0]*24)
            for k,x in enumerate(v): a[k]+=x
    return S
for col in ('all','B','W'):
    ids=[i for i in idx if col=='all' or (len(inp[i][1].split())%2==0)==(col=='B')]
    SA=per_ply(A,ids); SB=per_ply(B,ids)
    print('== root to move:',col,len(ids),'   ply: G2 share fh/loop fl/loop moves/loop term | Rapfi share fh/loop fl/loop moves/loop term')
    EA=sum(v[0] for v in SA.values()); EB=sum(v[0] for v in SB.values())
    for p in range(1,27):
        a=SA.get(p,[0]*20); b=SB.get(p,[0]*20)
        f=lambda v,E: '%.3f %.2f %.2f %4.1f %.2f'%(v[0]/E, v[6]/v[4] if v[4] else 0, v[7]/v[4] if v[4] else 0, v[5]/v[4] if v[4] else 0, (v[0]-v[2]-v[3]-v[4]-v[15]-v[17])/v[0] if v[0] else 0)
        print('%3d   %s   |   %s'%(p,f(a,EA),f(b,EB)))
