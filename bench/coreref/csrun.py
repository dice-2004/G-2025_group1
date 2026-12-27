#!/usr/bin/env python3
"""新しい芯 cs (p_cs=1) を段ごとに動かし、cref.py と同じ形の結果を残す (同じ局面・同じノード数で R-core と比べる)。
  csrun.py OUT.jsonl POS STAGES NODES [-P 4]     NODES が負なら深さ −NODES まで。STAGES: C0..C6 (p_cs_off は cref.CABL と同じ)。環境 G2BIN = 芯の入った g2-test
版の名前は cs:C6 のように付く。すぐの勝ちなどで読まない局面も残す。"""
import sys, os, json
from multiprocessing import Pool
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..', 'eqdepth'))
import eqd, cref

def job(a):
    pid, mv, st, nodes = a
    r = eqd.g2_search(mv, nodes=max(nodes, 0), depth=max(-nodes, 0), params='cs=1,cs_off=%d' % cref.CABL[st]) or {'move': None}
    if r.get('reason') == 'search': raise SystemExit('cs でない探索が動いた: G2BIN が芯の入った版か確かめる (%s)' % eqd.G2BIN)
    return dict(pid=pid, eng='cs:' + st, st=st, d=0, nodes_lim=nodes, **r)

def main():
    if not os.environ.get('G2BIN'): raise SystemExit('G2BIN (芯の入った g2-test) を指定する')
    a = sys.argv[1:]; P = 4
    if '-P' in a: i = a.index('-P'); P = int(a[i + 1]); del a[i:i + 2]
    out, pos, stages, nodes = a[0], cref.load_pos(a[1]), a[2].split(','), int(a[3])
    with Pool(P) as pool, open(out, 'w') as f:
        for r in pool.imap_unordered(job, [(p, m, s, nodes) for s in stages for p, m in pos]):
            f.write(json.dumps(r) + '\n'); f.flush()

if __name__ == '__main__': main()
