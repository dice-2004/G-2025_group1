#!/usr/bin/env python3
"""2 水準の (一部実施) 要因計画で、既定で無効のフラグ群の効果を対局でまとめて測る (THINKING_LOG 16.135)。

1 つずつの A/B (352 局 対 352 局) では 1 つのフラグの差しか分からないが、要因計画では
すべての対局がすべてのフラグの比較に使われる。各組 (フラグの on/off の組み合わせ) が
各「升」(開局 x G2 の色) を同じ回数ずつ打つので、開局と色の偏りは比較から正確に消える。

使い方:
  # 対局 (計画ファイルは下の例。--cells で升の範囲を分ければ複数のマシンで分担できる)
  python3 bench/factorial.py run --plan PLAN.json --engine cmd:/path/to/pbrain-g2 --opp rapfi-n1m \\
      --rule renju --tc 3000 --openings bench/openings/renju_nnbal44.txt -j 4 --out DIR [--cells 0-43] [--resume]
  # 集計 (複数のディレクトリをまとめてよい。既定では升の全組がそろった「ブロック」だけ使う)
  python3 bench/factorial.py analyze DIR [DIR ...]

計画ファイル (JSON):
  {"factors": [{"name": "NB", "on": {"p_rs_dfx": "1"}}, ...],   # on のときに送る INFO
   "generators": {"LD": ["NB", "IE", "MB", "IP", "IO"]},       # 一部実施: LD の水準 = 他の水準の積
   "reps": 1, "seed": 135,
   "g2": "both"}                                                # "black" / "white" なら G2 がその色の升だけ (既定 both)
generators に無い因子 (基本因子) の全組み合わせを作り、generators の因子はその積で決める
(例: 6 因子で LD = NB*IE*MB*IP*IO なら 32 組、分解能 VI。主効果と 2 因子の交互作用が互いに交絡しない)。

対局の順番: 升の順をシードで並べ替え、升ごとに全組を (組の順も並べ替えて) 続けて打つ。
1 つの升の全組 = 1 ブロック。時間による機械の速さの揺れもブロックの中で打ち消される。
途中で止めても、そろったブロックだけで偏りのない比較ができる。
"""
import argparse
import concurrent.futures as cf
import itertools
import json
import math
import os
import random
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import match  # noqa: E402  (play_game・resolve_engine・load_openings をそのまま使う)


# ---------------------------------------------------------------- design
def load_plan(path):
    with open(path) as f:
        plan = json.load(f)
    names = [fa["name"] for fa in plan["factors"]]
    gens = plan.get("generators", {})
    for g, src in gens.items():
        if g not in names or any(s not in names or s in gens for s in src):
            sys.exit("bad generator %s = %s" % (g, src))
    plan.setdefault("reps", 1)
    plan.setdefault("seed", 1)
    if plan.get("g2", "both") not in ("both", "black", "white"):
        sys.exit("bad g2 side %s (both / black / white)" % plan["g2"])
    return plan


def design(plan):
    """組の一覧: 各組は {因子名: +1/-1}。基本因子の全組み合わせ (-1 から) と、生成因子 = 積。"""
    names = [fa["name"] for fa in plan["factors"]]
    gens = plan.get("generators", {})
    base = [n for n in names if n not in gens]
    configs = []
    for lv in itertools.product((-1, 1), repeat=len(base)):
        c = dict(zip(base, lv))
        for g, src in gens.items():
            c[g] = math.prod(c[s] for s in src)
        configs.append({n: c[n] for n in names})
    return configs


