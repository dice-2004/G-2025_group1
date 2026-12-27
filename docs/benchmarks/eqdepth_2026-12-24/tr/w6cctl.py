# 16.141: 危なさを値で見る試験 (W2/W6) の対照。G2 100 万の手が良い (採点役 2 人の損の中央 <= 30、踏み込みなし) 局面で、手の後 (相手の番) を
# G2・sw1 で 10 万/30 万ノード読み、相手の側に +50 を超える値を付ける割合 (= 偽の警報の率)
import sys, json, random, argparse
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import an, eqd
class A: pass
a = A(); a.pos = 'pos.tsv'; a.cache = ['judge_m1.jsonl', 'judge_m2.jsonl']; a.base = ['r_g2.jsonl', 'r_sw.jsonl', 'r_g2n.jsonl', 'r_swn.jsonl']; a.runs = []
judges = ['g2', 'sw:0']
P, J, U, child = an.load(a, judges)
rows, _ = an.collect(a.base, J, U, child, judges)
mv = {}
for f in a.base:
    for l in open(f):
        r = json.loads(l); mv[(r['pid'], an.rowkey(r))] = tuple(r['move']) if r.get('move') else None
k = ('g2', 'n1000k')
good = []
for p in rows[k]:
    m = mv[(p, k)]
    if any(child[(p, j)].get(m, 0) <= -29000 for j in judges): continue
    if an.mid(rows[k][p][0]) <= 30: good.append((p, m))
random.seed(141); random.shuffle(good)
ctl = sorted(good[:20])
print('対照の局面', len(good), 'から 20:', [p for p, m in ctl], flush=True)
VARS = ['g2:rs_rcm=0,rs_rfu=0,rs_rl=1,rs_mcpf=1,rs_mcx=1,rs_mep=0,rs_mepw=0,rs_ord=2048,ev_bl=1', 'g2:ev_bl=1']
for nodes in (100000, 300000):
    cnt = {v: 0 for v in VARS}; vals = {v: [] for v in VARS}
    for pid, m in ctl:
        for v in VARS:
            r = eqd.eng_search(v, P[pid] + [m], nodes=nodes)
            s = r['score'] if r else None
            vals[v].append(s); cnt[v] += (s is not None and s > 50)
    print('%dk' % (nodes // 1000), ' '.join('%s=%d/%d' % (v, cnt[v], len(ctl)) for v in VARS), flush=True)
    for v in VARS: print('  ', v, vals[v], flush=True)
