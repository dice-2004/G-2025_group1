import sys,subprocess
def I(x):
    try: return int(x)
    except: return None
rows=[]
for f in sys.argv[1:]:
    for l in list(open(f))[1:]:
        r=l.rstrip('\n').split('\t'); v=[I(x) for x in r[5:9]]
        if None in v: continue
        d3,d10=v[1]-v[0],v[3]-v[2]   # b - a
        if d3>=50 and d10>=50: good,bad=r[4],r[3]
        elif d3<=-50 and d10<=-50: good,bad=r[3],r[4]
        else: continue
        rows.append((r[2],good,bad))
print('stable',len(rows))
inp="".join("%s\t%s\t%s\n"%x for x in rows)
out=subprocess.run(['/home/user/work/wt_e4/engine/build/g2-test','pairfeat','renju'],input=inp,capture_output=True,text=True).stdout.splitlines()
names=['static','xq2','xq4']
for k in range(3):
    ok=tie=0
    for l in out:
        g,b=[list(map(int,s.split())) for s in l.split('\t')]
        if g[k]==b[k]: tie+=1
        elif g[k]>b[k]: ok+=1
    print('%s %d/%d correct (ties %d) -> %.3f'%(names[k],ok,len(out),tie,(ok+tie/2)/len(out)))
open('uset.tsv','w').write("".join("%d\t%s\t%s\t%s\n"%(i,p,g,b) for i,(p,g,b) in enumerate(rows)))
