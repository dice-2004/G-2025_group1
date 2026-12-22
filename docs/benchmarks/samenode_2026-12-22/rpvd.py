import sys,subprocess,re
cv=lambda s:'%d,%d'%(ord(s[0])-65,int(s[1:])-1)
def rapfi_iters(moves, nodes, wrap='/home/user/diag/sw/s1.sh', detail=1):
    n=len(moves)
    inp='START 15\nINFO timeout_turn 600000\nINFO timeout_match 100000000\nINFO time_left 100000000\nINFO rule 4\nINFO max_node %d\nINFO show_detail %d\nBOARD\n'%(nodes,detail)
    inp+=''.join('%d,%d,%d\n'%(a,b,1 if (i%2)==(n%2) else 2) for i,(a,b) in enumerate(moves))+'DONE\n'
    p=subprocess.Popen([wrap],cwd='/home/user/rapfi-bin',stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
    p.stdin.write(inp); p.stdin.flush()
    out=[]
    for l in p.stdout:
        l=l.strip(); out.append(l)
        if re.fullmatch(r'\d+,\d+',l): break
    p.stdin.write('END\n'); p.stdin.close(); p.wait()
    return out
if __name__=='__main__':
    mv=[tuple(map(int,x.split(','))) for x in open('sep_in.txt').readline().split('\t')[1].split()]
    for l in rapfi_iters(mv,300000)[-25:]: print(l[:220])
