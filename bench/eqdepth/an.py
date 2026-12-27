#!/usr/bin/env python3
"""16.141 の表を作る: 版・深さごとの手の損 (採点役ごと) と、「G2 の深さ d は sw1 の深さ何に当たるか」の対応 (名目の深さ・実際の手数・ノード数)。

  an.py --pos POS.tsv --cache C1.jsonl [C2.jsonl ...] --base R1.jsonl ... [--runs R2.jsonl ...] [--align A.json ...]
        [--judges g2,sw:0[,rc]] [--metric 中央] [--boot 400]

使う局面: base の読みのどれも詰みを見つけておらず、どちらの手番の四もなく、すべての採点役の根の値が |値| < 29000 の局面
(表 2 の版を足しても変えない)。
手の損は「子」の定義: 採点役ごとに、読んだ子 (手を打った後の局面) の値の最大 − その手の値 (±3000 で切る)。
すべての手を同じ「打った後の読み」で比べる (採点役の根の最善手も子として読む)。根の値と子の値を混ぜると、
採点役の根の最善手と同じ手だけが損 0 になり、その採点役と同じ探索の手が有利になるため。
指標: 採点役ごとの損、「中央」= 採点役の損の中央値 (2 つなら小さい方 = 両方が悪いと言った分だけ)、「悪200」= 中央 >= 200 の割合。
"""
import sys, os, json, argparse, random, collections, math
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..'))
import eqd
WIN = eqd.WIN

