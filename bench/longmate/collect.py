#!/usr/bin/env python3
# 16.104 の wk1 と同じ基準で、G2 の負け局から「最初に 300 点以上落とした G2 の手」を探す (審判 = Rapfi の探索 + G2 の評価式 sw1 = RAPFI_SWAP=1, 200 万ノード)。
# usage: collect.py out.tsv run1 run2 ...   (runs = /mnt/project-files/novel-search/runs/<run>/games.jsonl)
import sys, os, json, re, time
from multiprocessing import Pool
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.environ.get('G2_BENCH', os.path.join(HERE, '..')))
from engine import Engine
RAPFI = os.environ.get('RAPFI_SW1', '/home/user/rapfi-sw1')
N = int(os.environ.get('JUDGE_NODES', 2000000)); MIN = 300
EV = re.compile(r"Eval ([+-]?M?\d+)"); NODE = re.compile(r"Node (\d+(?:\.\d+)?)([KM]?)")

def rapfi(moves, nodes):
    env = dict(os.environ, RAPFI_SWAP='1')
    log = []
    e = Engine(os.path.join(RAPFI, 'pbrain-rapfi'), cwd=RAPFI, name='r', log=log, pre_delay=0.15, env=env) if 'env' in Engine.__init__.__code__.co_varnames else None
    if e is None:
        os.environ['RAPFI_SWAP'] = '1'
        e = Engine(os.path.join(RAPFI, 'pbrain-rapfi'), cwd=RAPFI, name='r', log=log, pre_delay=0.15)
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info={'max_node': nodes})
        n = len(moves)
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 600)
    except Exception:
        return None, None, 0
    finally:
        e.close()
    ev, nn = None, 0
    for l in log:
        m = EV.search(l)
        if m:
            v = m.group(1)
            ev = (30000 - int(v.lstrip('+M'))) if v.lstrip('+').startswith('M') else (-30000 + int(v[2:])) if v.startswith('-M') else int(v)
        m = NODE.search(l)
        if m: nn = float(m.group(1)) * {'': 1, 'K': 1e3, 'M': 1e6}[m.group(2)]
    return ev, (x, y), nn

def value_after(moves, nodes):
    pos, sign = list(moves), -1
    for _ in range(12):
        ev, mv, nn = rapfi(pos, nodes)
        if ev is None: return None
        if abs(ev) >= 29000 or nn >= nodes / 20: return sign * ev
        pos.append(mv); sign = -sign
    return sign * ev

def scan(arg):
    run, g = arg
    mv = [tuple(m) for m in g['opening'] + g['moves']]
    gb = 'rapfi' not in g['black']; off = len(g['opening'])
    for i in range(off, len(mv)):
        if (i % 2 == 0) != gb: continue
        pos = mv[:i]
        ev, rm, nn = rapfi(pos, N)
        if ev is None: continue
        if ev < -2000: break
        if rm == mv[i]: continue
        va = value_after(mv[:i + 1], N)
        if va is None: continue
        if ev - va >= MIN:
            return (' '.join('%d,%d' % m for m in pos), '%d,%d' % mv[i], '%d,%d' % rm, ev - va, ev, va, '%s#%d#%d' % (run, g['id'], i))
    return None

if __name__ == '__main__':
    R = '/mnt/project-files/novel-search/runs'
    done = set()
    if os.path.exists(sys.argv[1]):
        done = {l.rstrip('\n').split('\t')[-1].rsplit('#', 1)[0] for l in open(sys.argv[1]) if l.strip()}
        done |= {l.strip() for l in open(sys.argv[1] + '.scanned')} if os.path.exists(sys.argv[1] + '.scanned') else set()
    jobs = []
    for run in sys.argv[2:]:
        for l in open(f'{R}/{run}/games.jsonl'):
            try: g = json.loads(l)
            except Exception: continue
            me = 'black' if 'rapfi' not in g['black'] else 'white'
            if g['winner'] in (me, 'draw', None): continue
            if f"{run}#{g['id']}" in done: continue
            jobs.append((run, g))
    print(len(jobs), 'games to scan', file=sys.stderr)
    with Pool(int(os.environ.get('J', 4))) as p, open(sys.argv[1], 'a') as f, open(sys.argv[1] + '.scanned', 'a') as fs:
        for (run, g), r in zip(jobs, p.imap(scan, jobs)):
            if r: f.write('\t'.join(map(str, r)) + '\n'); f.flush()
            fs.write(f"{run}#{g['id']}\n"); fs.flush()
