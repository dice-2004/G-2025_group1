#!/usr/bin/env python3
"""根の手の並びの比べ (THINKING_LOG 16.51): 同じ局面を G2 と表なし Rapfi (G2 の評価) に同じノード数で読ませ、
根の手ごとの読み (何番目に読んだか・値・ノード数) を深さごとに取り出して比べる。

準備: engine で `make rdump` (build/g2-test-rdump)、Rapfi はローカル改造版 (RAPFI_RDUMP で根の手ごとに
"RD 深さ 何番目 x,y 値 ノード数 最善か CUT と [置換表の手あり*3 + 深さ 2-3/4-7/8+] ごとの 切りの数 1手目 3手目まで 何手目の和、続けて同じ分け方の切れなかった節点の数、残りの深さ 0-1/1-2/2-3/3+ ごとの (手を読んだ節点の数, 読んだ手の数)" を標準エラーに出す) を /home/user/rapfi-rd/run.sh から起動する。

usage: root_order.py <局面 tsv (white_early_probe の形: 手順 悪手 Rapfi長考の最善 ...)> <ノード数> [G2_PARAMS] > out.json
"""
import sys, os, json, subprocess, tempfile, time
from multiprocessing import Pool
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, R + "/bench")
from engine import Engine
G2 = os.environ.get("G2RD", R + "/engine/build/g2-test-rdump")
RAPFI = os.environ.get("RAPFI_RD", "/home/user/rapfi-rd/run.sh")


def parse(lines):
    """深さごとに、最後の通し (aspiration の読み直しは後のほう) の [(何番目, 手, 値, ノード数, 最善か)]"""
    by = {}
    for l in lines:
        f = l.split()
        if len(f) < 7 or f[0] != "RD": continue
        d, i, mv, v, n, b = int(f[1]), int(f[2]), f[3], int(f[4]), int(f[5]), int(f[6])
        if "stop" in f[7:]: continue
        cur = by.setdefault(d, [[]])
        if i == 1 and cur[-1]: cur.append([])
        cur[-1].append((i, mv, v, n, b))
    out = {}
    for d, passes in by.items():
        out[d] = passes[-1]
        out[d + 0.5] = sum(x[3] for p in passes for x in p)   # 深さの全ノード (読み直し込み)
    return out


def g2(args):
    moves, nodes, params = args
    env = dict(os.environ, G2_NODES=str(nodes), G2_PARAMS=params)
    p = subprocess.run([G2, "timed", "renju", "1000000", "1"], input=moves + "\n", env=env,
                       capture_output=True, text=True)
    mv = p.stdout.split()[0]
    return mv, p.stderr.splitlines()


def rapfi(args):
    moves, nodes = args
    fd, path = tempfile.mkstemp(prefix="rd_")
    os.close(fd)
    os.environ["RD_OUT"] = path
    mv = [tuple(map(int, m.split(","))) for m in moves.split()]
    n = len(mv)
    e = Engine([RAPFI], name="r", log=[], pre_delay=0.05)
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info={"max_node": nodes})
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(mv)], time.monotonic() + 600)
    finally:
        e.close()
    time.sleep(0.1)
    lines = open(path).read().splitlines()
    os.unlink(path)
    return "%d,%d" % (x, y), lines


def main():
    rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[1]) if l.strip()]
    nodes = int(sys.argv[2])
    params = sys.argv[3] if len(sys.argv) > 3 else "rs_tact=0,vct_pct=0,ts_pct=0"
    with Pool(int(os.environ.get("J", "2"))) as p:
        gr = p.map(g2, [(r[0], nodes, params) for r in rows])
        rr = p.map(rapfi, [(r[0], nodes) for r in rows])
    res = []
    for r, (gm, gl), (rm, rl) in zip(rows, gr, rr):
        gd, rd = parse(gl), parse(rl)
        gc = [list(map(int, l.split()[1:39])) for l in gl if l.startswith("CUT")]
        rc = [list(map(int, l.split()[8:46])) for l in rl if l.startswith("RD") and "CUT" in l]
        res.append({"g2_cut": gc[-1] if gc else None, "rapfi_cut": rc[-1] if rc else None, "pos": r[0], "bad": r[1], "best": r[2], "id": r[-1], "g2": gm, "rapfi": rm,
                    "g2_rd": {str(k): v for k, v in gd.items()}, "rapfi_rd": {str(k): v for k, v in rd.items()}})
    json.dump(res, sys.stdout)


if __name__ == "__main__":
    main()
