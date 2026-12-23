import statistics as st, collections
U={}
for l in open('pos3u.tsv'):
    a=l.rstrip('\n').split('\t'); U[a[2]]=a[0]
X={}
for l in open('x_10000000.tsv'):
    a=l.rstrip('\n').split('\t')
    if len(a)>=4 and a[3]!='': X[a[0]]=max(-3000,min(3000,float(a[3])))
G=collections.defaultdict(dict)
for l in open('pos3.tsv'):
    pid,grp,pos=l.rstrip('\n').split('\t'); n,s=pid.split('_')
    u=U[pos]
    if u in X: G[(n,grp)][int(s)]=X[u]
res={'S':{},'W':{}}; big={'S':0,'W':0}; cnt={'S':0,'W':0}; pre={'S':[], 'W':[]}
for (n,grp),V in G.items():
    tot=0; ok=True
    for s in range(7,18,2):   # white to move at s stones (s odd), white's move = stone s+1
        if s not in V or s+1 not in V: ok=False; break
        E=-V[s]; A=V[s+1]; d=E-A; tot+=d; cnt[grp]+=1
        if d>=150: big[grp]+=1
    if ok: res[grp][n]=tot
    if 6 in V: pre[grp].append(V[6])
pairs=[n for n in res['S'] if n in res['W']]
d=[res['S'][n]-res['W'][n] for n in pairs]
print('pairs',len(pairs),'drop sum S mean %.0f  W mean %.0f'%(st.mean(res['S'][n] for n in pairs),st.mean(res['W'][n] for n in pairs)))
print('paired diff %.0f se %.0f'%(st.mean(d),st.stdev(d)/len(d)**.5))
print('moves with drop>=150: S %d/%d  W %d/%d'%(big['S'],cnt['S'],big['W'],cnt['W']))
# value trajectory (black view = G2) at black-to-move positions
for s in range(6,19,2):
    a=[G[(n,'S')][s] for n in pairs if s in G[(n,'S')]]; b=[G[(n,'W')][s] for n in pairs if s in G[(n,'W')]]
    print('stones',s,'G2 value S %.0f W %.0f'%(st.mean(a),st.mean(b)))
