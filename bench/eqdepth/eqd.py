#!/usr/bin/env python3
"""同じ深さで読みの質を比べる道具 (THINKING_LOG 16.141)。G2 と sw1 (診断用 Rapfi の探索 + G2 の評価式) を同じ局面で深さ d まで読ませ、
選んだ手を両方の深い読み (既定 1000 万ノード) で採点する。

  eqd.py positions OUT.tsv GAMES.jsonl[.gz] ... [--per-game 2] [--seed 1]
      対局の記録から局面を偏りなく取る (1 局から per-game 個、開局の後 2 手目から終わりの 4 手前までの一様な手数)。
  eqd.py run OUT.jsonl POS.tsv ENGINE DEPTHS [-P 4] [--nodes N]
      ENGINE: g2[:G2_PARAMS] または sw[:RAPFI_ABL のビット]。DEPTHS は 6,8,10 のようにカンマ区切り (--nodes を付けるとノード数で止める)。
  eqd.py judge CACHE.jsonl POS.tsv RUN.jsonl ... [-P 4] [--nodes 10000000]
      局面ごとに、根と、RUN に出た手を打った後の局面を、G2 と sw1 の両方で読む (済んだものは CACHE から飛ばす)。
  eqd.py table POS.tsv CACHE.jsonl RUN.jsonl ...
      版・深さごとに、損 (両方の採点役の最善の値 − その手の値) の平均と悪手率を出す。必勝が決まった局面と、相手の四を止めるだけの局面は除く。

環境: G2BIN (g2-test の写し、既定 bench/eqdepth/../../engine/build/g2-test)、RAPFI (診断用 Rapfi の pbrain-rapfi)、RAPFI_CWD。
"""
import sys, os, json, gzip, random, re, subprocess, time, argparse
from multiprocessing import Pool
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
from engine import Engine
G2BIN = os.environ.get('G2BIN', os.path.join(HERE, '..', '..', 'engine', 'build', 'g2-test'))
RAPFI = os.environ.get('RAPFI', '/home/user/rapfi-abl/Rapfi/build/pbrain-rapfi')
RAPFI_CWD = os.environ.get('RAPFI_CWD', '/home/user/rapfi-bin')
RAPFI_RC = os.environ.get('RAPFI_RC', '/home/user/rapfi-bin/pbrain-rapfi')
RAPFI_BLWBIN = os.environ.get('RAPFI_BLWBIN', '/home/user/diag/eqd/bin2/pbrain-rapfi-blw')
WIN = 29000
N = 15

def load_games(f):
    op = gzip.open if f.endswith('.gz') else open
    return [json.loads(l) for l in op(f, 'rt') if l.strip()]

def mstr(moves):
    return ' '.join('%d,%d' % (x, y) for x, y in moves)

def parse_moves(s):
    return [tuple(map(int, t.split(','))) for t in s.split()]

# ---------------------------------------------------------------- engines
def g2_search(moves, depth=0, nodes=0, params='', ttmb=64):
    env = {'G2_PARAMS': 'vct_pct=0,ts_pct=0' + (',' + params if params else ''), 'G2_TTMB': str(ttmb), 'G2_VERBOSE': '1'}
    if depth: env['G2_DEPTH'] = str(depth)
    if nodes: env['G2_NODES'] = str(nodes)
    o = subprocess.run([G2BIN, 'timed', 'renju', '600000', '1'], input=mstr(moves) + '\n', capture_output=True, text=True, env=env)
    res, sel = None, 0
    for l in (o.stdout + '\n' + o.stderr).splitlines():
        t = l.split()
        if len(t) >= 5 and t[0] == 'depth' and 'sel' in t:
            sel = int(t[t.index('sel') + 1])
        elif len(t) >= 5 and ',' in t[0] and t[0][0].isdigit():
            x, y = map(int, t[0].split(','))
            res = dict(move=[x, y], score=int(t[1]), depth=int(t[2]), nodes=int(t[3]), ms=int(t[4]), reason=t[5] if len(t) > 5 else '')
    if res: res['sel'] = sel
    return res

