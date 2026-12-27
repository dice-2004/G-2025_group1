# 16.141: 踏み込みの手の後、sw1 (200 万) の咎めの筋を進め、攻める側 (相手) の番の局面ごとに G2 10 万・sw1 10 万の手が筋の手と同じかを見る。
# 最初に G2 が筋の攻めの手を選ばなくなった所 = G2 が攻めの続きを見つけない所 (何手目・どんな形の手か)
import sys, json
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd, trace as T
P = eqd.read_pos('pos.tsv')
for l in open('tr/w1test.log'):
    t = l.split()
    if not t or not t[0].isdigit(): continue
    pid = int(t[0]); m = eval(l[l.index(') (') + 2: l.index(') judges') + 1])
    base = P[pid] + [m]
    line = T.sw_pv(base, 2000000)
    pv = line['pv']
    out = []; first = None
    cur = list(base)
    for k in range(0, min(len(pv), 24), 2):   # k: 攻める側の手 (相手) の位置
        if tuple(pv[k]) in T.board_of(cur): break
        g = eqd.eng_search('g2', cur, nodes=100000); s = eqd.eng_search('sw:0', cur, nodes=100000)
        att = 1 if len(cur) % 2 == 0 else 2
        shp = T.shape(T.board_of(cur), tuple(pv[k]), att)
        mark = '%d:%s%s g2=%s%s sw=%s%s' % (k + 1, T.coord(pv[k]), ''.join('[%s]' % x for x in shp), T.coord(g['move']), '' if tuple(g['move']) == tuple(pv[k]) else '*', T.coord(s['move']), '' if tuple(s['move']) == tuple(pv[k]) else '*')
        out.append(mark)
        if first is None and tuple(g['move']) != tuple(pv[k]): first = (k + 1, T.coord(pv[k]), shp)
        cur = cur + [tuple(pv[k])]
        if k + 1 < len(pv):
            if tuple(pv[k + 1]) in T.board_of(cur): break
            cur = cur + [tuple(pv[k + 1])]
    print(pid, T.coord(m), 'sw1 200万 値', line['score'], '筋の長さ', len(pv), '| G2 が最初に外す攻めの手:', first, '|', '  '.join(out), flush=True)
