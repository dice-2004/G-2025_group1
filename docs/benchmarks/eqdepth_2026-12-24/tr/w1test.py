# 16.141 案 W1 の安い試験: G2 の 100 万ノードの手が踏み込み (採点役が手の後に相手の詰みを見る) の局面で、
# 手の後の局面を G2 既定・G2 削りなし (rs_lmr=0)・sw1 で 10 万/30 万/100 万ノード読み、相手の勝ち (詰みの値) を見つけるか
import sys, json
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import an, eqd
class A: pass
a = A(); a.pos = 'pos.tsv'; a.cache = ['judge_m1.jsonl', 'judge_m2.jsonl']; a.base = ['r_g2.jsonl', 'r_sw.jsonl', 'r_g2n.jsonl', 'r_swn.jsonl']
judges = ['g2', 'sw:0']
P, J, U, child = an.load(a, judges)
mv = {}
for f in a.base:
    for l in open(f):
        r = json.loads(l); mv[(r['pid'], an.rowkey(r))] = tuple(r['move'])
rows = []
for pid in sorted(U):
    for key in [('g2', 'n1000k'), ('g2', 12)]:
        m = mv.get((pid, key))
        if not m: continue
        vs = [child[(pid, j)].get(m) for j in judges]
        if any(v is not None and v <= -29000 for v in vs):
            rows.append((pid, key, m, vs)); break
print('踏み込みの局面', len(rows))
for pid, key, m, vs in rows:
    out = []
    for eng in ['g2', 'g2:rs_lmr=0', 'sw:0']:
        for nodes in (100000, 300000, 1000000):
            r = eqd.eng_search(eng, P[pid] + [m], nodes=nodes)
            s = r['score'] if r else None
            out.append('%s@%dk=%s' % (eng.replace('g2:rs_lmr=0', 'g2L0'), nodes // 1000, 'MATE' if s is not None and s >= 29000 else s))
    print(pid, key, m, 'judges', vs, ' '.join(out), flush=True)
