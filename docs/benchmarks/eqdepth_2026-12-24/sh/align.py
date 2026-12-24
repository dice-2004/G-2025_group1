# 16.141 深さの数え方をそろえる: 名目の深さ d で読んだ木の、節点の実際の手数 (根からの手数) の平均。G2 は make rdump の SH 行、Rapfi は RAPFI_SHDUMP の SH 行 (16.131 と同じ定義)。
# usage: align.py OUT.json STEP   (pos.tsv から、相手の四がなく 100 万ノードの読みで詰みの出ない局面を STEP おきに)
import sys, json, re, subprocess, tempfile
from multiprocessing import Pool
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd
G2R = '/home/user/diag/eqd/sh/g2-test-rdump'
WRAP = '/home/user/diag/sw/s1sh.sh'
def parse(err):
    sh = {}
    for l in err.splitlines():
        t = l.split()
        if t and t[0] == 'SH': sh[int(t[1])] = [float(x) for x in t[2:]]
    return sh
def run(job):
    pid, mv, eng, d = job
    s = eqd.mstr(mv)
    if eng == 'g2':
        o = subprocess.run([G2R, 'timed', 'renju', '600000', '1'], input=s + '\n', capture_output=True, text=True,
                           env={'G2_DEPTH': str(d), 'G2_PARAMS': 'vct_pct=0,ts_pct=0', 'G2_TTMB': '64'})
        return pid, eng, d, parse(o.stderr)
    n = len(mv)
    inp = 'START 15\nINFO timeout_turn 600000\nINFO timeout_match 100000000\nINFO time_left 100000000\nINFO rule 4\nINFO max_depth %d\nBOARD\n' % d
    inp += ''.join('%d,%d,%d\n' % (a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(mv)) + 'DONE\n'
    with tempfile.TemporaryFile(mode='w+') as ef:
        p = subprocess.Popen([WRAP], cwd='/home/user/rapfi-bin', stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=ef, text=True)
        p.stdin.write(inp); p.stdin.flush()
        for l in p.stdout:
            if re.fullmatch(r'\d+,\d+', l.strip()): break
        p.stdin.write('END\n'); p.stdin.close(); p.wait()
        ef.seek(0); sh = parse(ef.read())
    return pid, eng, d, sh
if __name__ == '__main__':
    out, step = sys.argv[1], int(sys.argv[2])
    P = eqd.read_pos('/home/user/diag/eqd/pos.tsv')
    dec = set()
    for f in ['/home/user/diag/eqd/r_g2n.jsonl', '/home/user/diag/eqd/r_swn.jsonl']:
        for l in open(f):
            r = json.loads(l)
            if r.get('move') is None or abs(r.get('score', 0)) >= 29000 or r.get('nodes', 0) == 0: dec.add(r['pid'])
    ok = [pid for pid in sorted(P) if pid not in dec and not (eqd.five_threats(P[pid], 1) or eqd.five_threats(P[pid], 2))][::step]
    jobs = [(pid, P[pid], 'g2', d) for d in (8, 10, 12) for pid in ok] + [(pid, P[pid], 'sw', d) for d in (12, 16, 20) for pid in ok]
    with Pool(2) as pl: R = pl.map(run, jobs)
    json.dump([[pid, eng, d, {str(k): v for k, v in sh.items()}] for pid, eng, d, sh in R], open(out, 'w'))
    import collections
    agg = collections.defaultdict(lambda: [0.0, 0.0, 0.0, 0.0])
    for pid, eng, d, sh in R:
        for p, v in sh.items():
            a = agg[(eng, d)]
            a[0] += p * v[0]; a[1] += v[0]; a[2] += p * v[1]; a[3] += v[1]
    print('局面', len(ok))
    for k in sorted(agg):
        a = agg[k]
        print(k, '入った節点の手数の平均 %.2f  葉の手数の平均 %.2f  (入った %d 葉 %d / 局面)' % (a[0] / max(a[1], 1), a[2] / max(a[3], 1), a[1] / len(ok), a[3] / len(ok)))
