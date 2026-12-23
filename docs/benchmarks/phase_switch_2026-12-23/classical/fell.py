ID={}
for l in open('posall.tsv'):
    a=l.rstrip('\n').split('\t'); ID[a[2]]=a[0]
def lv(f):
    X={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        try: X[a[0]]=max(-3000,min(3000,float(a[3])))
        except: pass
    return X
A,B=lv('c_3000000.tsv'),lv('c_4500000.tsv')
out=open('fellctl.tsv','w'); nf=nc=0; n=0
for l in open('moves.tsv'):
    gid,col,ply,m,b,a=l.rstrip('\n').split('\t'); ib,ia=ID[b],ID[a]
    if not all(k in X for X in (A,B) for k in (ib,ia)): continue
    s1=-A[ia]-A[ib]; s2=-B[ia]-B[ib]; n+=1
    if s1>=300 and s2>=300: cls='fell'; nf+=1
    elif abs(s1)<=100 and abs(s2)<=100: cls='ctl'; nc+=1
    else: continue
    out.write(f'{gid}\t{ply}\t{m}\t{cls}\t{s1:.0f}\t{s2:.0f}\t{b}\n')
print('moves',n,'fell',nf,'ctl',nc)
