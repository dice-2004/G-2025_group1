# 16.141: 攻めの続きを G2 が 10 万ノードで外し sw1 が当てた所 (w4test) で、G2 のどの部品を替えると 10 万ノードで当たるか。
import sys, json
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd, trace as T
P = eqd.read_pos('pos.tsv')
VARS = [('g2', 100000), ('g2', 300000), ('g2', 1000000), ('g2:rs_lmr=0', 100000), ('g2:rs_dfx=1', 100000), ('g2:rs_mcp=0,rs_fut=0', 100000), ('g2:rs_r3=0', 100000), ('g2:rs_ext3=8', 100000), ('g2:rs_ext4=4', 100000), ('sw:0', 100000), ('sw:512', 100000)]
tot = {v: 0 for v in VARS}; n = 0
for l in open('tr/w1test.log'):
    t = l.split()
    if not t or not t[0].isdigit(): continue
    pid = int(t[0]); m = eval(l[l.index(') (') + 2: l.index(') judges') + 1])
    base = P[pid] + [m]
    line = T.sw_pv(base, 2000000)
    if line['score'] is None or line['score'] < 29000: continue   # 詰みの筋だけ
    pv = line['pv']; cur = list(base)
    for k in range(0, len(pv), 2):
        if tuple(pv[k]) in T.board_of(cur): break
        g = eqd.eng_search('g2', cur, nodes=100000); s = eqd.eng_search('sw:0', cur, nodes=100000)
        if tuple(g['move']) != tuple(pv[k]) and tuple(s['move']) == tuple(pv[k]):
            res = []
            for v in VARS:
                r = eqd.eng_search(v[0], cur, nodes=v[1])
                hit = tuple(r['move']) == tuple(pv[k]); tot[v] += hit
                res.append('%s@%dk=%s' % (v[0], v[1] // 1000, 'HIT' if hit else T.coord(r['move'])))
            n += 1
            att = 1 if len(cur) % 2 == 0 else 2
            print(pid, '手', k + 1, T.coord(pv[k]), T.shape(T.board_of(cur), tuple(pv[k]), att), ' '.join(res), flush=True)
            break
        cur = cur + [tuple(pv[k])]
        if k + 1 < len(pv):
            if tuple(pv[k + 1]) in T.board_of(cur): break
            cur = cur + [tuple(pv[k + 1])]
print('局面', n, '当たり:', ' '.join('%s@%dk=%d' % (v[0], v[1] // 1000, tot[v]) for v in VARS))
