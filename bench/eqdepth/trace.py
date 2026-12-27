#!/usr/bin/env python3
"""16.141 の手で追う段: G2 が悪い手を選び、sw1 が良い手を選んだ局面で、何を読み落としたか・木のどこかを並べる。

  trace.py --pos POS.tsv --cache C.jsonl ... --base R.jsonl ... [--judges g2,sw:0,rc] [--n 20] [--walk 8] [--out OUT.txt]

選び方: 表 1 のすべての行がそろう局面のうち、G2 の深さ 12 の手の損 (採点役の中央) >= --bad、かつ sw1 の深さ 20 の手の損 <= --good。
G2 の損の大きい順に --n 個。
局面ごとに出すもの:
  盤 (直前の 4 手に印)、G2 の手 mg と sw1 の手 ms の形 (四・活三・相手の四/三を止めるか)、採点役ごとの子の値
  G2 の見方: 根の深さ 12 の読み筋、ms を打った後の深さ 11 の値と読み筋 (G2 の思う ms の咎め)
  sw1 の見方: mg を打った後の 200 万ノードの値と読み筋 (sw1 の思う mg の咎め)
  咎めの筋を G2 でたどる: sw1 の咎めの筋を 1 手ずつ進めた局面を G2 の深さ 10 で読み、G2 の値がどこで変わるか (= 何手先の何を見落としたか)
"""
import sys, os, json, argparse, subprocess, re, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..'))
import eqd, an
from engine import Engine
import time
N = 15
DIRS = ((1, 0), (0, 1), (1, 1), (1, -1))

def board_of(moves):
    b = {}
    for i, m in enumerate(moves): b[tuple(m)] = 1 if i % 2 == 0 else 2
    return b

def shape(b, m, s):
    """m に s (1 黒 2 白) を置いたときの形: 五・四の数・活三の数、相手の四・活三の点を塞ぐか"""
    o = 3 - s
    def cell(x, y):
        if not (0 <= x < N and 0 <= y < N): return -1
        return b.get((x, y), 0)
    res = collections.Counter()
    for dx, dy in DIRS:
        line = {k: cell(m[0] + k * dx, m[1] + k * dy) for k in range(-5, 6)}
        line[0] = s
        # 五
        for st in range(-4, 1):
            if all(line[st + k] == s for k in range(5)): res['五'] += 1; break
        # 四: m を含む 5 マスの窓に自分 4・空き 1 (相手・盤外なし)。空きの点で数える
        f = set()
        for st in range(-4, 1):
            w = [line[st + k] for k in range(5)]
            if w.count(s) == 4 and w.count(0) == 1: f.add(st + w.index(0))
        res['四'] += len(f)
        # 活三: m を含む 6 マスの窓で両端が空き、内側 4 マスに自分 3・空き 1 (もう 1 手で活四)
        t = False
        for st in range(-5, 1):
            if not (st <= 0 <= st + 5): continue
            w = [line[st + k] for k in range(6)]
            if w[0] == 0 and w[5] == 0 and w[1:5].count(s) == 3 and w[1:5].count(0) == 1 and not f: t = True
        res['活三'] += t
        # 守り: m が相手の四の空き点か、相手の活三の窓の内側・端か
        line[0] = 0
        for st in range(-4, 1):
            w = [line[st + k] for k in range(5)]
            if w.count(o) == 4 and w.count(0) == 1 and st + w.index(0) == 0: res['四止め'] += 1; break
        for st in range(-5, 1):
            w = [line[st + k] for k in range(6)]
            if w[0] == 0 and w[5] == 0 and w[1:5].count(o) == 3 and w[1:5].count(0) == 1: res['三止め'] += 1; break
    return {k: v for k, v in res.items() if v}

def coord(m): return '%s%d' % (chr(ord('A') + m[0]), m[1] + 1)
def uncoord(s): return (ord(s[0]) - ord('A'), int(s[1:]) - 1)

def show(moves):
    b = board_of(moves)
    last = {tuple(m): i for i, m in enumerate(moves[-4:])}
    rows = []
    for y in range(N - 1, -1, -1):
        r = '%2d ' % (y + 1)
        for x in range(N):
            v = b.get((x, y), 0)
            c = '.XO'[v]
            if (x, y) in last: c = c.lower() if v == 1 else ('@' if v == 2 else c)
            r += c + ' '
        rows.append(r)
    rows.append('   ' + ' '.join(chr(ord('A') + x) for x in range(N)))
    return '\n'.join(rows)

