#!/usr/bin/env python3
# G2 (ME など) が詰みと言った局面を、攻め = G2、受け = 審判 sw1 で指し進めて、本当に五ができるか確かめる (15.48)
# usage: playout.py in.tsv out.tsv  (1 列目 = 手順、攻め側の手番)  env G2NODES (4000000) PARAMS (ME) JNODES (2000000) PLIES (60) J
import sys, os, subprocess
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collect, mecheck
GN = int(os.environ.get('G2NODES', 4000000)); JN = int(os.environ.get('JNODES', 2000000))
PAR = os.environ.get('PARAMS', mecheck.ME); PL = int(os.environ.get('PLIES', 60))

def five(mv, n):
    S = set(mv[n % 2::2])
    x, y = mv[n]
    for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1)):
        c = 1
        for s in (1, -1):
            k = 1
            while (x + s * k * dx, y + s * k * dy) in S: c += 1; k += 1
        if c >= 5: return True
    return False

def work(a):
    i, pos = a
    mv = [tuple(map(int, s.split(','))) for s in pos.split()]
    att = len(mv) % 2
    for _ in range(PL):
        if len(mv) % 2 == att:
            m, v, why, sc = mecheck.run1(' '.join(f'{x},{y}' for x, y in mv), GN, PAR)
            m = tuple(map(int, m.split(',')))
        else:
            ev, m, nn = collect.rapfi(mv, JN)
            if m is None: return i, 'err', len(mv)
        if m in mv: return i, 'illegal', len(mv)
        mv.append(m)
        if five(mv, len(mv) - 1): return i, 'att' if (len(mv) - 1) % 2 == att else 'def', len(mv)
    return i, 'none', len(mv)

if __name__ == '__main__':
    L = [l.rstrip('\n').split('\t')[0] for l in open(sys.argv[1]) if l.strip()]
    with Pool(int(os.environ.get('J', 4))) as pl, open(sys.argv[2], 'w') as f:
        for i, r, n in pl.imap_unordered(work, list(enumerate(L))):
            f.write(f'{i}\t{r}\t{n}\n'); f.flush()
