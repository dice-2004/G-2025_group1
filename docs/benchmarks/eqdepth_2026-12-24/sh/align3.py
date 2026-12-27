# 16.141 深さの数え方 (続き): align.py と同じ 61 局面で、ほかの深さと、部品を切った版の木の形を数える。
# usage: align2.py OUT.json SPEC [SPEC ...]   SPEC = eng@d1,d2,...  (eng = g2[:G2_PARAMS] / sw[:RAPFI_ABL])
import sys, json, re, os, subprocess, tempfile
from multiprocessing import Pool
sys.path.insert(0, '/home/user/repo/bench/eqdepth'); sys.path.insert(0, '/home/user/diag/eqd/sh')
import eqd
from align import parse, G2R
WRAP = '/home/user/diag/eqd/sh/swsh.sh'
def run(job):
    pid, mv, eng, d = job
    s = eqd.mstr(mv)
    if eng.startswith('g2'):
        prm = 'vct_pct=0,ts_pct=0' + (',' + eng.split(':', 1)[1] if ':' in eng else '')
        o = subprocess.run([G2R, 'timed', 'renju', '600000', '1'], input=s + '\n', capture_output=True, text=True,
                           env={'G2_DEPTH': str(d), 'G2_PARAMS': prm, 'G2_TTMB': '64'})
        return pid, eng, d, parse(o.stderr)
    abl = eng.split(':', 1)[1] if ':' in eng else '0'
    n = len(mv)
    inp = 'START 15\nINFO timeout_turn 600000\nINFO timeout_match 100000000\nINFO time_left 100000000\nINFO rule 4\nINFO max_depth %d\nBOARD\n' % d
    inp += ''.join('%d,%d,%d\n' % (a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(mv)) + 'DONE\n'
    env = dict(os.environ, RAPFI_ABL=abl)
    with tempfile.TemporaryFile(mode='w+') as ef:
        p = subprocess.Popen([WRAP], cwd='/home/user/rapfi-bin', stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=ef, text=True, env=env)
        p.stdin.write(inp); p.stdin.flush()
        for l in p.stdout:
            if re.fullmatch(r'\d+,\d+', l.strip()): break
        p.stdin.write('END\n'); p.stdin.close(); p.wait()
        ef.seek(0); sh = parse(ef.read())
    return pid, eng, d, sh
if __name__ == '__main__':
    out = sys.argv[1]
    P = eqd.read_pos('/home/user/diag/eqd/pos.tsv')
    pids = json.load(open(os.environ['PIDS'])) if os.environ.get('PIDS') else sorted(set(x[0] for x in json.load(open('/home/user/diag/eqd/sh/align.json'))))
    done = set()
    if os.path.exists(out):
        for l in open(out): r = json.loads(l); done.add((r[0], r[1], r[2]))
    jobs = []
    for spec in sys.argv[2:]:
        eng, ds = spec.split('@')
        jobs += [(pid, P[pid], eng, int(d)) for d in ds.split(',') for pid in pids if (pid, eng, int(d)) not in done]
    print('jobs', len(jobs), flush=True)
    with Pool(int(os.environ.get('NP', '2'))) as pl, open(out, 'a') as fo:
        for pid, eng, d, sh in pl.imap_unordered(run, jobs):
            fo.write(json.dumps([pid, eng, d, {str(k): v for k, v in sh.items()}]) + '\n'); fo.flush()
