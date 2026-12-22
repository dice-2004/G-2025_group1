# D (Rapfi's right move): G2's own refutation X of D differs from Rapfi's reply -> Rapfi's answer to X, trace G2 along [D, X] + answer
import sys, os, json
sys.path.insert(0, '/home/user/diag/t13')
import st2
from st2 import riters, an
from multiprocessing import Pool
def one(r):
    try:
        out = {}
        for name in ('D', 'S'):
            t = r.get(name + '_tr')
            if not t or not t.get('refu'): continue
            mv = r[name]; X = t['refu']
            rp = r.get(name + '_rpv') or []
            out[name + '_xsame'] = bool(rp) and rp[0] == X
            if out[name + '_xsame']: continue
            ci = riters(r['moves'] + ' ' + mv + ' ' + X)
            pv2 = ci[-1]['pv'] if ci else []
            out[name + '_xpv'] = [X] + pv2; out[name + '_xv'] = ci[-1].get('v') if ci else None
            os.environ['G2_PARAMS'] = 'vct_pct=0,ts_pct=0'
            out[name + '_xtr'] = an.trace_line(r['moves'], [mv, X] + pv2[:13])
        r.update(out); return r
    except Exception:
        import traceback; r['error3'] = traceback.format_exc()[-600:]; return r
if __name__ == '__main__':
    R = [json.loads(l) for l in open(sys.argv[1])]
    with Pool(4) as p, open(sys.argv[2], 'w') as f:
        for x in p.imap_unordered(one, R): f.write(json.dumps(x) + '\n'); f.flush()
