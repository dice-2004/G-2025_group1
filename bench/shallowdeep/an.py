#!/usr/bin/env python3
# 15.43: 浅い読み (3 万ノード) が深い読み (100 万ノード、Rapfi と一致) の手を捨てた理由を 1 局面ずつ調べる
# usage: an.py cand.tsv out.jsonl   (cand.tsv: idx moves S D)
import sys, subprocess, json, re, os
from multiprocessing import Pool
TR = os.environ.get("TR", "/home/user/work/bin/g2t-trace")   # make trace の build/g2-test-trace
NS, ND, MS = int(os.environ.get("NS", 30000)), int(os.environ.get("ND", 1000000)), int(os.environ.get("MS", 5000))

CB, CP = os.environ.get("CHILD_BIN"), os.environ.get("CHILD_PARAMS")   # 15.51: 手の後の読み筋を別のバイナリ・設定 (ME の形など) で作る

def run(moves, nodes, path=None, params=None, verbose=False, binary=None):
    env = dict(os.environ, G2_NODES=str(nodes))
    if path: env['G2_TRPATH'] = ' '.join(path)
    if params: env['G2_PARAMS'] = params
    if verbose: env['G2_VERBOSE'] = '1'
    p = subprocess.run([binary or TR, 'timed', 'renju', str(MS), '1'], input=moves + '\n', capture_output=True, text=True, env=env)
    return p.stdout.strip(), p.stderr

def iters(err):
    out = []
    for l in err.splitlines():
        m = re.match(r'depth\s+(\d+) sel\s+\d+ score\s+(-?\d+).* pv ([\d, ]+?) \|', l)
        if m: out.append((int(m.group(1)), int(m.group(2)), m.group(3).split()))
    return out

def child(moves, mv):
    # 手 mv を打った後を深く読む: (手番側から見た mv の値, 読み筋)。受けが一つしかない局面 (五を止める等) は打ち進める
    seq = moves + ' ' + mv; forced = []; sign = -1
    for _ in range(12):
        o, e = run(seq, ND, verbose=True, binary=CB, params=CP)
        t = o.split()
        if len(t) >= 6 and t[3] == '0' and t[5] in ('block-five', 'only-move') and t[0] != '-1,-1':
            forced.append(t[0]); seq += ' ' + t[0]; sign = -sign; continue
        break
    it = iters(e)
    sc = int(t[1])
    pv = it[-1][2] if it else [t[0]]
    return sign * sc, forced + pv, (it[-1][0] if it else 0)

def parse_trace(err):
    # 最後に読み終えた反復を対象に、筋の各手数で起きたことを集める
    its = {}
    cur = None
    for l in err.splitlines():
        t = l.split()
        if not t: continue
        if t[0] == 'RT': cur = int(t[2]); its.setdefault(cur, {'root': [], 'vis': []}); its[cur]['root'].append(dict(i=int(t[4]), searched=int(t[6]), a=int(t[8]))); its[cur]['vis'].append([])
        elif t[0] == 'RV' and cur is not None: its[cur]['root'][-1]['v'] = int(t[4])
        elif cur is not None and t[0] in ('N', 'X', 'M', 'R', 'V', 'P', 'U', 'Z'):
            its[cur]['vis'][-1].append(l)
    for d in its: its[d]['ev'] = max(its[d]['vis'], key=len)   # 置換表で返っただけの訪問ではなく、実際に読んだ訪問
    return its

def kv(l):
    t = l.split(); i = t.index('ply')
    return dict(zip(t[i::2], t[i + 1::2]))

def last_visits(evs):
    # 手数ごとに最後の訪問 (N 行で区切る) の出来事を残す
    vis = {}
    for l in evs:
        t = l.split(); k = t[0]
        ply = int(t[t.index('ply') + 1])
        if k == 'N': vis[ply] = [l]; continue
        vis.setdefault(ply, []).append(l)
    return vis

