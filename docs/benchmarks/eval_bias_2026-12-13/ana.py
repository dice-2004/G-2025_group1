import statistics as st
P=[l.strip() for l in open('pos.txt')]
C=[list(map(int,l.split())) for l in open('census.txt')]
R=[l.split() for l in open('rap300k.txt')]
S=[l.split() for l in open('g2s30k.txt')]
n=len(R)
def rv(s):
    if s in('None','error'): return None
    if 'M' in s: return None
    return int(s)
rows=[]
for i in range(n):
    c=C[i]; ev=c[2]; me=c[3:15]; op=c[15:27]
    r=rv(R[i][1]); s=int(S[i][1])
    if r is None or abs(s)>20000: continue
    me=[0]+me; op=[0]+op
    if me[12] or op[12]: continue   # a four on board (win or forced block)
    rows.append(dict(r=r,st=ev,sh=s,me3=me[5]+me[6]+me[7],op3=op[5]+op[6]+op[7],me4=me[8]+me[9]+me[10],op4=op[8]+op[9]+op[10],mo3=me[11],oo3=op[11],ply=len(P[i].split())))
print('usable',len(rows),'of',n)
q=[x for x in rows if abs(x['r'])<1500]
for key in('st','sh'):
    k=sum(x[key]*x['r'] for x in q)/sum(x['r']**2 for x in q)
    med=st.median([x[key]/x['r'] for x in q if abs(x['r'])>=100])
    print(f"scale {key}: LS k={k:.2f} median ratio={med:.2f}")
import sys
K={'st':float(sys.argv[1]),'sh':float(sys.argv[2])}
def grp(name,f):
    print(f"\n== {name}")
    print("bin        n   meanR   st/k-R   sh/k-R   slope_st slope_sh")
    for b,lo,hi in [('0',0,0),('1-2',1,2),('3-5',3,5),('6+',6,99)]:
        s=[x for x in rows if lo<=f(x)<=hi and abs(x['r'])<3000]
        if len(s)<8: continue
        mr=st.mean(x['r'] for x in s)
        d1=st.mean(x['st']/K['st']-x['r'] for x in s); d2=st.mean(x['sh']/K['sh']-x['r'] for x in s)
        den=sum(x['r']**2 for x in s) or 1
        s1=sum(x['st']*x['r'] for x in s)/den/K['st']; s2=sum(x['sh']*x['r'] for x in s)/den/K['sh']
        print(f"{b:6s} {len(s):5d} {mr:7.0f} {d1:8.0f} {d2:8.0f} {s1:8.2f} {s2:8.2f}")
grp('手番側 (me) の 三を作れる点',lambda x:x['me3'])
grp('相手 (op) の 三を作れる点',lambda x:x['op3'])
grp('手番側 の 四を作れる点',lambda x:x['me4'])
grp('相手 の 四を作れる点',lambda x:x['op4'])
grp('手番側 の 活三 (達四の点の数)',lambda x:x['mo3'])
grp('相手 の 活三 (達四の点の数)',lambda x:x['oo3'])
grp('差: 手番側の脅威点 − 相手の脅威点 (三+四)',lambda x:max(0,min(99,(x['me3']+x['me4'])-(x['op3']+x['op4'])+3)) )
print("\n== SE of sh residual")
for name,f in [('diff',lambda x:max(0,min(99,(x['me3']+x['me4'])-(x['op3']+x['op4'])+3))),('op4',lambda x:x['op4']),('me4',lambda x:x['me4'])]:
    for b,lo,hi in [('0',0,0),('1-2',1,2),('3-5',3,5),('6+',6,99)]:
        s=[x['sh']/K['sh']-x['r'] for x in rows if lo<=f(x)<=hi and abs(x['r'])<3000]
        if len(s)>8: print(name,b,len(s),round(st.mean(s)),round(st.stdev(s)/len(s)**.5))
