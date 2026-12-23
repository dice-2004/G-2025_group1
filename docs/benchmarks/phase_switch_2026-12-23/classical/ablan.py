import statistics as st, sys
ID={}
for l in open('posall.tsv'):
    a=l.rstrip('\n').split('\t'); ID[a[2]]=a[0]
def lv(f,key=0):
    X={}
    for l in open(f):
        a=l.rstrip('\n').split('\t')
        try: X[a[0]]=max(-3000,min(3000,float(a[3])))
        except: pass
    return X
D=lv('c_3000000.tsv'); B={}
for l in open('abl_pos.tsv'):
    a=l.rstrip('\n').split('\t'); B[a[2]]=a[0]
M=[l.rstrip('\n').split('\t') for l in open('fellctl.tsv')]
mv={}
for l in open('moves.tsv'):
    gid,col,ply,m,b,a=l.rstrip('\n').split('\t'); mv[(gid,ply)]=a
for f in sys.argv[1:]:
    X=lv(f); sh={'fell':[],'ctl':[]}
    for gid,ply,m,cls,s1,s2,b in M:
        a=mv[(gid,ply)]; ia,ib=ID[a],ID[b]; kb=B[b]
        if kb not in X or ia not in D or ib not in D: continue
        s_def=-D[ia]-D[ib]; s_new=-D[ia]-X[kb]; sh[cls].append(s_def-s_new)
    m1,m2=st.mean(sh['fell']),st.mean(sh['ctl'])
    se=(st.variance(sh['fell'])/len(sh['fell'])+st.variance(sh['ctl'])/len(sh['ctl']))**.5
    print(f,'shrink fell %.0f (n%d) ctl %.0f (n%d) diff %.0f se %.0f'%(m1,len(sh['fell']),m2,len(sh['ctl']),m1-m2,se))