def schedule(plan, n_open):
    """(rep, 升の順位, 升, 組) の並び。升 = 開局番号 * 2 + (0: G2 が黒, 1: G2 が白)。
    計画の "g2" が "black" (または "white") なら、G2 がその色の升だけを打つ (升の番号はそのまま、順位は 0 から)。"""
    configs = design(plan)
    ncell = 2 * n_open
    side = plan.get("g2", "both")
    use = [c for c in range(ncell) if side == "both" or (c % 2 == 0) == (side == "black")]
    out = []
    for rep in range(plan["reps"]):
        rnd = random.Random("%s/%d" % (plan["seed"], rep))
        cells = list(use)
        rnd.shuffle(cells)
        for rank, cell in enumerate(cells):
            order = list(range(len(configs)))
            rnd.shuffle(order)
            for ci in order:
                out.append((rep, rank, cell, ci))
    return configs, out


def job_id(rep, cell, ci, ncell, ncfg):
    return (rep * ncell + cell) * ncfg + ci


def parse_range(text, n):
    if not text:
        return set(range(n))
    out = set()
    for part in text.split(","):
        a, _, b = part.partition("-")
        out.update(range(int(a), (int(b) if b else int(a)) + 1))
    return out


# ---------------------------------------------------------------- run
def cmd_run(args):
    plan = load_plan(args.plan)
    reg = match.load_registry()
    base = match.resolve_engine(args.engine, reg)
    opp = match.resolve_engine(args.opp, reg)
    openings = match.load_openings(args.openings, 3, 0)
    configs, sched = schedule(plan, len(openings))
    ncell, ncfg = 2 * len(openings), len(configs)
    ranks = parse_range(args.cells, ncell)

    engines = []
    for ci, c in enumerate(configs):
        e = dict(base)
        e["info"] = dict(base.get("info", {}))
        for fa in plan["factors"]:
            if c[fa["name"]] > 0:
                e["info"].update({k: str(v) for k, v in fa["on"].items()})
        e["name"] = "c%02d" % ci
        engines.append(e)

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "config.json"), "w") as f:
        json.dump({"args": vars(args), "plan": plan, "configs": configs, "engine": base, "opp": opp,
                   "openings": [list(map(list, op)) for op in openings]}, f, ensure_ascii=False, indent=1)
    gpath = os.path.join(args.out, "games.jsonl")
    done = set()
    if args.resume and os.path.exists(gpath):
        keep = []
        for l in open(gpath):
            try:
                r = json.loads(l)
            except ValueError:
                continue   # 書きかけの最後の行
            if r["job"] not in done:
                done.add(r["job"])
                keep.append(r)
        with open(gpath, "w") as f:
            for r in keep:
                f.write(json.dumps(r, ensure_ascii=False) + "\n")
        print("resume: %d games done" % len(done), flush=True)
    todo = [(rep, rank, cell, ci) for rep, rank, cell, ci in sched
            if rank in ranks and job_id(rep, cell, ci, ncell, ncfg) not in done]
    print("plan: %d configs x %d cells x %d reps (G2 %s); this run: %d games (cells ranks %s)" % (
        ncfg, len({j[2] for j in sched}), plan["reps"], plan.get("g2", "both"), len(todo), args.cells or "all"), flush=True)
    margs = argparse.Namespace(rule=args.rule, check=args.check, tc=args.tc, match_ms=0, time_factor=args.time_factor,
                               time_margin=args.time_margin, protocol_log=False)

    def one(rep, rank, cell, ci):
        op = openings[cell // 2]
        g2black = cell % 2 == 0
        e = engines[ci]
        r = match.play_game(e, opp, op, margs, cell) if g2black else match.play_game(opp, e, op, margs, cell)
        r.update({"job": job_id(rep, cell, ci, ncell, ncfg), "rep": rep, "rank": rank, "cell": cell, "cfg": ci,
                  "g2": "black" if g2black else "white", "levels": configs[ci]})
        return r

    lock = threading.Lock()
    gf = open(gpath, "a")
    t0, n = time.time(), 0
    with cf.ThreadPoolExecutor(max_workers=args.concurrency) as ex:
        futs = [ex.submit(one, *j) for j in todo]   # 投入順 = 打つ順 (ブロックごとに続けて)
        for fut in cf.as_completed(futs):
            r = fut.result()
            with lock:
                gf.write(json.dumps(r, ensure_ascii=False) + "\n")
                gf.flush()
                n += 1
                if not args.quiet or n % 32 == 0:
                    print("[%d/%d] %.0f games/h | job %d cfg c%02d %s: %s by %s" % (
                        n, len(todo), n * 3600 / max(1, time.time() - t0), r["job"], r["cfg"], r["g2"],
                        r["winner"], r["reason"]), flush=True)
    gf.close()


# ---------------------------------------------------------------- analyze
def load_games(dirs):
    plan, configs, recs = None, None, {}
    for d in dirs:
        with open(os.path.join(d, "config.json")) as f:
            cfg = json.load(f)
        if plan is None:
            plan, configs = cfg["plan"], cfg["configs"]
        elif cfg["configs"] != configs:
            sys.exit("%s: different design" % d)
        for l in open(os.path.join(d, "games.jsonl")):
            try:
                r = json.loads(l)
            except ValueError:
                continue
            recs[r["job"]] = r
    return plan, configs, list(recs.values())


def score(r):
    w = r["winner"]
    return 1.0 if w == r["g2"] else 0.0 if w in ("black", "white") else 0.5


def g2_times(r):
    first = "black" if len(r["opening"]) % 2 == 0 else "white"
    return r["times"][(0 if r["g2"] == first else 1)::2]


def contrasts(names):
    out = [(n,) for n in names]
    out += list(itertools.combinations(names, 2))
    return out


def estimate(blocks, configs, term):
    """ブロックごとに (項 = +1 の平均) - (項 = -1 の平均) を取り、その平均と標準誤差。"""
    cs = []
    for games in blocks:
        hi = [score(r) for r in games if math.prod(configs[r["cfg"]][n] for n in term) > 0]
        lo = [score(r) for r in games if math.prod(configs[r["cfg"]][n] for n in term) < 0]
        if hi and lo:
            cs.append(sum(hi) / len(hi) - sum(lo) / len(lo))
    if not cs:
        return float("nan"), float("nan"), 0
    m = sum(cs) / len(cs)
    if len(cs) < 2:
        return m, float("nan"), 1
    sd = math.sqrt(sum((c - m) ** 2 for c in cs) / (len(cs) - 1))
    return m, sd / math.sqrt(len(cs)), len(cs)


def cmd_analyze(args):
    plan, configs, recs = load_games(args.dirs)
    names = [fa["name"] for fa in plan["factors"]]
    ncfg = len(configs)
    byblock = {}
    for r in recs:
        byblock.setdefault((r["rep"], r["cell"]), []).append(r)
    full = [g for g in byblock.values() if len({r["cfg"] for r in g}) == ncfg]
    blocks = full if not args.all_blocks else list(byblock.values())
    games = [r for g in blocks for r in g]
    if not games:
        sys.exit("no complete blocks yet (%d games)" % len(recs))
    mean = sum(score(r) for r in games) / len(games)
    k_elo = 400 / math.log(10) / max(0.05, mean * (1 - mean))
    bad = {}
    for r in recs:
        if r["reason"] in ("timeout", "engine-error", "start-error"):
            bad[r["cfg"]] = bad.get(r["cfg"], 0) + 1
    print("games %d (%d complete blocks of %d configs; %d games in all) | G2 mean score %.3f | 1%% score = %.1f Elo" % (
        len(games), len(full), ncfg, len(recs), mean, k_elo / 100))
    if bad:
        print("errors/timeouts by config:", ", ".join("c%02d %d" % kv for kv in sorted(bad.items())))
    print("%-10s %8s %7s %9s %7s | %8s %8s | %s" % ("term", "effect", "SE", "z", "Elo", "black", "white", "G2 move s on/off"))
    res = {}
    for term in contrasts(names):
        m, se, nb = estimate(blocks, configs, term)
        mb, _, _ = estimate([g for g in blocks if g[0]["g2"] == "black"], configs, term)
        mw, _, _ = estimate([g for g in blocks if g[0]["g2"] == "white"], configs, term)
        res[term] = (m, se)
        tinfo = ""
        if len(term) == 1:
            on = [t for r in games if configs[r["cfg"]][term[0]] > 0 for t in g2_times(r)]
            off = [t for r in games if configs[r["cfg"]][term[0]] < 0 for t in g2_times(r)]
            tinfo = "%.3f / %.3f" % (sum(on) / max(1, len(on)), sum(off) / max(1, len(off)))
        print("%-10s %+8.4f %7.4f %+9.2f %+7.1f | %+8.4f %+8.4f | %s" % (
            "x".join(term), m, se, m / se if se > 0 else 0, m * k_elo, mb, mw, tinfo))
    se1 = sum(res[(n,)][1] for n in names) / len(names)
    print("(effect = score difference on - off, per game; x352 games: SE %.1f games)" % (se1 * 352))
    # 事前に決めた選び方 (THINKING_LOG 16.135): 主効果 >= +1 SE の因子を選び、|交互作用| >= 2.5 SE の項だけで
    # 「ほかの因子を選んだ水準に置いたときの効果」を見て、+1 SE 未満の因子を小さい順に外す。
    sel = [n for n in names if res[(n,)][0] >= res[(n,)][1]]
    big = {t: v for t, v in res.items() if len(t) == 2 and abs(v[0]) >= 2.5 * v[1]}
    while sel:
        ce = {}
        for n in sel:
            v = res[(n,)][0]
            for t, (m, _) in big.items():
                if n in t:
                    other = t[0] if t[1] == n else t[1]
                    v += m if other in sel else -m
            ce[n] = v
        worst = min(sel, key=lambda n: ce[n])
        if ce[worst] >= res[(worst,)][1]:
            break
        sel.remove(worst)
    gain = sum(res[(n,)][0] for n in sel) - sum(m for t, (m, _) in res.items()
                                               if len(t) == 2 and ((t[0] in sel) != (t[1] in sel)))
    print("large interactions (|z| >= 2.5):", ", ".join("x".join(t) for t in big) or "none")
    print("selected set: %s | model gain vs all-off %+.4f (%+.1f Elo; biased upward by selection, confirm on new games)" % (
        "+".join(sel) or "(none)", gain, gain * k_elo))
    fut = all(res[(n,)][0] < 0.5 * res[(n,)][1] for n in names)
    print("interim futility rule (all main effects < +0.5 SE): %s" % ("MET" if fut else "not met"))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--plan", required=True)
    r.add_argument("--engine", required=True, help="測る G2 (match.py と同じ書き方)")
    r.add_argument("--opp", required=True, help="相手 (例: rapfi-n1m)")
    r.add_argument("--rule", default="renju", choices=sorted(match.RULE_GOMOCUP_CODE))
    r.add_argument("--check", type=int, default=7)
    r.add_argument("--tc", type=int, default=3000)
    r.add_argument("--time-factor", type=float, default=3.0)
    r.add_argument("--time-margin", type=float, default=1.0)
    r.add_argument("--openings", required=True)
    r.add_argument("--cells", default="", help="打つ升の順位の範囲 (例: 0-43)。空 = すべて")
    r.add_argument("--concurrency", "-j", type=int, default=4)
    r.add_argument("--out", required=True)
    r.add_argument("--resume", action="store_true")
    r.add_argument("--quiet", action="store_true")
    a = sub.add_parser("analyze")
    a.add_argument("dirs", nargs="+")
    a.add_argument("--all-blocks", action="store_true", help="そろっていないブロックも使う (偏りうる)")
    args = ap.parse_args()
    cmd_run(args) if args.cmd == "run" else cmd_analyze(args)


if __name__ == "__main__":
    main()
