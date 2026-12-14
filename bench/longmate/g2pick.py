#!/usr/bin/env python3
# back.py の結果の局面 (G2 の手番) で、G2 (既定、根の詰め探索込み、持ち時間 3000 ms) が N ノードで選ぶ手 (15.49)
# usage: g2pick.py back.jsonl out.tsv  env NODES (既定 1000000,4000000,16000000), J
import sys, os, json
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mecheck
def work(a):
    i, pos, n = a
    m, v, why, sc = mecheck.run1(pos, n, 'rs=1')
    return i, n, m, v, why
if __name__ == '__main__':
    D = [json.loads(l) for l in open(sys.argv[1])]
    NS = [int(x) for x in os.environ.get('NODES', '1000000,4000000,16000000').split(',')]
    jobs = [(d['id'], d['pos'], n) for d in D if d.get('j') is not None for n in NS]
    with Pool(int(os.environ.get('J', 4))) as pl, open(sys.argv[2], 'w') as f:
        for r in pl.imap_unordered(work, jobs): f.write('\t'.join(map(str, r)) + '\n'); f.flush()
