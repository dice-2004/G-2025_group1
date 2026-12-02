#!/usr/bin/env python3
"""局面ごとに G2 自身の探索の値 (手番側から。詰みなら +M / -M) を付ける。評価を「自分の深い読み」に合わせる調整用 (案 AD)。

  python3 engine/tests/g2_label.py --rule renju --ms 1000 -j 4 positions.txt > labels.txt
出力は 1 行 1 局面で "<値> <G2 の着手>" (rapfi_label.py と同じ形)。G2_PARAMS は g2-test にそのまま渡る。
"""
import argparse, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
G2T = os.path.join(HERE, "..", "build", "g2-test")
RULE = {"renju": 4, "freestyle": 0, "standard": 1}
WIN_MIN = 29000


def run_chunk(lines, rule, ms):
    out = subprocess.run([G2T, "timed", str(RULE[rule]), str(ms)], input="".join(l + "\n" for l in lines),
                         capture_output=True, text=True).stdout.split("\n")
    res = []
    for l in lines:
        r = out.pop(0).split() if out else []
        if len(r) < 2:
            res.append("error")
            continue
        v = int(r[1])
        ev = "+M" if v >= WIN_MIN else "-M" if v <= -WIN_MIN else str(v)
        res.append("%s %s" % (ev, r[0]))
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("positions")
    ap.add_argument("--rule", default="renju")
    ap.add_argument("--ms", type=int, default=1000)
    ap.add_argument("-j", type=int, default=4)
    ap.add_argument("--chunk", type=int, default=50)
    a = ap.parse_args()
    pos = [l.strip() for l in open(a.positions) if l.strip()]
    chunks = [pos[i:i + a.chunk] for i in range(0, len(pos), a.chunk)]
    with ThreadPoolExecutor(a.j) as ex:
        for res in ex.map(lambda c: run_chunk(c, a.rule, a.ms), chunks):
            for r in res:
                print(r, flush=True)


if __name__ == "__main__":
    main()
