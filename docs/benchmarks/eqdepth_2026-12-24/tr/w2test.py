# 16.141: 踏み込みの手の後の局面 (相手の番) を、葉の作りを替えた版で読む: sw1 混ぜ合わせなし (swb:256,0)、G2 の葉を sw1 と同じ形 (ev_bl=1)。
# 値は相手 (次に打つ側) から見たもの。正 = 踏み込んだ手が悪いと見えている
import sys, json, os
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd
P = eqd.read_pos('pos.tsv')
rows = []
for l in open('tr/w1test.log'):
    t = l.split()
    if not t or not t[0].isdigit(): continue
    pid = int(t[0]); m = eval(l[l.index(') (') + 2: l.index(') judges') + 1])
    rows.append((pid, m))
for pid, m in rows:
    out = []
    for eng, binv in [('swb:256,0', None), ('g2:ev_bl=1', '/home/user/diag/eqd/bin2/g2-test-evbl')]:
        if binv: eqd.G2BIN = binv
        for nodes in (100000, 300000, 1000000):
            r = eqd.eng_search(eng, P[pid] + [m], nodes=nodes)
            s = r['score'] if r else None
            out.append('%s@%dk=%s' % (eng.split(':')[0] + ('b' if 'ev_bl' in eng else ''), nodes // 1000, 'MATE' if s is not None and s >= 29000 else s))
        eqd.G2BIN = '/home/user/diag/eqd/g2-test'
    print(pid, m, ' '.join(out), flush=True)
