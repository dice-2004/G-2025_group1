#!/usr/bin/env python3
# 長い詰みの局面集の行から棋譜を G2 の手番ごとにさかのぼり、「まだ負けていない」最後の G2 の手番を探す (15.49、wk3)
#   負け = 審判 sw1 (JNODES、既定 200 万) が G2 の手番で詰まされると言う、または審判の手を打った後を G2 の ME の形 (MENODES、既定 400 万) で読んで相手の詰みが見つかる
#   (15.48: ME の言う詰みは確かめたかぎり本物、sw1 は長い詰みを見落とす)。
# usage: back.py in.tsv out.jsonl   (in: wk2 の行。出所 run#局#手 の列を使う)  env J
import sys, os, json
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collect, mecheck
R = '/mnt/project-files/novel-search/runs'
JN = int(os.environ.get('JNODES', 2000000)); MN = int(os.environ.get('MENODES', 4000000))
DIRS = ((1, 0), (0, 1), (1, 1), (1, -1))
_G = {}

def game(run, gid):
    if run not in _G:
        _G[run] = {g['id']: g for g in map(json.loads, open(f'{R}/{run}/games.jsonl'))}
    return _G[run][gid]

def wins(board, m):
    for dx, dy in DIRS:
        for s in range(-4, 1):
            yield [(m[0] + (s + k) * dx, m[1] + (s + k) * dy) for k in range(5)]

def kind(mv, m):
    """mv: 打つ前の手順、m: 打つ手 → (自分の最大個数, 相手の最大個数) を m を含む 5 マスの窓で (相手の石のない窓 / 自分の石のない窓)"""
    me = set(mv[len(mv) % 2::2]); op = set(mv[(len(mv) + 1) % 2::2])
    a = b = 0
    for w in wins(None, m):
        if any(not (0 <= x < 15 and 0 <= y < 15) for x, y in w): continue
        if not any(p in op for p in w): a = max(a, sum(p in me for p in w) + 1)
        if not any(p in me for p in w): b = max(b, sum(p in op for p in w))
    return a, b

def label(mv, m):
    a, b = kind(mv, m)
    if b >= 4: return 'block4'
    if a >= 5: return 'five'
    if a >= 4: return 'four'
    if b >= 3: return 'block3'
    if a >= 3: return 'three'
    return 'quiet'

def fmt(p): return ' '.join('%d,%d' % m for m in p)

def lost(pos):
    ev, rm, nn = collect.rapfi(pos, JN)
    if ev is None: return None, ev, rm, 'err'
    if ev < -29000: return True, ev, rm, 'sw1'
    if mecheck.mate(fmt(pos + [rm]), MN, mecheck.ME) == 1: return True, ev, rm, 'me'
    return False, ev, rm, ''

def work(line):
    f = line.rstrip('\n').split('\t')
    run, gid, k = f[3].rsplit('#', 2)[0], int(f[3].rsplit('#', 2)[1]), int(f[3].rsplit('#', 2)[2])
    g = game(run, gid)
    mv = [tuple(m) for m in g['opening'] + g['moves']]
    off = len(g['opening'])
    steps = []
    j = k
    while j >= off:
        pos = mv[:j]
        lo, ev, rm, why = lost(pos)
        steps.append({'j': j, 'lost': lo, 'ev': ev, 'rm': rm, 'why': why})
        if lo is None: break
        if not lo and mv[j] == rm:
            steps[-1]['why'] = 'same'   # G2 が審判の手を打ったのに次の手番で負け → この局面の確かめが詰みを見落とした。さらにさかのぼる
        elif not lo:
            g2m = mv[j]
            va = collect.rapfi(mv[:j + 1], JN)[0]
            return {'id': int(f[0]), 'src': f[3], 'j': j, 'move_no': j + 1, 'back': (k - j) // 2, 'pos': fmt(pos), 'g2': '%d,%d' % g2m,
                    'judge': '%d,%d' % rm, 'ev': ev, 'after': (-va if va is not None else None), 'g2_label': label(pos, g2m), 'judge_label': label(pos, rm),
                    'same': g2m == rm, 'steps': steps}
        j -= 2
    return {'id': int(f[0]), 'src': f[3], 'j': None, 'steps': steps}

if __name__ == '__main__':
    L = [l for l in open(sys.argv[1]) if l.strip()]
    if L and not L[0].split('\t')[0].isdigit(): L = [f'{i}\t{l}' for i, l in enumerate(L)]
    with Pool(int(os.environ.get('J', 4))) as pl, open(sys.argv[2], 'w') as f:
        for r in pl.imap_unordered(work, L):
            f.write(json.dumps(r, default=str) + '\n'); f.flush()
