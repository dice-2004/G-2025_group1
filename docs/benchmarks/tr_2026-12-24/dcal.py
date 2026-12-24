# 100 万ノードで届く深さ (486 局面、根の詰み探索なし vct_pct=0,ts_pct=0)。usage: dcal.py BIN P TAG PARAMS [STEP]
import sys, os, subprocess, json
from multiprocessing import Pool
BIN, P, TAG, PAR = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
STEP = int(sys.argv[5]) if len(sys.argv) > 5 else 1
D = '/home/user/repo/docs/benchmarks/treeshape_2026-12-22'
IDX = [int(x) for x in open(D + '/idx486.txt') if x.strip()][::STEP]
L = [l.rstrip('\n').split('\t') for l in open(D + '/sh_in.txt')]
def run(i):
    par = 'vct_pct=0,ts_pct=0' + (',' + PAR if PAR else '')
    o = subprocess.run([BIN, 'timed', 'renju', '600000', '1'], input=L[i][1] + '\n', capture_output=True, text=True,
                       env={'G2_NODES': '1000000', 'G2_PARAMS': par})
    for l in o.stdout.splitlines():
        t = l.split()
        if len(t) >= 5 and ',' in t[0]: return i, t[0], int(t[1]), int(t[2]), int(t[3]), int(t[4])
    return i, None, 0, 0, 0, 0
if __name__ == '__main__':
    with Pool(P) as p: R = p.map(run, IDX)
    json.dump(R, open(f'd_{TAG}.json', 'w'))
    ok = [r for r in R if r[1]]
    n = len(ok); dep = sum(r[3] for r in ok) / n; nodes = sum(r[4] for r in ok) / n; ms = sum(r[5] for r in ok) / n
    print(f'{TAG} [{PAR}] pos {n} depth {dep:.3f} nodes {nodes:.0f} ms {ms:.0f} nps {nodes/ms*1000:.0f}')
