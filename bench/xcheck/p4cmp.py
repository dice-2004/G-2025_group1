#!/usr/bin/env python3
"""突き合わせ検査 (THINKING_LOG 15.85): 同じ局面で、G2 と古典 Rapfi の「空点ごとの 4 方向合成の形 (Pattern4)」「候補の範囲」
「黒の禁じ手」を比べる。
usage: p4cmp.py G2TEST RAPFI_CMD POSFILE [N]
  G2TEST    engine/build/g2-test (p4dump を持つ版)
  RAPFI_CMD 古典 Rapfi の起動コマンド (例: /root/se2/v0.sh)。TRACEBOARD を使う
  POSFILE   1 行 1 局面 "x,y x,y ..." (黒から交互)
出力: 形の一致率、違いの内訳 (G2 の形 → Rapfi の形、色ごと)、候補の数の比、禁じ手の食い違い。違う局面の例を最初の数個だけ出す。
"""
import subprocess, sys, collections

g2, rcmd, posfile = sys.argv[1], sys.argv[2], sys.argv[3]
N = int(sys.argv[4]) if len(sys.argv) > 4 else 10 ** 9
pos = [l.split() for l in open(posfile) if l.strip()][:N]

# G2
inp = '\n'.join(' '.join(p) for p in pos) + '\n'
out = subprocess.run([g2, 'p4dump', 'renju'], input=inp, capture_output=True, text=True).stdout.split('\n')
g = []
cur = None
for l in out:
    if l.startswith('P '): cur = {}; g.append(cur)
    elif l[:2] in ('C1', 'C2'): cur[l[:2]] = l[3:]
    elif l.startswith('N '): cur['N'] = l[2:]
    elif l.startswith('F '): cur['F'] = l[2:]

# Rapfi: 1 つの起動で局面ごとに YXBOARD + TRACEBOARD
cmds = ['START 15', 'INFO rule 4']
for p in pos:
    cmds.append('YXBOARD')
    for i, m in enumerate(p):
        cmds.append('%s,%d' % (m, 1 if i % 2 == 0 else 2))
    cmds.append('DONE')
    cmds.append('TRACEBOARD')
cmds.append('END')
rout = subprocess.run(rcmd, shell=True, input='\n'.join(cmds) + '\n', capture_output=True, text=True, timeout=600).stdout.split('\n')
r = []
sec = None
for l in rout:
    if not l.startswith('MESSAGE'): continue
    t = l[8:]
    if t.startswith('Hash:'): cur = {'B': [], 'K': [], 'W': []}; r.append(cur); sec = None; continue
    if t.startswith('-----'):
        sec = {'Board': 'B', 'Black': 'K', 'White': 'W'}.get(t.strip('-').split('-')[-1].strip() if 'Pattern4' in t or 'Board' in t else '', None)
        if 'Score' in t: sec = None
        continue
    if sec and t.strip() and not t.strip().startswith('A B'):
        f = t.split()
        if len(f) >= 16: cur[sec].append(f[:15])

assert len(g) == len(r) == len(pos), (len(g), len(r), len(pos))
G2L = '.LKJIHGFEDCBA'
same = collections.Counter(); diff = collections.Counter(); ex = []
candg = candr = 0; outside = 0; fb = collections.Counter()
for k, (a, b) in enumerate(zip(g, r)):
    for col, key, rk in ((1, 'C1', 'K'), (2, 'C2', 'W')):
        rows = b[rk]
        for y in range(15):
            for x in range(15):
                gc = a[key][y * 15 + x]
                if gc == '#': continue
                rc = rows[y][x]
                if rc == 'X':   # Rapfi の禁じ手 (黒だけ)。G2 は形のまま持つので禁じ手の判定と比べる
                    fb['rapfiX_g2forb' if a['F'][y * 15 + x] == 'X' else 'rapfiX_g2legal'] += 1
                    continue
                if col == 1 and a['F'][y * 15 + x] == 'X': fb['g2forb_rapfi_' + rc] += 1
                if gc == rc: same[col] += 1
                else:
                    diff[(col, gc, rc)] += 1
                    if len(ex) < 8: ex.append((k, col, x, y, gc, rc))
    bc = b['B']
    for y in range(15):
        for x in range(15):
            if bc[y][x] == '*': candr += 1
            if a['N'][y * 15 + x] == '*': candg += 1
tot = sum(same.values()) + sum(diff.values())
print('positions %d, empty-cell x colour %d, Pattern4 same %d (%.4f%%)' % (len(pos), tot, sum(same.values()), 100.0 * sum(same.values()) / tot))
for (col, gc, rc), n in diff.most_common(20): print('  diff colour %d G2 %s Rapfi %s: %d' % (col, gc, rc, n))
print('forbidden:', dict(fb))
print('candidates per position: G2 %.1f Rapfi %.1f' % (candg / len(pos), candr / len(pos)))
for e in ex: print('  example pos %d colour %d x %d y %d G2 %s Rapfi %s' % e)
