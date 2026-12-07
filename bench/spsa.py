#!/usr/bin/env python3
"""評価の重みを「探索の中での対局の勝ち負け」で直接合わせる (SPSA)。

静的な当てはめ (Texel、tune_eval.py) は「評価の誤差」を減らすが、探索が延長・詰み探索で
すでに読んでいる脅威を評価でも数えると二重になり、対局では弱くなることがあった
(THINKING_LOG P12・案 V・X)。ここでは重みを対局の結果だけで動かすので、二重に数える分は
結果で打ち消される。

1 回の反復: 全部の重みを同時に ±c_i ずらした θ+ と θ- を作り、同じ開局・同じ手番で
それぞれ相手 (--opp) と 1 局ずつ打つ。r = (θ+ の得点) − (θ- の得点) として
    θ_i += R · c_i · r · δ_i     (δ_i = ±1)
と動かす (fishtest の SPSA で a_k = R·c_k² としたものと同じ)。

重みは G2 に INFO p_<名前> <値> で渡す (search_set_param。評価の重みは eval_dirty で表を作り直す)。
状態は --state の JSON に反復ごとに書くので、止まっても --state を渡せば続きから回る。

例:
  python3 bench/spsa.py --engine /path/pbrain-g2 --opp rapfi-tl-n30k --tc 300 \
      --openings train.txt --params bench/spsa_eval.json --state spsa_state.json --iters 3000 -j 4
  python3 bench/spsa.py --state spsa_state.json --show      # 今の値を INFO の形で出す
"""

import argparse
import json
import os
import random
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import match  # noqa: E402
from rules import BLACK, WHITE  # noqa: E402


def load_state(path, params_path):
    if path and os.path.exists(path):
        with open(path) as f:
            return json.load(f)
    with open(params_path) as f:
        spec = json.load(f)
    return {"params": spec, "theta": {p["name"]: float(p["start"]) for p in spec}, "iter": 0, "sum_r": 0.0,
            "plus": 0.0, "minus": 0.0, "games": 0}


def info_of(theta, spec, sign=None, delta=None):
    out = {}
    for p in spec:
        v = theta[p["name"]]
        if sign is not None:
            v += sign * p["c"] * delta[p["name"]]
        v = min(p.get("hi", 1e9), max(p.get("lo", -1e9), v))
        if "members" in p:
            # まとめた倍率 (/1000): 各重みを 元の値 × 倍率 で渡す (案 DG: 少数の倍率だけを動かす)
            for m, base in p["members"].items():
                out["p_" + m] = str(int(round(base * v / 1000)))
        else:
            out["p_" + p["name"]] = str(int(round(v)))
    return out


def score(rec, color):
    w = rec.get("winner")
    if w == "draw":
        return 0.5
    return 1.0 if (w == "black") == (color == BLACK) else 0.0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--engine", help="G2 の実行ファイル")
    ap.add_argument("--opp", default="rapfi-tl-n30k", help="相手 (engines.json / engines.local.json の名前)")
    ap.add_argument("--tc", type=int, default=300)
    ap.add_argument("--rule", default="renju")
    ap.add_argument("--openings")
    ap.add_argument("--params", default=os.path.join(HERE, "spsa_eval.json"))
    ap.add_argument("--state", required=True)
    ap.add_argument("--iters", type=int, default=1000, help="この呼び出しで回す反復の数")
    ap.add_argument("--R", type=float, default=0.03)
    ap.add_argument("-j", type=int, default=2, help="同時に回す反復の数 (1 反復 = 2 局を並べて打つ)")
    ap.add_argument("--fixed", nargs="*", default=[], help="動かさないが毎回渡す INFO (key=value)")
    ap.add_argument("--log", help="反復ごとの記録 (jsonl)")
    ap.add_argument("--show", action="store_true")
    ap.add_argument("--batch", type=int, default=1, help="1 反復で同じずらし方のまま打つ開局の数 (各開局 θ+ と θ- で 1 局ずつ。同じノード数の対局は結果が決まるので、雑音は開局の選び方だけ)")
    args = ap.parse_args()

    st = load_state(args.state, args.params)
    spec = st["params"]
    if args.show:
        th = st["theta"]
        print("iter %d games %d  θ+ %.3f θ- %.3f" % (st["iter"], st["games"], st["plus"] / max(1, st["iter"]),
                                                    st["minus"] / max(1, st["iter"])))
        for p in spec:
            print("%-14s start %6d  now %8.1f" % (p["name"], p["start"], th[p["name"]]))
        print("+".join("%s=%s" % kv for kv in info_of(th, spec).items()))
        return

    reg = match.load_registry()
    opp = match.resolve_engine(args.opp, reg)
    fixed = dict(kv.split("=", 1) for kv in args.fixed)
    openings = match.load_openings(args.openings, 3, 1)
    margs = argparse.Namespace(rule=args.rule, check=7, tc=args.tc, time_factor=3.0, time_margin=1.0, protocol_log=False, match_ms=0)
    lock = threading.Lock()
    rng = random.Random(st["iter"] * 7919 + int(time.time()))
    logf = open(args.log, "a") if args.log else None
    target = st["iter"] + args.iters

    def one(_):
        with lock:
            if st["iter"] >= target:
                return
            theta = dict(st["theta"])
            delta = {p["name"]: rng.choice((-1, 1)) for p in spec}
            games = [(rng.choice(openings), rng.choice((BLACK, WHITE))) for _ in range(args.batch)]
        res = [0.0, 0.0]
        for op, color in games:
            for k, sign in enumerate((1, -1)):
                me = {"name": "g2%+d" % sign, "cmd": args.engine, "cwd": HERE,
                      "info": dict(fixed, **info_of(theta, spec, sign, delta))}
                b, w = (me, opp) if color == BLACK else (opp, me)
                rec = match.play_game(b, w, op, margs, 0)
                if rec.get("reason") == "start-error":
                    return
                res[k] += score(rec, color) / args.batch
        r = res[0] - res[1]
        with lock:
            for p in spec:
                n = p["name"]
                v = st["theta"][n] + args.R * p["c"] * r * delta[n]
                st["theta"][n] = min(p.get("hi", 1e9), max(p.get("lo", -1e9), v))
            st["iter"] += 1
            st["games"] += 2 * args.batch
            st["sum_r"] += r
            st["plus"] += res[0]
            st["minus"] += res[1]
            tmp = args.state + ".tmp"
            with open(tmp, "w") as f:
                json.dump(st, f)
            os.replace(tmp, args.state)
            if logf:
                logf.write(json.dumps({"it": st["iter"], "r": r, "s": res, "theta": {k: round(v, 1) for k, v in st["theta"].items()}}) + "\n")
                logf.flush()
            if st["iter"] % 50 == 0:
                print("iter %d  mean score %.3f" % (st["iter"], (st["plus"] + st["minus"]) / (2 * st["iter"])), flush=True)

    with ThreadPoolExecutor(args.j) as ex:
        list(ex.map(one, range(args.iters + 4 * args.j)))


if __name__ == "__main__":
    main()