def clip(v, c=3000): return max(-c, min(c, v))
def mid(v):
    v = sorted(v); return v[0] if len(v) == 2 else v[len(v) // 2]

def load(a, judges):
    P = eqd.read_pos(a.pos)
    J = {}
    for f in a.cache:
        for l in open(f):
            r = json.loads(l)
            if r.get('score') is None: continue
            J[(r['pid'], r['key'], r['judge'])] = r
    _, decided = eqd.read_runs(a.base)
    U = set()
    for pid, mv in P.items():
        if pid in decided: continue
        if eqd.five_threats(mv, 1) or eqd.five_threats(mv, 2): continue
        rs = [J.get((pid, 'root', j)) for j in judges]
        if not all(rs) or any(abs(r['score']) >= WIN for r in rs): continue
        U.add(pid)
    child = collections.defaultdict(dict)
    for (pid, key, j), r in J.items():
        if key == 'root' or pid not in U: continue
        child[(pid, j)][tuple(map(int, key.split(',')))] = -r['score']
    return P, J, U, child

def losses(J, child, judges, pid, m):
    """採点役ごとの子の損。足りない値があれば None"""
    out = []
    for j in judges:
        ch = child[(pid, j)]
        vm = ch.get(tuple(m))
        if vm is None or tuple(J[(pid, 'root', j)]['move']) not in ch: return None
        out.append(clip(max(ch.values())) - clip(vm))
    return out

def rowkey(r):
    return (r['eng'], ('n%dk' % (r['nodes_lim'] // 1000)) if r.get('nodes_lim') else r['d'])

def collect(files, J, U, child, judges):
    rows = collections.defaultdict(dict)   # key -> pid -> (losses, nodes, sel, depth)
    miss = collections.Counter()
    for f in files:
        for l in open(f):
            r = json.loads(l)
            if r['pid'] not in U or not r.get('move'): continue
            ls = losses(J, child, judges, r['pid'], r['move'])
            if ls is None: miss[rowkey(r)] += 1; continue
            rows[rowkey(r)][r['pid']] = (ls, r['nodes'], r.get('sel', 0), r['depth'])
    return rows, miss

def load_ply(files):
    """実際の手数: align.json ([[pid, eng, d, {ply: [c0, c1, ...]}], ...]) か align2.jsonl (1 行 1 件)。eng の 'sw' は 'sw:0' と読む。
    返り値: (eng, d) -> (入った節点の手数の平均, 葉の手数の平均) (節点数の重み付き、局面をまたいでまとめる)"""
    agg = collections.defaultdict(lambda: [0.0, 0.0, 0.0, 0.0])
    for f in files:
        recs = [json.loads(l) for l in open(f)] if f.endswith('.jsonl') else json.load(open(f))
        for pid, eng, d, sh in recs:
            if eng == 'sw': eng = 'sw:0'
            g = agg[(eng, d)]
            for p, v in sh.items():
                p = int(p); g[0] += p * v[0]; g[1] += v[0]; g[2] += p * v[1]; g[3] += v[1]
    return {k: (g[0] / max(g[1], 1), g[2] / max(g[3], 1)) for k, g in agg.items()}

def interp_depth(curve, target):
    """curve: [(d, 指標)] (d の昇順、指標はおおむね減る)。指標 == target になる最初の区間で線形補間。範囲外は None"""
    for (d0, m0), (d1, m1) in zip(curve, curve[1:]):
        if (m0 - target) * (m1 - target) <= 0 and m0 != m1:
            return d0 + (d1 - d0) * (m0 - target) / (m0 - m1)
    return None

def interp_x(xs, ys, x):
    for (x0, y0), (x1, y1) in zip(zip(xs, ys), zip(xs[1:], ys[1:])):
        if x0 <= x <= x1: return y0 + (y1 - y0) * (x - x0) / (x1 - x0) if x1 != x0 else y0
    return None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pos', required=True); ap.add_argument('--cache', nargs='+', required=True)
    ap.add_argument('--base', nargs='+', required=True); ap.add_argument('--runs', nargs='*', default=[])
    ap.add_argument('--align', nargs='*', default=[]); ap.add_argument('--boot', type=int, default=400)
    ap.add_argument('--judges', default='g2,sw:0'); ap.add_argument('--ref', default='sw:0'); ap.add_argument('--metric', default='中央')
    ap.add_argument('--json', default='')
    a = ap.parse_args()
    judges = a.judges.split(',')
    P, J, U, child = load(a, judges)
    rows, miss = collect(a.base + a.runs, J, U, child, judges)
    print('局面 %d、使える %d、採点役 %s (採点の足りない手: %s)' % (len(P), len(U), judges, dict(miss) if miss else 'なし'))
    base_keys = set()
    for f in a.base:
        for l in open(f): base_keys.add(rowkey(json.loads(l)))
    common = set(U)
    for k in base_keys:
        if k in rows: common &= set(rows[k])
    print('表 1 のすべての行で手の損がそろう局面: %d' % len(common))
    ply = load_ply(a.align)
    names = ['損' + j for j in judges] + ['中央', '悪100', '悪200', '悪500']
    def mets(ls):
        m = mid(ls); return ls + [m, 1.0 if m >= 100 else 0.0, 1.0 if m >= 200 else 0.0, 1.0 if m >= 500 else 0.0]
    mi = names.index(a.metric)
    def mval(R, ps):
        v = [mets(R[p][0])[mi] for p in ps if p in R]; return sum(v) / len(v) if v else float('nan')
    swd = sorted(k[1] for k in rows if k[0] == a.ref and isinstance(k[1], int))
    sw_ply_d = sorted(d for (e, d) in ply if e == a.ref)
    def lognodes(R, ps):
        v = sorted(R[p][1] for p in ps); return math.log(max(v[len(v) // 2], 1))
    cols = ['版', '深さ', '数', 'ノード中央', '届く', 'sel'] + names + ['入手数', '葉手数', 'sw相当', '葉の差', 'ノード比']
    print('\n' + ' '.join('%7s' % c for c in cols))
    def skey(k): return (k[0] != 'g2', k[0] != a.ref, k[0], str(k[1]).zfill(6))
    out = {}
    for k in sorted(rows, key=skey):
        R = rows[k]; ps = sorted(p for p in common if p in R)
        if not ps: continue
        nodes = sorted(R[p][1] for p in ps)[len(ps) // 2]
        dep = sum(R[p][3] for p in ps) / len(ps); sel = sum(R[p][2] for p in ps) / len(ps)
        mm = [sum(mets(R[p][0])[i] for p in ps) / len(ps) for i in range(len(names))]
        pl = ply.get(k)
        eq = lf = nr = None
        if swd and k[0] != a.ref:
            eq = interp_depth([(d, mval(rows[(a.ref, d)], ps)) for d in swd], mval(R, ps))
            if eq is not None:
                if pl and len(sw_ply_d) >= 2:
                    sp = interp_x(sw_ply_d, [ply[(a.ref, x)][1] for x in sw_ply_d], eq)
                    if sp is not None: lf = pl[1] - sp
                ln = interp_x(swd, [lognodes(rows[(a.ref, x)], ps) for x in swd], eq)
                if ln is not None: nr = nodes / math.exp(ln)
        out['%s@%s' % k] = dict(n=len(ps), nodes=nodes, metrics=dict(zip(names, mm)), ply=pl, eq=eq, leafdiff=lf, noderatio=nr)
        cells = [k[0][:14], k[1], len(ps), nodes, '%.2f' % dep, '%.1f' % sel] + ['%.0f' % x for x in mm[:len(judges) + 1]] + ['%.3f' % x for x in mm[len(judges) + 1:]]
        cells += ['%.2f' % pl[0] if pl else '-', '%.2f' % pl[1] if pl else '-', '%.1f' % eq if eq is not None else '-', '%+.1f' % lf if lf is not None else '-', '%.1f' % nr if nr is not None else '-']
        print(' '.join('%7s' % c for c in cells))
    g2d = sorted(k[1] for k in rows if k[0] == 'g2' and isinstance(k[1], int))
    pl_c = sorted(common)
    if g2d and swd and a.boot:
        random.seed(141)
        print('\nG2 の深さ d ≒ sw1 の深さ (指標 %s、%d 局面、局面のブートストラップ %d 回の 5%%〜95%%):' % (a.metric, len(pl_c), a.boot))
        boots = collections.defaultdict(list)
        for _ in range(a.boot):
            s2 = [random.choice(pl_c) for _ in pl_c]
            sc = [(d, mval(rows[(a.ref, d)], s2)) for d in swd]
            for d in g2d: boots[d].append(interp_depth(sc, mval(rows[('g2', d)], s2)))
        for d in g2d:
            b = sorted(x for x in boots[d] if x is not None); nb = len(boots[d]) - len(b)
            ci = '%.1f〜%.1f' % (b[int(0.05 * len(b))], b[int(0.95 * len(b)) - 1]) if len(b) >= 20 else '-'
            e = out['g2@%d' % d]['eq']
            print('  G2 %2d → sw1 %s [%s]%s' % (d, '%.1f' % e if e is not None else '範囲外', ci, ' (範囲外 %d 回)' % nb if nb else ''))
    if a.json: json.dump(out, open(a.json, 'w'), ensure_ascii=False, indent=0)

if __name__ == '__main__':
    main()