def summarize(vis, plen):
    # 筋の手数ごと: 'full' (全部の深さで読んだ) / 'lmr' / 'mcp' / 'notvisited' / 'leaf' / 'tt' / 'fut'
    out = []
    for ply in range(1, plen + 1):
        if ply not in vis: out.append(dict(ply=ply, k='absent')); break
        ev = vis[ply]; e = dict(ply=ply)
        n = ev[0].split()
        if n[0] == 'N': e['d'] = int(n[6]); e['pv'] = int(n[12]); e['cut'] = int(n[14])
        kinds = [l.split()[0] for l in ev]
        if 'X' in kinds:
            x = ev[kinds.index('X')].split(); e['k'] = x[1]; out.append(e); break
        if ply == plen: e['k'] = 'end'; out.append(e); break
        if 'P' in kinds:
            p = kv(ev[kinds.index('P')]); e.update(k='mcp', searched=int(p['searched']), lim=int(p['lim']), hm=int(p['hm'])); out.append(e); break
        if 'M' in kinds:
            m = ev[len(kinds) - 1 - kinds[::-1].index('M')].split(); d = dict(zip(m[1::2], m[2::2]))
            e.update(i=int(d['i']), searched=int(d['searched']), r=int(d['r']), ext=int(d['ext']), hm=int(d['hm']), mcp=int(d['mcp']), f=int(d['f']), t3=int(d['t']), df=int(d['df']), tt=int(d['tt']))
            e['research'] = 'R' in kinds
            if 'V' in kinds: e['v'] = int(ev[len(kinds) - 1 - kinds[::-1].index('V')].split()[4])
            e['k'] = 'lmr' if e['r'] > 0 else 'full'
            out.append(e)
            if e['r'] > 0 and not e['research']: break
            continue
        if 'U' in kinds:
            u = ev[kinds.index('U')].split(); e.update(k='notvisited', searched=int(u[10]), n=int(u[12]), ubm=u[8])
            z = [l for l in ev if l.startswith('Z')]
            if z: e['bm'] = z[-1].split()[6]
            out.append(e); break
        if ply + 1 in vis: e['k'] = 'forced'; out.append(e); continue   # 五を止める一手 (M 行なし) は全部の深さで読む
        e['k'] = 'none'; out.append(e); break
    return out

def trace_line(moves, path, itd=None):
    o, e = run(moves, NS, path=path)
    its = parse_trace(e)
    full = [d for d in sorted(its) if any('v' in r for r in its[d]['root'])]
    if not full: return None
    d = itd if itd in full else full[-1]   # 最後に読み終えた反復 (途中で止まった反復は値が 0 になる)
    vis = last_visits(its[d]['ev'])
    z1 = [l for l in vis.get(1, []) if l.startswith('Z')]
    return dict(it=d, root=[r for r in its[d]['root'] if 'v' in r], steps=summarize(vis, len(path) - 1),
                refu=z1[-1].split()[6] if z1 else None)

def ana(row):
    try: return ana1(row)
    except Exception as ex:
        import traceback
        return dict(idx=row[0], error=traceback.format_exc()[-600:])

def ana1(row):
    idx, moves, S, D = row
    res = dict(idx=idx, S=S, D=D)
    o, e = run(moves, NS, verbose=True)
    it = iters(e); res['s_depth'] = it[-1][0] if it else 0
    res['s_best_by_it'] = [(d, pv[0], sc) for d, sc, pv in it]
    o, e = run(moves, ND, verbose=True)
    it = iters(e); res['d_depth'] = it[-1][0] if it else 0
    res['d_best_by_it'] = [(d, pv[0], sc) for d, sc, pv in it]
    # D が最後まで最善になった反復
    k = len(it)
    while k > 0 and it[k - 1][2][0] == D: k -= 1
    res['d_switch'] = it[k][0] if k < len(it) else None
    for name, mv in (('S', S), ('D', D)):
        v, pv, cd = child(moves, mv)
        res[name + '_deep'] = v; res[name + '_pv'] = pv; res[name + '_cdepth'] = cd
        t = trace_line(moves, [mv] + pv[:14], res['s_depth'])
        res[name + '_tr'] = t
        if t and t['refu'] and pv and t['refu'] != pv[0]:
            # 浅い読みの反駁 X が深い読みの反駁と違う: X の後を深く読み、深い読みの手 (受けの筋) を追う
            v2, pv2, _ = child(moves + ' ' + mv, t['refu'])
            res[name + '_xpv'] = [t['refu']] + pv2
            res[name + '_xdeep'] = -v2
            res[name + '_xtr'] = trace_line(moves, [mv, t['refu']] + pv2[:13], res['s_depth'])
    abl = {}
    for p in ('rs_lmr=0', 'rs_mcp=0', 'rs_wr=0', 'rs_xd=0', 'rs_fut=0', 'rs_ext3=0'):
        o, e = run(moves, NS, params=p)
        abl[p] = o.split()[0] if o else '?'
    res['abl'] = abl
    return res

if __name__ == '__main__':
    rows = [l.rstrip('\n').split('\t') for l in open(sys.argv[1]) if l.strip()]
    with Pool(int(os.environ.get('J', '3'))) as p, open(sys.argv[2], 'w') as f:
        for r in p.imap_unordered(ana, rows):
            f.write(json.dumps(r) + '\n'); f.flush()