SP = re.compile(r'Depth (\d+)-(\d+) \| Eval ([+-]?M?\d+) \| Node (\d+(?:\.\d+)?)([KM]?)')
def sw_search(moves, depth=0, nodes=0, abl=0, swap=1, binary=None, blw=None):
    os.environ['RAPFI_SWAP'] = str(swap); os.environ['RAPFI_ABL'] = str(abl)
    if blw: os.environ['RAPFI_BLW'] = blw
    else: os.environ.pop('RAPFI_BLW', None)
    info = {}
    if depth: info['max_depth'] = depth
    if nodes: info['max_node'] = nodes
    log = []
    e = Engine(binary or RAPFI, cwd=RAPFI_CWD, name='r', log=log, pre_delay=0.05)
    t0 = time.time()
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info=info)
        n = len(moves)
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 900)
    finally:
        e.close()
    last = None
    for l in log:
        m = SP.search(l)
        if m: last = m
    if not last: return None
    v = last.group(3)
    if 'M' in v:
        k = int(v.replace('+', '').replace('-', '').replace('M', ''))
        sc = -(30000 - k) if v.startswith('-') else 30000 - k
    else:
        sc = int(v)
    nn = float(last.group(4)) * {'': 1, 'K': 1e3, 'M': 1e6}[last.group(5)]
    return dict(move=[x, y], score=sc, depth=int(last.group(1)), sel=int(last.group(2)), nodes=int(nn), ms=int((time.time() - t0) * 1000))

def eng_search(eng, moves, depth=0, nodes=0, judge=False):
    kind, _, arg = eng.partition(':')
    if kind == 'g2': return g2_search(moves, depth, nodes, arg, ttmb=256 if judge else 64)
    if kind == 'sw': return sw_search(moves, depth, nodes, int(arg or 0))
    if kind == 'swb': return sw_search(moves, depth, nodes, 0, binary=RAPFI_BLWBIN, blw=arg or None)   # 15.85 の葉の混ぜ合わせを替える版 (swb:256,0 = 混ぜない)
    if kind == 'rc': return sw_search(moves, depth, nodes, 0, swap=0, binary=RAPFI_RC)   # 元の古典 Rapfi (内蔵の設定、学習済みの形の表あり)。3 つ目の採点役
    raise ValueError(eng)

# ---------------------------------------------------------------- board helpers
def five_threats(moves, color):
    """color (1 黒 2 白) が 1 手で五 (黒は丁度 5、白は 5 以上) にできる点"""
    b = {}
    for i, m in enumerate(moves): b[m] = 1 if i % 2 == 0 else 2
    pts = []
    for y in range(N):
        for x in range(N):
            if (x, y) in b: continue
            for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1)):
                c = 1
                for s in (1, -1):
                    k = 1
                    while b.get((x + s * k * dx, y + s * k * dy)) == color: c += 1; k += 1
                if c == 5 or (color == 2 and c > 5):
                    pts.append((x, y)); break
    return pts

# ---------------------------------------------------------------- commands
def cmd_positions(a):
    rnd = random.Random(a.seed)
    out = []
    for f in a.games:
        for g in load_games(f):
            full = [tuple(m) for m in g['opening']] + [tuple(m) for m in g['moves']]
            lo, hi = len(g['opening']) + 2, len(full) - 4
            if hi <= lo: continue
            for p in rnd.sample(range(lo, hi + 1), min(a.per_game, hi - lo + 1)):
                out.append((os.path.basename(f), g.get('id'), p, full[:p]))
    with open(a.out, 'w') as fo:
        for k, (src, gid, p, mv) in enumerate(out):
            fo.write('%d\t%s\t%s\t%d\t%s\n' % (k, src, gid, p, mstr(mv)))
    print('positions', len(out))

def read_pos(f):
    P = {}
    for l in open(f):
        t = l.rstrip('\n').split('\t')
        P[int(t[0])] = parse_moves(t[4])
    return P

def _run1(job):
    pid, moves, eng, d, nodes = job
    r = eng_search(eng, moves, depth=0 if nodes else d, nodes=nodes)
    return dict(pid=pid, eng=eng, d=d, nodes_lim=nodes, **(r or {'move': None}))

