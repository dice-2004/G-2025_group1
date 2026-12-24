# 16.141: 踏み込みの手の後 (15 局面、相手の番) を G2 の部品を替えた版で 10 万・30 万ノード読み、相手の側に +50 を超える値 (= 手が悪いと見える) を付けるか
import sys
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd
P = eqd.read_pos('pos.tsv')
rows = []
for l in open('tr/w1test.log'):
    t = l.split()
    if t and t[0].isdigit(): rows.append((int(t[0]), eval(l[l.index(') (') + 2: l.index(') judges') + 1])))
VARS = ['g2', 'g2:rs_mcp=0,rs_fut=0', 'g2:rs_mcp=0', 'g2:rs_fut=0', 'g2:rs_r3=0', 'g2:rs_lmr=0', 'g2:rs_dfx=1', 'g2:rs_ext3=8', 'sw:0', 'sw:8', 'sw:4']
for nodes in (100000, 300000):
    cnt = {v: 0 for v in VARS}; vals = {v: [] for v in VARS}
    for pid, m in rows:
        for v in VARS:
            r = eqd.eng_search(v, P[pid] + [m], nodes=nodes)
            s = r['score'] if r else None
            vals[v].append(s); cnt[v] += (s is not None and s > 50)
    print('%dk' % (nodes // 1000), ' '.join('%s=%d/%d' % (v, cnt[v], len(rows)) for v in VARS), flush=True)
    for v in VARS: print('  ', v, vals[v], flush=True)
