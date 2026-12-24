#!/usr/bin/env python3
"""16.141: 版・深さごとの「踏み込み」の率 (選んだ手の後に、採点役が相手の詰み (|値| >= 29000、打った側の負け) を見つけた割合) と、
踏み込み以外の手の損 (採点役の中央)。使う局面は an.py と同じ (表 1 のすべての行がそろう局面)。
  walkin.py --pos POS.tsv --cache C.jsonl ... --base R.jsonl ... [--runs R2.jsonl ...] [--judges g2,sw:0,rc]
"""
import sys, os, json, argparse, collections
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import an
ap = argparse.ArgumentParser()
ap.add_argument('--pos', required=True); ap.add_argument('--cache', nargs='+', required=True)
ap.add_argument('--base', nargs='+', required=True); ap.add_argument('--runs', nargs='*', default=[]); ap.add_argument('--judges', default='g2,sw:0')
a = ap.parse_args()
judges = a.judges.split(',')
P, J, U, child = an.load(a, judges)
rows, _ = an.collect(a.base + a.runs, J, U, child, judges)
base_keys = set()
for f in a.base:
    for l in open(f): base_keys.add(an.rowkey(json.loads(l)))
common = set(U)
for k in base_keys:
    if k in rows: common &= set(rows[k])
mv = {}
for f in a.base + a.runs:
    for l in open(f):
        r = json.loads(l); mv[(r['pid'], an.rowkey(r))] = tuple(r['move']) if r.get('move') else None
print('局面 %d (表 1 の行がそろう)、採点役 %s' % (len(common), judges))
print('%-26s %4s ' % ('版@深さ', '数') + ' '.join('%7s' % ('踏' + j) for j in judges) + ' %7s %7s %8s %8s' % ('踏過半', '踏すべて', '他の損', '他の悪200'))
def skey(k): return (k[0] != 'g2', k[0] != 'sw:0', k[0], str(k[1]).zfill(6))
for k in sorted(rows, key=skey):
    ps = [p for p in common if p in rows[k]]
    if not ps: continue
    wi = collections.Counter(); rest = []; maj = alln = 0
    for p in ps:
        m = mv[(p, k)]
        lost = [child[(p, j)].get(m, 0) <= -29000 for j in judges]
        for j, x in zip(judges, lost): wi[j] += x
        if sum(lost) * 2 > len(judges): maj += 1
        if all(lost): alln += 1
        if sum(lost) * 2 <= len(judges): rest.append(an.mid(rows[k][p][0]))
    n = len(ps)
    print('%-26s %4d ' % ('%s@%s' % (k[0][:18], k[1]), n) + ' '.join('%7.3f' % (wi[j] / n) for j in judges) +
          ' %7.3f %7.3f %8.0f %8.3f' % (maj / n, alln / n, sum(rest) / max(len(rest), 1), sum(1 for x in rest if x >= 200) / max(len(rest), 1)))