def cmd_run(a):
    P = read_pos(a.pos)
    done = set()
    if os.path.exists(a.out):
        for l in open(a.out):
            r = json.loads(l); done.add((r['pid'], r['eng'], r['d'], r.get('nodes_lim', 0)))
    jobs = []
    for d in [int(x) for x in a.depths.split(',')]:
        for pid, mv in P.items():
            if (pid, a.engine, d, a.nodes) not in done: jobs.append((pid, mv, a.engine, d, a.nodes))
    jobs.sort(key=lambda j: (j[3], j[0]))
    with Pool(a.P) as pl, open(a.out, 'a') as fo:
        for r in pl.imap_unordered(_run1, jobs):
            fo.write(json.dumps(r) + '\n'); fo.flush()
    print('run', a.engine, a.depths, 'jobs', len(jobs))

def read_runs(files):
    """読みに出た手 (局面ごと) と、どれかの読みが詰み (|値| >= WIN) を見つけた局面 (必勝・必敗が決まった後として除く)"""
    want, decided = {}, set()
    for f in files:
        for l in open(f):
            r = json.loads(l)
            if r.get('move'): want.setdefault(r['pid'], set()).add(tuple(r['move']))
            if r.get('score') is not None and abs(r['score']) >= WIN: decided.add(r['pid'])
    return want, decided

def _judge1(job):
    pid, key, moves, eng, nodes = job
    r = eng_search(eng, moves, nodes=nodes, judge=True)
    return dict(pid=pid, key=key, judge=eng, **(r or {'move': None}))

JUDGES = ('g2', 'sw:0')
def cmd_judge(a):
    P = read_pos(a.pos)
    cache = set()
    if os.path.exists(a.cache):
        for l in open(a.cache):
            r = json.loads(l); cache.add((r['pid'], r['key'], r['judge']))
    want, decided = read_runs(a.runs)
    if a.decided_from: decided = read_runs(a.decided_from)[1]   # 使う局面は表 1 の読みだけで決める (表 2 の版が詰みを見つけても局面を変えない)
    judges = tuple(a.judges.split(','))
    # 1 回目: 根 (相手の四を止めるだけの局面は除く)。2 回目: 両方の根が必勝・必敗でない局面だけ、出た手を打った後の局面
    sel = [pid for pid in sorted(want) if pid % a.mod == a.rem]
    sel = [pid for pid in sel if pid not in decided and not (five_threats(P[pid], 1) or five_threats(P[pid], 2))]
    if a.use: sel = [pid for pid in sel if pid in read_pos(a.use)]
    def go(jobs):
        if a.reverse: jobs = jobs[::-1]
        print('judge jobs', len(jobs), flush=True)
        with Pool(a.P) as pl, open(a.cache, 'a') as fo:
            for r in pl.imap_unordered(_judge1, jobs):
                fo.write(json.dumps(r) + '\n'); fo.flush()
    go([(pid, 'root', P[pid], j, a.nodes) for pid in sel for j in judges if (pid, 'root', j) not in cache])
    root, rmove = {}, {}
    for f in a.more or []:
        for l in open(f):
            r = json.loads(l)
            if r['key'] == 'root' and r.get('move'): rmove.setdefault(r['pid'], set()).add(tuple(r['move']))
    for l in open(a.cache):
        r = json.loads(l)
        if r['key'] == 'root' and r.get('score') is not None:
            root[(r['pid'], r['judge'])] = r['score']
            if r.get('move'): rmove.setdefault(r['pid'], set()).add(tuple(r['move']))
        cache.add((r['pid'], r['key'], r['judge']))
    jobs = []
    for pid in sel:
        rs = [root.get((pid, j)) for j in judges]
        if None in rs or any(abs(v) >= WIN for v in rs): continue
        # 採点役の根の最善手も、打った後の局面を読む (すべての手を同じ「打った後の読み」で比べられるように)
        for m in sorted(want[pid] | rmove.get(pid, set())):
            if m in P[pid]: continue
            key = '%d,%d' % m
            for j in judges:
                if (pid, key, j) not in cache: jobs.append((pid, key, P[pid] + [m], j, a.nodes))
    go(jobs)

