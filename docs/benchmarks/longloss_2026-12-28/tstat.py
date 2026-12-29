# 1 手の平均時間 (開局の手数の偶奇を見て、手番を合わせる): python3 tstat.py games.jsonl[.gz] ...
import json,collections,sys,gzip
t=collections.defaultdict(list)
for f in sys.argv[1:]:
  for l in (gzip.open(f,'rt') if f.endswith('.gz') else open(f)):
    g=json.loads(l);o=len(g['opening'])
    for i,x in enumerate(g['times']): t[g['black'] if (o+i)%2==0 else g['white']].append(x)
print({k:(len(v),round(sum(v)/len(v),3),max(v)) for k,v in t.items()})
