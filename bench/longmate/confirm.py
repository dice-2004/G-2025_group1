#!/usr/bin/env python3
# 1M の審判で選んだ候補を 200 万ノードの審判で読み直し、相手の詰みの手数を確かめる (16.104 の wk1 と同じ 200 万ノード)
import sys, os
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collect
def work(line):
    f = line.rstrip('\n').split('\t')
    mv = [tuple(map(int, s.split(','))) for s in f[0].split()]
    va = collect.value_after(mv, 2000000)
    return line.rstrip('\n') + '\t' + str(va)
L = [l for l in open(sys.argv[1]) if l.strip()]
with Pool(int(os.environ.get('J', 4))) as p, open(sys.argv[2], 'w') as f:
    for r in p.imap(work, L): f.write(r + '\n'); f.flush()