def clip(v, c=3000):
    return max(-c, min(c, v))

def cmd_table(a):
    P = read_pos(a.pos)
    J = {}
    for l in open(a.cache):
        r = json.loads(l)
        if r.get('score') is None: continue
        J[(r['pid'], r['key'], r['judge'])] = r
    # 使う局面: 両方の採点役の根の値があり、どちらも必勝・必敗を見つけておらず、相手の四を止めるだけの局面でない
    _, decided = read_runs(a.runs)
    use = {}
    for pid, mv in P.items():
        if pid in decided: continue
        rs = [J.get((pid, 'root', j)) for j in JUDGES]
        if not all(rs): continue
        if any(abs(r['score']) >= WIN for r in rs): continue
        me = 1 if len(mv) % 2 == 0 else 2
        if five_threats(mv, 3 - me) or five_threats(mv, me): continue
        use[pid] = rs
    def loss(pid, m, j):
        root = J[(pid, 'root', j)]
        if list(m) == root['move']: return 0
        r = J.get((pid, '%d,%d' % tuple(m), j))
        if r is None: return None
        vm = -r['score']
        best = max(root['score'], vm)
        return clip(best) - clip(vm)
    rows = {}
    for f in a.runs:
        for l in open(f):
            r = json.loads(l)
            if r['pid'] not in use or not r.get('move'): continue
            ls = [loss(r['pid'], r['move'], j) for j in JUDGES]
            if None in ls: continue
            k = (r['eng'], r['d'] if not r.get('nodes_lim') else 'n%d' % r['nodes_lim'])
            rows.setdefault(k, []).append((ls, r['nodes'], r.get('sel', 0), r['depth']))
    print('局面 %d (使える %d)' % (len(P), len(use)))
    print('%-14s %5s %4s %8s %8s %6s %6s %6s %6s %6s %6s %5s' % ('版', '深さ', '数', 'ノード', '届く深さ', '損G2', '損sw', '損min', '悪100', '悪200', '悪500', 'sel'))
    for k in sorted(rows, key=lambda k: (k[0], str(k[1]).zfill(4))):
        R = rows[k]; n = len(R)
        lg = sum(x[0][0] for x in R) / n; ls_ = sum(x[0][1] for x in R) / n; lm = sum(min(x[0]) for x in R) / n
        b = lambda t: sum(1 for x in R if min(x[0]) >= t) / n
        nodes = sorted(x[1] for x in R)[n // 2]
        print('%-14s %5s %4d %8d %8.2f %6.0f %6.0f %6.0f %6.3f %6.3f %6.3f %5.1f' % (k[0], k[1], n, nodes, sum(x[3] for x in R) / n, lg, ls_, lm, b(100), b(200), b(500), sum(x[2] for x in R) / n))

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='cmd')
    p = sp.add_parser('positions'); p.add_argument('out'); p.add_argument('games', nargs='+'); p.add_argument('--per-game', type=int, default=2); p.add_argument('--seed', type=int, default=1)
    p = sp.add_parser('run'); p.add_argument('out'); p.add_argument('pos'); p.add_argument('engine'); p.add_argument('depths'); p.add_argument('-P', type=int, default=4); p.add_argument('--nodes', type=int, default=0)
    p = sp.add_parser('judge'); p.add_argument('cache'); p.add_argument('pos'); p.add_argument('runs', nargs='+'); p.add_argument('-P', type=int, default=4); p.add_argument('--nodes', type=int, default=10000000)
    p.add_argument('--mod', type=int, default=1); p.add_argument('--rem', type=int, default=0); p.add_argument('--reverse', action='store_true')
    p.add_argument('--judges', default=','.join(JUDGES)); p.add_argument('--use', default=''); p.add_argument('--more', nargs='*', default=[]); p.add_argument('--decided-from', nargs='*', default=[])
    p = sp.add_parser('table'); p.add_argument('pos'); p.add_argument('cache'); p.add_argument('runs', nargs='+')
    a = ap.parse_args()
    {'positions': cmd_positions, 'run': cmd_run, 'judge': cmd_judge, 'table': cmd_table}[a.cmd](a)
