# 16.141: 相手の勝ち筋が G2 の木のどこで切れるか。根 = 踏み込みの手の前 (G2 の番)、筋 = [踏み込みの手] + sw1 200 万の咎めの筋。
# G2 の読み筋の追跡 (g2-test-trace, G2_TRPATH) で、最後に根まで値が返った反復の、各手目の節点の残りの深さ、筋の手の順位・削り、筋が切れた所と理由を数える。
# 四を止める手 (受けが 1 つ) は G2 では別の道 (深さを減らさない) で読まれ M 行が出ないので、次の手目に入っていれば「強制」として続ける。
import sys, json, os, subprocess, collections
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd, trace as T
TRB = '/home/user/repo/engine/build/g2-test-trace'
P = eqd.read_pos('pos.tsv')
NODES = int(sys.argv[1]) if len(sys.argv) > 1 else 1000000
XP = sys.argv[2] if len(sys.argv) > 2 else ''
OUT = 'tr/w7/%d%s' % (NODES, ('_' + XP.replace(',', '_').replace('=', '')) if XP else ''); os.makedirs(OUT, exist_ok=True)
rows = []
for l in open('tr/w1test.log'):
    t = l.split()
    if t and t[0].isdigit(): rows.append((int(t[0]), eval(l[l.index(') (') + 2: l.index(') judges') + 1])))
def parse(err):
    """根で筋の最初の手を読むたび (RT 行) に区切る。返り値: [(it, a, b, v, {ply: [(種類, 行)]})]、v は RV の値 (なければ None)"""
    vis = []; cur = None
    for l in err.splitlines():
        t = l.split()
        if not t: continue
        if t[0] == 'RT':
            cur = [int(t[2]), int(t[8]), int(t[10]), None, collections.defaultdict(list)]; vis.append(cur); continue
        if cur is None: continue
        if t[0] == 'RV': cur[3] = int(t[4]); continue
        if t[0] not in ('N', 'X', 'P', 'M', 'R', 'V', 'U', 'Z'): continue
        if t[0] == 'N': ply = int(t[4])
        elif t[0] in ('X', 'P'): ply = int(t[3])
        else: ply = int(t[2])
        cur[4][ply].append((t[0] if t[0] != 'X' else 'X' + t[1], l))
    return vis
def kv(l): t = l.split(); return dict(zip(t[1::2], t[2::2]))
tally = collections.Counter(); summ = []
for pid, m in rows:
    base = P[pid]
    f = '%s/%d.json' % (OUT, pid)
    if os.path.exists(f):
        d = json.load(open(f)); path = [tuple(x) for x in d['path']]; out, err = d['out'], d['err']
    else:
        bf = 'tr/w7/%d/%d.json' % (NODES, pid)
        if os.path.exists(bf): path = [tuple(x) for x in json.load(open(bf))['path']]
        else:
            pv = T.sw_pv(base + [m], 2000000)['pv'][:40]
            path = [tuple(m)] + [tuple(p) for p in pv]
        env = {'G2_NODES': str(NODES), 'G2_PARAMS': 'vct_pct=0,ts_pct=0' + (',' + XP if XP else ''), 'G2_TTMB': '64', 'G2_TRPATH': ' '.join('%d,%d' % p for p in path)}
        o = subprocess.run([TRB, 'timed', 'renju', '600000', '1'], input=eqd.mstr(base) + '\n', capture_output=True, text=True, env=env)
        out, err = o.stdout, o.stderr
        json.dump({'path': path, 'out': out, 'err': err}, open(f, 'w'))
    vis = parse(err)
    full = [x for x in vis if x[3] is not None and x[1] < x[3] < x[2]]   # 窓の中で値が返った (読み切った) 根の読み
    useV = full[-1] if full else [x for x in vis if x[3] is not None][-1]
    use = useV[0]; E = useV[4]
    res = out.strip().split('\n')[-1].split()
    prof = []; death = None; red = 0.0; forced = 0
    for k in range(1, len(path) + 1):
        ev = E.get(k, [])
        if not ev: death = (k, 'leaf(probe)'); break
        kinds = set(c for c, l in ev)
        ds = [int(kv(l)['d']) for c, l in ev if c == 'N']
        dmax = max(ds) / 4 if ds else -1
        if 'Xleaf' in kinds and k < len(path) and not any(c == 'M' for c, l in ev): death = (k, 'leaf'); prof.append('%d:leaf' % k); break
        if k >= len(path): prof.append('%d:end d%.1f' % (k, dmax)); death = (k, 'end'); break
        ms = [kv(l) for c, l in ev if c == 'M']
        if ms:
            mm = max(ms, key=lambda d: int(d['nd']))
            red += int(mm['r']) / 4
            prof.append('%d:%s d%.1f #%s r%.2f e%.2f' % (k, T.coord(path[k]), dmax, mm['i'], int(mm['r']) / 4, int(mm['ext']) / 4))
            continue
        if 'Xtt' in kinds: death = (k, 'tt'); prof.append('%d:%s d%.1f tt' % (k, T.coord(path[k]), dmax)); break
        if 'Xfut' in kinds: death = (k, 'fut'); prof.append('%d:%s d%.1f fut' % (k, T.coord(path[k]), dmax)); break
        if 'P' in kinds: death = (k, 'mcp'); prof.append('%d:%s d%.1f mcp' % (k, T.coord(path[k]), dmax)); break
        if E.get(k + 1): forced += 1; prof.append('%d:%s d%.1f 強制' % (k, T.coord(path[k]), dmax)); continue
        us = [kv(l) for c, l in ev if c == 'U']
        if us:
            u = us[-1]; death = (k, 'unvisited(best %s bm %s searched %s n %s)' % (u['best'], u['bm'], u['searched'], u['n']))
            prof.append('%d:%s d%.1f 未読' % (k, T.coord(path[k]), dmax)); break
        death = (k, 'leaf(forced)' if dmax <= 0 else 'other'); prof.append('%d:%s d%.1f %s' % (k, T.coord(path[k]), dmax, death[1])); break
    k = death[0]
    side = '攻め' if k % 2 == 1 else '受け'
    shp = ''
    if k < len(path):
        cur = base + path[:k]
        att = 1 if len(cur) % 2 == 0 else 2
        shp = ''.join('[%s]' % x for x in T.shape(T.board_of(cur), path[k], att))
    cause = death[1].split('(')[0]
    tally[(cause, side)] += 1
    summ.append({'pid': pid, 'k': k, 'cause': death[1], 'side': side, 'len': len(path), 'red': red, 'forced': forced, 'move': T.coord(path[k]) if k < len(path) else '-', 'shape': shp, 'chosen': res[0] == '%d,%d' % tuple(m)})
    print(pid, '手', T.coord(m), 'G2 の手', res[0], '反復', use, '根の値', useV[3], '値', res[1], '深さ', res[2], '| 筋', len(path), '手 | 切れた所', k, '手目', side, T.coord(path[k]) if k < len(path) else '-', shp, death[1], '| 削りの和 %.2f 強制 %d' % (red, forced), flush=True)
    print('   ', ' | '.join(prof[:30]), flush=True)
print('集計', dict(tally))
json.dump(summ, open(OUT + '/summary.json', 'w'))