def g2_pv(moves, depth, params='vct_pct=0,ts_pct=0'):
    o = subprocess.run([eqd.G2BIN, 'timed', 'renju', '600000', '1'], input=eqd.mstr(moves) + '\n', capture_output=True, text=True,
                       env={'G2_DEPTH': str(depth), 'G2_PARAMS': params, 'G2_TTMB': '64', 'G2_VERBOSE': '1'})
    last = None
    for l in o.stderr.splitlines():
        m = re.match(r'depth\s+(\d+)\s+sel\s+(\d+)\s+score\s+(-?\d+)\s+nodes\s+(\d+).*? pv ([\d, ]+)', l)
        if m: last = m
    t = o.stdout.strip().split()
    if not last: return dict(move=t[0] if t else None, score=int(t[1]) if len(t) > 1 else None, pv=[])
    pv = [tuple(map(int, x.split(','))) for x in last.group(5).split()]
    return dict(score=int(last.group(3)), depth=int(last.group(1)), nodes=int(last.group(4)), pv=pv, reason=t[5] if len(t) > 5 else '')

def sw_pv(moves, nodes):
    os.environ['RAPFI_SWAP'] = '1'; os.environ['RAPFI_ABL'] = '0'; os.environ.pop('RAPFI_BLW', None)
    log = []
    e = Engine(eqd.RAPFI, cwd=eqd.RAPFI_CWD, name='r', log=log, pre_delay=0.05)
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info={'max_node': nodes})
        n = len(moves)
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 900)
    finally:
        e.close()
    sc, pv = None, []
    for l in log:
        m = eqd.SP.search(l)
        if m:
            v = m.group(3)
            sc = (30000 - int(v.strip('+-M'))) * (-1 if v.startswith('-') else 1) if 'M' in v else int(v)
        if 'Bestline' in l: pv = [uncoord(t) for t in l.split('Bestline')[1].split()]
    return dict(move=(x, y), score=sc, pv=pv)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pos', required=True); ap.add_argument('--cache', nargs='+', required=True)
    ap.add_argument('--base', nargs='+', required=True); ap.add_argument('--judges', default='g2,sw:0')
    ap.add_argument('--n', type=int, default=20); ap.add_argument('--walk', type=int, default=8)
    ap.add_argument('--bad', type=float, default=150); ap.add_argument('--good', type=float, default=30)
    ap.add_argument('--kind', default='all', choices=['all', 'mate', 'rest']); ap.add_argument('--pids', type=lambda t: set(map(int, t.split(','))), default=None); ap.add_argument('--g2row', default='12'); ap.add_argument('--swrow', default='20'); ap.add_argument('--out', default='')
    a = ap.parse_args()
    judges = a.judges.split(',')
    a.runs = []
    P, J, U, child = an.load(a, judges)
    rows, _ = an.collect(a.base, J, U, child, judges)
    key = lambda e, d: (e, int(d) if d.isdigit() else d)
    G, S = rows[key('g2', a.g2row)], rows[key('sw:0', a.swrow)]
    mv = {}
    for f in a.base:
        for l in open(f):
            r = json.loads(l); mv[(r['pid'], an.rowkey(r))] = r
    cand = []
    for pid in sorted(set(G) & set(S)):
        lg, ls = an.mid(G[pid][0]), an.mid(S[pid][0])
        if a.pids:
            if pid not in a.pids: continue
        elif lg < a.bad or ls > a.good: continue
        mg = tuple(mv[(pid, key('g2', a.g2row))]['move'])
        mate = all(child[(pid, j)].get(mg, 0) <= -29000 for j in judges)   # G2 の手の後に、採点役がそろって詰み (打った側の負け) を見つけた
        if a.kind == 'mate' and not mate and not a.pids: continue
        if a.kind == 'rest' and mate and not a.pids: continue
        cand.append((lg, pid))
    cand.sort(reverse=True)
    print('候補 %d 局面 (G2 %s の損 >= %g、sw1 %s の損 <= %g)' % (len(cand), a.g2row, a.bad, a.swrow, a.good))
    fo = open(a.out, 'w') if a.out else sys.stdout
    summary = []
    for lg, pid in cand[:a.n]:
        moves = P[pid]; b = board_of(moves); s = 1 if len(moves) % 2 == 0 else 2
        rg, rs = mv[(pid, key('g2', a.g2row))], mv[(pid, key('sw:0', a.swrow))]
        mg, ms = tuple(rg['move']), tuple(rs['move'])
        out = ['=' * 70, '局面 %d (%s 局 %s、%d 手目、%s の番)  G2 の損 %.0f' % (pid, '', '', len(moves), '黒' if s == 1 else '白', lg), show(moves)]
        def vals(m): return ' '.join('%s %+d' % (j, child[(pid, j)].get(m, 0)) for j in judges)
        out.append('G2 %s の手 %s 形 %s  子の値 [%s]  G2 自身の値 %d' % (a.g2row, coord(mg), shape(b, mg, s), vals(mg), rg['score']))
        out.append('sw1 %s の手 %s 形 %s  子の値 [%s]  sw1 自身の値 %d' % (a.swrow, coord(ms), shape(b, ms, s), vals(ms), rs['score']))
        # G2 の他の深さ・sw1 の他の深さの手
        out.append('G2 の手 (深さ 6..12, 100万): ' + ' '.join(coord(tuple(mv[(pid, key('g2', str(d)))]['move'])) for d in range(6, 13)) + ' ' + coord(tuple(mv[(pid, ('g2', 'n1000k'))]['move'])))
        out.append('sw1 の手 (深さ 6..20, 100万): ' + ' '.join(coord(tuple(mv[(pid, key('sw:0', str(d)))]['move'])) for d in range(6, 21, 2)) + ' ' + coord(tuple(mv[(pid, ('sw:0', 'n1000k'))]['move'])))
        gr = g2_pv(moves, 12)
        out.append('G2 根の深さ 12: 値 %s 読み筋 %s' % (gr.get('score'), ' '.join(coord(m) for m in gr.get('pv', []))))
        g2s = g2_pv(moves + [ms], 11)
        out.append('G2 が見る ms の後 (深さ 11): ms の値 %s、咎めの筋 %s' % (-g2s['score'] if g2s.get('score') is not None else None, ' '.join(coord(m) for m in g2s.get('pv', []))))
        swg = sw_pv(moves + [mg], 2000000)
        out.append('sw1 が見る mg の後 (200 万): mg の値 %s、咎めの筋 %s' % (-swg['score'] if swg['score'] is not None else None, ' '.join(coord(m) for m in swg['pv'])))
        # sw1 の咎めの筋を G2 でたどる
        walk = []
        line = list(swg['pv'])[:a.walk]
        cur = moves + [mg]
        for k, r in enumerate(line):
            if tuple(r) in board_of(cur): break
            side = len(cur) % 2  # 0: 黒の番
            bb = board_of(cur)
            shp = shape(bb, tuple(r), 1 if side == 0 else 2)
            cur = cur + [tuple(r)]
            g = g2_pv(cur, 10)
            # 根の手番 (s) から見た値にそろえる
            v = g.get('score')
            if v is not None:
                v = v if (len(cur) % 2 == len(moves) % 2) else -v
            walk.append('%d:%s%s G2=%s' % (k + 1, coord(r), ''.join('[%s%d]' % (kk, vv) for kk, vv in shp.items()), v))
        out.append('sw1 の咎めの筋を G2 の深さ 10 でたどる (根の手番から見た値): ' + '  '.join(walk))
        summary.append(dict(pid=pid, lg=lg, mg=coord(mg), ms=coord(ms), shape_g=shape(b, mg, s), shape_s=shape(b, ms, s),
                            g2_ms=-g2s['score'] if g2s.get('score') is not None else None, sw_mg=-swg['score'] if swg['score'] is not None else None,
                            sw_line=[coord(m) for m in swg['pv']], g2_line_ms=[coord(m) for m in g2s.get('pv', [])], walk=walk))
        print('\n'.join(out), file=fo, flush=True)
    if a.out:
        json.dump(summary, open(a.out + '.json', 'w'), ensure_ascii=False, indent=1)

if __name__ == '__main__':
    main()
