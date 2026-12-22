# G2 が実際に打った手のうち孤立した四 (pat4[me]==P4_BLOCK4, pat4[op]==NONE) がどれだけあるか (16.132)
import json,subprocess,sys
BIN='/home/user/diag/bin/ne/g2-test'
rows=[];meta=[]
for run in sys.argv[1:]:
    for l in open('/home/user/diag/res/%s/games.jsonl'%run):
        g=json.loads(l); seq=g['opening']+g['moves']; me=run
        g2black = g['black']==run
        for i in range(len(g['opening']),len(seq)):
            black_to_move = (i%2==0)
            if black_to_move!=g2black: continue
            rows.append(' '.join('%d,%d'%(x,y) for x,y in seq[:i])); meta.append((run,g['id'],i,tuple(seq[i]),g2black,g['winner']==('black' if g2black else 'white'),g['times'][i-len(g['opening'])]))
out=subprocess.run([BIN,'candfeat','renju'],input='\n'.join(rows)+'\n',capture_output=True,text=True).stdout.splitlines()
assert len(out)==len(rows),(len(out),len(rows))
n=0; four=0; lone=0; lone_win=0; lone_list=[]
for (run,gid,i,mv,blk,won,t),o in zip(meta,out):
    d={}
    for tok in o.split():
        a,b,c,*_=tok.split(':'); d[a]=(int(b),int(c))
    k='%d,%d'%mv
    if k not in d: continue
    n+=1; pm,po=d[k]
    if pm>=8: four+=1
    if pm==8 and po==0:
        lone+=1; lone_win+=won; lone_list.append((run,gid,i,k,'B' if blk else 'W',won,t))
print('G2 moves',n,'fours',four,'lone fours',lone,'(in games G2 won %d)'%lone_win)
for x in lone_list[:40]: print(*x)
import collections
c=collections.Counter()
for run,gid,i,k,col,won,t in lone_list:
    c[(t>1.0, won, col)]+=1
print('thinking(>1s)/instant x won/lost x color:'); 
for k in sorted(c): print(k,c[k])
plies=[i for run,gid,i,k,col,won,t in lone_list if t>1.0]
import statistics
print('ply of thinking lone fours: median',statistics.median(plies),'<=40:',sum(p<=40 for p in plies),'41-80:',sum(40<p<=80 for p in plies),'>80:',sum(p>80 for p in plies))
