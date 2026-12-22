import csv,sys,collections,statistics as st
rows=list(csv.DictReader(open(sys.argv[1]),delimiter='\t'))
N=sys.argv[2].split(',') if len(sys.argv)>2 else ['3000000','10000000']
def I(x):
    try: return int(x)
    except: return None
def err(r,n):
    l,b=I(r['loss_'+n]),I(r['before_'+n])
    return l is not None and b is not None and l>=150 and r['move']!=r['best_'+n] and -1000<b<1000
games=collections.defaultdict(list)
for r in rows: games[r['id']].append(r)
res={g:v[0]['result'] for g,v in games.items()}
print('games',len(games),collections.Counter(res.values()))
bands=[(1,20),(21,35),(36,60),(61,999)]
def band(p):
    for a,b in bands:
        if a<=p<=b: return '%d-%d'%(a,b)
cnt=collections.Counter(); moves=collections.Counter()
for r in rows:
    grp=('L' if r['result']=='L' else 'WD', r['mover'])
    p=int(r['ply']); bd=band(p)
    b10=I(r['before_'+N[-1]])
    if b10 is None or not (-1000<b10<1000): continue
    moves[grp+(bd,)]+=1; moves[grp+('all',)]+=1
    e3,e10=err(r,N[0]),err(r,N[-1])
    for k,v in (('e3',e3),('e10',e10),('both',e3 and e10)):
        if v: cnt[grp+(bd,k)]+=1; cnt[grp+('all',k)]+=1
print('undecided-zone moves (|10M before|<1000) and errors (loss>=150, move!=best): e3 / e10 / both')
for grp in (('L','g2'),('L','opp'),('WD','g2'),('WD','opp')):
    ng=sum(1 for g in res if (res[g]=='L')==(grp[0]=='L'))
    line=[]
    for bd in ['%d-%d'%b for b in bands]+['all']:
        m=moves[grp+(bd,)]
        line.append('%s: %d mv, %d/%d/%d'%(bd,m,cnt[grp+(bd,'e3')],cnt[grp+(bd,'e10')],cnt[grp+(bd,'both')]))
    print(grp,'games',ng,'| both per game %.2f'%(cnt[grp+('all','both')]/max(ng,1)),'|',' ; '.join(line))
# decided ply (10M) from eventual loser's view
dec=[];openlost=[];firstev=[]
for g,v in games.items():
    r0=v[0]
    if r0['result']=='D': continue
    loser='g2' if r0['result']=='L' else 'opp'
    seq=[]
    for r in v:
        b=I(r['before_'+N[-1]])
        if b is None: continue
        seq.append((int(r['ply']), b if r['mover']==loser else -b))
    firstev.append((g,r0['result'],seq[0][1]))
    d=None
    for i,(p,x) in enumerate(seq):
        if x<=-1000 and all(y<=-300 for _,y in seq[i:]): d=p; break
    if d is None: d=seq[-1][0]
    if seq[0][1]<=-1000: openlost.append(g)
    dec.append((g,r0['result'],d))
print('decided ply (10M, loser<=-1000 and never above -300 after):',sorted(d for _,_,d in dec))
print('median decided ply L games',st.median([d for _,r,d in dec if r=='L']))
print('opening-lost games (first position <= -1000 for loser):',openlost)
print('first-position eval from eventual loser (10M):',sorted(x for _,_,x in firstev))
