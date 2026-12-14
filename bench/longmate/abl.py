#!/usr/bin/env python3
# 長い詰みの局面集で、Rapfi (G2 の評価式 sw1) の探索の部品を 1 つずつ外したときに詰みを見つけるか (THINKING_LOG 15.46)
# Rapfi = bench/rapfi_g2swap.patch + bench/rapfi_ablation.patch を当てたローカルのビルド (engine/ には何も入れない)
# usage: abl.py set.txt out.tsv "swap:abl" ...   (env RAPFI_ABLDIR, NODES, J)
import sys, os, re, time
from multiprocessing import Pool
sys.path.insert(0, os.environ.get('G2_BENCH', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
from engine import Engine
D = os.environ.get('RAPFI_ABLDIR', '/home/user/rapfi-abl'); N = int(os.environ.get('NODES', 1000000))
EV = re.compile(r"Eval ([+-]?M?\d+)")

def rapfi(moves, swap, abl):
    os.environ['RAPFI_SWAP'] = str(swap); os.environ['RAPFI_ABL'] = str(abl)
    log = []
    e = Engine(os.path.join(D, 'pbrain-rapfi'), cwd=D, name='r', log=log, pre_delay=0.15)
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info={'max_node': N})
        n = len(moves)
        e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 600)
    except Exception:
        return 'err'
    finally:
        e.close()
    ev = None
    for l in log:
        m = EV.search(l)
        if m: ev = m.group(1)
    return ev

def work(a):
    i, line, cfg = a
    mv = [tuple(map(int, s.split(','))) for s in line.split('\t')[0].split()]
    s, b = cfg.split(':')
    ev = rapfi(mv, s, b)
    return i, cfg, int(ev is not None and ev.lstrip('+').startswith('M')), ev

if __name__ == '__main__':
    L = [l.rstrip('\n') for l in open(sys.argv[1]) if l.strip()]
    cfgs = sys.argv[3:]
    jobs = [(i, l, c) for c in cfgs for i, l in enumerate(L)]
    with Pool(int(os.environ.get('J', 4))) as p, open(sys.argv[2], 'a') as f:
        for i, c, m, ev in p.imap_unordered(work, jobs):
            f.write(f'{i}\t{c}\t{m}\t{ev}\n'); f.flush()
