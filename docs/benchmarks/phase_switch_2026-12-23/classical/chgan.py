import collections
def ld(f,vc):
    X={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        try: X[a[0]]=max(-3000,min(3000,float(a[vc])))
        except: pass
    return X
G=ld('chg_g10.tsv',3); C=ld('chg_cl.tsv',2)
c=collections.Counter()
for l in open('chg.tsv'):
    k,cls,md,ma=l.rstrip('\n').split('\t')
    r=[]
    for X in (G,C):
        if k+'_d' in X and k+'_a' in X:
            d=-X[k+'_a']-(-X[k+'_d'])   # mover view: after A1 move minus after default move
            r.append('A' if d>=50 else 'D' if d<=-50 else '=')
        else: r.append('?')
    c[(cls,''.join(r))]+=1
for cls in ('fell','ctl'):
    row={k[1]:v for k,v in c.items() if k[0]==cls}
    both_a=row.get('AA',0); both_d=row.get('DD',0)
    print(cls,'G2,cl:',dict(sorted(row.items())),'both A1 better',both_a,'both default better',both_d)
