#!/usr/bin/env python3
# 15.62: 時間で直らない悪手の局面を、(a) 古典 Rapfi (判定) の浅い/深いノード、(b) G2 の評価式を入れた Rapfi (sw1) で解かせる。
# usage: bench/core_check.py in.tsv out.tsv  (in = drops.py の行: 手順, G2 の手, 判定の手, ...)   env J (既定 2), RAPFI_CL (古典 Rapfi のディレクトリ), RAPFI_SW1 (bench/rapfi_g2swap.patch を当てた Rapfi)
import sys, os, re, time
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from engine import Engine
EV = re.compile(r"Eval ([+-]?M?\d+)")
ENG = {'cl': (os.environ.get('RAPFI_CL', '/home/user/rapfi-bin'), {}, 0.05), 'sw1': (os.environ.get('RAPFI_SW1', '/home/user/rapfi-sw1'), {'RAPFI_SWAP': '1'}, 0.15)}
def val(v):
    if v is None: return None
    s = v.lstrip('+')
    if s.startswith('M'): return 20000
    if s.startswith('-M'): return -20000
    return int(s)
def ask(kind, moves, nodes):
    d, env, pd = ENG[kind]; log = []
    old = dict(os.environ); os.environ.update(env)
    e = Engine(os.path.join(d, 'pbrain-rapfi'), cwd=d, name=kind, log=log, pre_delay=pd)
    os.environ.clear(); os.environ.update(old)
    try:
        e.start(size=15, timeout_turn=900000, rule=4, extra_info={'max_node': nodes})
        n = len(moves)
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 900)
    except Exception as ex:
        return 'err', None
    finally:
        e.close()
    ev = None
    for l in log:
        m = EV.search(l)
        if m: ev = m.group(1)
    return '%d,%d' % (x, y), val(ev)
def mv(s): return [tuple(map(int, t.split(','))) for t in s.split()]
def job(c):
    pos, g2, jm = c[0], c[1], c[2]
    P = mv(pos); out = list(c[:7])
    for kind, nodes in (('cl', 300000), ('cl', 3000000), ('cl', 10000000)):
        b, vb = ask(kind, P, nodes)
        _, va = ask(kind, P + mv(g2), nodes)   # G2 の手の後 (相手から)
        out += [b, str(vb), str(None if va is None else -va)]
    for nodes in (6000000, 20000000):
        b, vb = ask('sw1', P, nodes); out += [b, str(vb)]
    return out
if __name__ == '__main__':
    rows = [l.rstrip('\n').split('\t') for l in open(sys.argv[1]) if l.strip()]
    hdr = ['pos', 'g2', 'judge', 'drop', 'before', 'after', 'tag'] + ['cl%s_%s' % (n, k) for n in ('300k', '3m', '10m') for k in ('best', 'v', 'v_after_g2')] + ['sw1_6m', 'sw1_6m_v', 'sw1_20m', 'sw1_20m_v']
    with Pool(int(os.environ.get('J', 2))) as pool, open(sys.argv[2], 'w') as f:
        f.write('\t'.join(hdr) + '\n')
        for r in pool.imap(job, rows):
            f.write('\t'.join(r) + '\n'); f.flush()
