#!/usr/bin/env python3
# 長い詰みの局面集 (行: 手順<TAB>+Mnn<TAB>出所、攻め側の手番) で、詰みを見つけるかを記録する。
#   G2: g2-test timed (G2_NODES)。根の詰め探索込み (ms = 3000、3 秒の対局と同じ持ち時間) と、本体の探索だけ (vct_pct=0,ts_pct=0)
#   Rapfi + G2 の評価式 (sw1 = RAPFI_SWAP=1、pre_delay 0.15): 100 万ノード
# usage: check.py set.txt out.tsv   (env G2TEST, RAPFI_SW1, J)
import sys, os, re, subprocess
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collect
G2 = os.environ.get('G2TEST', '/home/user/work/bin/g2t-sd')

def g2_mate(pos, nodes, params=None, ms=3000):
    env = dict(os.environ, G2_NODES=str(nodes), G2_VERBOSE='1')
    if params: env['G2_PARAMS'] = params
    r = subprocess.run([G2, 'timed', 'renju', str(ms), '1'], input=pos + '\n', capture_output=True, text=True, env=env, timeout=600)
    for l in r.stderr.splitlines():
        m = re.match(r'depth\s+(\d+).*?score\s+(-?\d+)', l)
        if m and int(m.group(2)) > 29000: return 1
    last = r.stdout.strip().split()
    return int(len(last) > 1 and int(last[1]) > 29000)

def work(line):
    f = line.rstrip('\n').split('\t'); pos = f[0]
    mv = [tuple(map(int, s.split(','))) for s in pos.split()]
    out = [f[2] if len(f) > 2 else '', f[1]]
    for n in (1000000, 4000000):
        out.append(g2_mate(pos, n))
    for n in (1000000, 4000000):
        out.append(g2_mate(pos, n, 'vct_pct=0,ts_pct=0'))
    ev, _, _ = collect.rapfi(mv, 1000000)
    out.append(int(ev is not None and ev > 29000))
    return '\t'.join(map(str, out))

if __name__ == '__main__':
    L = [l for l in open(sys.argv[1]) if l.strip() and not l.startswith('#')]
    with Pool(int(os.environ.get('J', 2))) as p, open(sys.argv[2], 'w') as f:
        f.write('id\tmate\tg2_1m\tg2_4m\tg2rs_1m\tg2rs_4m\tsw1_1m\n')
        for r in p.imap(work, L): f.write(r + '\n'); f.flush()
