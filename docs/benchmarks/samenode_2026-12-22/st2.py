# 16.128 step 2: G2-only error positions. Rapfi(+G2 eval) per-depth switch, refutation line of G2's move, G2 trace along it
import sys, os, json, re
sys.path.insert(0, '/home/user/repo/bench/shallowdeep'); sys.path.insert(0, '/home/user/diag/t13')
os.environ.setdefault('TR', '/home/user/diag/bin/trace/g2-test-trace')
os.environ.setdefault('NS', '1000000'); os.environ.setdefault('MS', '600000')
import an
an.TR = os.environ['TR']; an.NS = int(os.environ['NS']); an.MS = int(os.environ['MS'])
from rpvd import rapfi_iters
from multiprocessing import Pool
N = int(os.environ.get('RN', 1000000))
def riters(moves):
    mv = [tuple(map(int, x.split(','))) for x in moves.split()]
    out = rapfi_iters(mv, N, detail=2); its = []; cur = {}
    for l in out:
        t = l.split()
        if len(t) >= 2 and t[0] == 'INFO':
            if t[1] == 'DEPTH': cur = {'d': int(t[2])}
            elif t[1] == 'EVAL': cur['v'] = t[2]
            elif t[1] == 'BESTLINE': cur['pv'] = t[2:]
            elif t[1] == 'PV' and t[2] == 'DONE' and 'pv' in cur: its.append(cur); cur = {}
    return its
def env_g2(moves):
    # G2's own iteration list (non-trace build, solvers off)
    import subprocess
    e = dict(os.environ, G2_NODES=str(N), G2_PARAMS='vct_pct=0,ts_pct=0', G2_VERBOSE='1')
    p = subprocess.run(['/home/user/repo/engine/build/g2-test', 'timed', 'renju', '600000', '1'], input=moves + '\n', capture_output=True, text=True, env=e)
    return [(d, pv[0], sc) for d, sc, pv in an.iters(p.stderr)]
def one(row):
    try:
        tag, moves, S, D = row
        r = dict(tag=tag, moves=moves, S=S, D=D)
        it = riters(moves); r['r_its'] = [(x['d'], x['pv'][0], x.get('v')) for x in it]
        k = len(it)
        while k > 0 and it[k - 1]['pv'][0] == D: k -= 1
        r['r_switch'] = it[k]['d'] if k < len(it) else None
        r['r_switch_pv'] = it[k]['pv'] if k < len(it) else None
        r['r_last'] = it[-1]['d'] if it else None
        r['g_its'] = env_g2(moves)
        for name, mv in (('S', S), ('D', D)):
            ci = riters(moves + ' ' + mv)
            pv = ci[-1]['pv'] if ci else []
            r[name + '_rpv'] = pv; r[name + '_rv'] = ci[-1].get('v') if ci else None
            os.environ['G2_PARAMS'] = 'vct_pct=0,ts_pct=0'
            r[name + '_tr'] = an.trace_line(moves, [mv] + pv[:14])
        return r
    except Exception:
        import traceback; return dict(row=row, error=traceback.format_exc()[-800:])
if __name__ == '__main__':
    rows = [l.rstrip('\n').split('\t') for l in open(sys.argv[1]) if l.strip()]
    with Pool(int(os.environ.get('J', '4'))) as p, open(sys.argv[2], 'w') as f:
        for x in p.imap_unordered(one, rows): f.write(json.dumps(x) + '\n'); f.flush()
