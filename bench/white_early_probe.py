#!/usr/bin/env python3
"""白番の序盤の悪手の局面で、G2 が時間を増やすと古典 Rapfi 長考の正解に近づくかを調べる。
usage: probe.py label <in.tsv> <rule> <nodes> > base.tsv     # 位置ごとに Rapfi 長考の最善手・評価と、悪手の損
       probe.py g2 <base.tsv> <rule> <tc_ms|nN> <nodes> > out.tsv
"""
import sys, os, re, time
from multiprocessing import Pool
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, R + "/bench")
import match
from engine import Engine
from rules import RULE_GOMOCUP_CODE
EV = re.compile(r"Eval ([+-]?M?\d+)")
G2 = os.environ.get("G2", R + "/engine/build/pbrain-g2")

def stones(moves):
    n = len(moves)
    return [(x, y, 1 if (i % 2) == (n % 2) else 2) for i, (x, y) in enumerate(moves)]

def pm(s):
    return [tuple(map(int, m.split(","))) for m in s.split()]

def evnum(e):
    if e is None: return None
    if "M" in e: return -20000 if e.startswith("-") else 20000
    return int(e)

def rapfi(args):
    moves, rule, nodes = args
    d = match.resolve_engine("rapfi", match.load_registry())
    log = []
    eng = Engine(d["cmd"], cwd=d.get("cwd"), name="rapfi", log=log, pre_delay=0.05)
    try:
        eng.start(15, 1000000, RULE_GOMOCUP_CODE[rule], {"max_node": nodes})
        x, y, _ = eng.board(stones(moves), time.monotonic() + 600)
    finally:
        eng.close()
    ev = None
    for l in log:
        m = EV.search(l)
        if m: ev = m.group(1)
    return evnum(ev), (x, y)

def g2(args):
    moves, rule, tc = args
    info = {}
    # 環境変数 G2_INFO="p_rs_tact=0,p_x=1": G2 の設定を INFO で渡す
    for kv in filter(None, os.environ.get("G2_INFO", "").split(",")):
        k, v = kv.split("=", 1)
        info[k] = v
    if tc.startswith("n"):
        info["max_node"] = int(tc[1:]); t = 10000000
    else:
        t = int(tc)
    eng = Engine([G2], name="g2")
    try:
        eng.start(15, t, RULE_GOMOCUP_CODE[rule], info)
        x, y, _ = eng.board(stones(moves), time.monotonic() + t / 1000 * 3 + 600)
    finally:
        eng.close()
    return (x, y)

def main():
    cmd = sys.argv[1]
    if cmd == "label":
        rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[2]) if l.strip()]
        rule, nodes = sys.argv[3], int(sys.argv[4])
        jobs = []
        for r in rows:
            mv = pm(r[0]); bad = tuple(map(int, r[1].split(",")))
            jobs += [(mv, rule, nodes), (mv + [bad], rule, nodes)]
        with Pool(4) as p:
            res = p.map(rapfi, jobs)
        for i, r in enumerate(rows):
            (e, best), (ea, _) = res[2 * i], res[2 * i + 1]
            loss = None if e is None or ea is None else e + ea
            print("\t".join([r[0], r[1], "%d,%d" % best, str(e), str(loss), r[-1]]), flush=True)
    else:
        rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[2]) if l.strip()]
        rule, tc, nodes = sys.argv[3], sys.argv[4], int(sys.argv[5])
        with Pool(4) as p:
            ans = p.map(g2, [(pm(r[0]), rule, tc) for r in rows])
            need = [(pm(r[0]) + [a], rule, nodes) for r, a in zip(rows, ans)
                    if "%d,%d" % a not in (r[1], r[2])]
            evs = dict(zip([tuple(map(tuple, j[0])) for j in need], p.map(rapfi, need)))
        for r, a in zip(rows, ans):
            s = "%d,%d" % a
            if s == r[2]: loss = 0
            elif s == r[1]: loss = int(r[4])
            else:
                ea = evs[tuple(pm(r[0]) + [a])][0]
                loss = int(r[3]) + ea
            print("\t".join([r[0], s, str(loss), r[-1]]), flush=True)

main()
