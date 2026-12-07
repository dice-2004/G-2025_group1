#!/usr/bin/env python3
"""「詰みに入る」局面集 (walkin_collect.py の出力) を、エンジンにノード数を決めて解かせ、詰みを避けられた率を出す。

避けた = Rapfi の最善手を選んだ、または選んだ手の後に古典 Rapfi (--check-nodes) で相手の詰みが読み切れない。
結果は --cache に貯め、同じ (局面, 手) の確かめは繰り返さない。

  python3 bench/walkin_solve.py --pos walkin.tsv --engine "cmd:/path/pbrain-g2+p_vct_pct=0+p_ts_pct=0" --nodes 1000000 -j 4
"""
import argparse, json, os, sys, time
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from engine import Engine, EngineError  # noqa: E402
from match import load_registry, resolve_engine  # noqa: E402
from walkin_collect import value_after  # noqa: E402


def pm(s):
    return [tuple(int(v) for v in t.split(",")) for t in s.split()]


def think(args):
    edef, moves, nodes = args
    info = dict(edef.get("info", {}))
    info["max_node"] = nodes
    e = Engine(edef["cmd"], cwd=edef.get("cwd"), name=edef["name"], pre_delay=edef.get("pre_delay", 0.0))
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info=info)
        n = len(moves)
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 60)
        return (x, y)
    except EngineError:
        return None
    finally:
        try:
            e.close()
        except Exception:
            pass


def check(args):
    moves, m, nodes = args
    v = value_after(moves + [m], nodes)
    return v is not None and v > -29000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pos", required=True)
    ap.add_argument("--engine", required=True)
    ap.add_argument("--nodes", type=int, required=True)
    ap.add_argument("--check-nodes", type=int, default=1000000)
    ap.add_argument("--cache", default=os.path.join(HERE, "..", "..", "diag", "walkin_cache.json"))
    ap.add_argument("--out", help="局面ごとの結果 (手と避けたか) を書く")
    ap.add_argument("-j", type=int, default=4)
    a = ap.parse_args()
    edef = resolve_engine(a.engine, load_registry())
    rows = [l.rstrip("\n").split("\t") for l in open(a.pos) if l.strip()]
    cache = json.load(open(a.cache)) if os.path.exists(a.cache) else {}
    with Pool(a.j) as p:
        ans = p.map(think, [(edef, pm(r[0]), a.nodes) for r in rows])
        need = []
        for r, m in zip(rows, ans):
            if m is None:
                continue
            s = "%d,%d" % m
            key = r[0] + "|" + s
            if s != r[1] and s != r[2] and key not in cache:
                need.append((key, pm(r[0]), m))
        for (key, _, _), ok in zip(need, p.map(check, [(mv, m, a.check_nodes) for _, mv, m in need])):
            cache[key] = ok
    json.dump(cache, open(a.cache, "w"))
    ok = hang = 0
    res = []
    for r, m in zip(rows, ans):
        if m is None:
            hang += 1
            res.append((r[4], None, None))
            continue
        s = "%d,%d" % m
        good = s == r[2] or (s != r[1] and cache[r[0] + "|" + s])
        ok += good
        res.append((r[4], s, good))
    if a.out:
        with open(a.out, "w") as f:
            for src, s, good in res:
                f.write("%s\t%s\t%s\n" % (src, s, good))
    print("%s nodes=%d avoided %d / %d (hang %d)" % (edef["name"], a.nodes, ok, len(rows) - hang, hang))


if __name__ == "__main__":
    main()
