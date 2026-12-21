import sys,json,collections
sys.path.insert(0,'/home/user/diag/tr')
pos={}
for l in open('d62.txt'):
    p,k,tag=l.rstrip('\n').split('\t'); pos[k]=(p,tag.split('|'))
known={}  # (k,move)->value G2 persp
for k,(p,t) in pos.items():
    col,gm,rm,ply,A,B=t; known[(k,rm)]=int(A); known[(k,gm)]=int(B)
for l in open('jo.tsv'):
    fn,k,m,A,B,v=l.rstrip('\n').split('\t')
    if v!='None': known[(k,m)]=int(v)
for fn in sys.argv[2:]:
    for l in open(fn):
        k,m,v=l.rstrip('\n').split('\t')
        if v!='None': known[(k,m)]=int(v)
rows=[]
for l in open(sys.argv[1]):
    k,fin,last,hist=l.rstrip('\n').split('|')
    F=fin.split()[0]; L=last.split()[0]; H=hist.split()
    V=collections.Counter(H[-5:]).most_common(1)[0][0] if H else F
    rows.append((k,F,L,V))
need=sorted({(k,m) for k,F,L,V in rows for m in (F,L,V) if (k,m) not in known})
if '--need' in sys.argv[0:1] or len(sys.argv)>1 and sys.argv[-1]=='--need': pass
json.dump(need,open('need.json','w'))
print('need',len(need))
res=collections.defaultdict(list)
for k,F,L,V in rows:
    A=int(pos[k][1][4])
    for name,m in (('final',F),('last',L),('vote5',V),('game',pos[k][1][1])):
        if (k,m) in known: res[name].append(max(0,A-known[(k,m)]))
for name,v in res.items():
    print(name,'n',len(v),'mean loss %.0f'%(sum(min(x,1000) for x in v)/len(v)),'bad(>=150)',sum(1 for x in v if x>=150),'good(<75)',sum(1 for x in v if x<75))
