import json,sys
f,name=sys.argv[1],sys.argv[2]; r={'b':[0,0],'w':[0,0]}
for l in open(f):
    g=json.loads(l); c='b' if g['black']==name else 'w'
    s=0.5 if g['winner'] not in('black','white') else float((g['winner']=='black')==(c=='b'))
    r[c][0]+=s; r[c][1]+=1
print(name,'total %.1f/%d black %.1f/%d white %.1f/%d'%(r['b'][0]+r['w'][0],r['b'][1]+r['w'][1],*r['b'],*r['w']))
