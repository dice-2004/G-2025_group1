#!/usr/bin/env python3
"""G2 の「アルゴリズム特化を守る」決まりのうち、機械で確かめられるものを調べる (engine/ci/README.md)。

  python3 engine/ci/check_rules.py            # 先に make -C engine all
  python3 engine/ci/check_rules.py --update   # data_tables.txt を今のソースに合わせて書き直す

1 files   engine/ にバイナリのファイル (重みなど) がない。engine/src は .c .h .inc だけ
2 imports 既定の pbrain-g2 が、ファイル・通信・外部プログラムを開く関数を呼ばない (使ってよい関数だけの一覧と照合)
3 tables  ソースに埋め込まれた表が data_tables.txt と同じ (大きな重みの表が気づかれずに増えない)
4 book    開局ブックは 5 石までの局面だけ (黒白とも 6 手目まで)。book_data.c は book_<rule>.txt から作ったものと同じ
5 learned 既定で無効と決めた学習済みの表を、既定の探索が使っていない (値を崩しても木が変わらない)
"""

import argparse
import contextlib
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ENGINE = os.path.dirname(HERE)
SRC = os.path.join(ENGINE, "src")
TABLES = os.path.join(HERE, "data_tables.txt")
POSITIONS = os.path.join(ENGINE, "tests", "speed_positions.txt")
STD = ["-std=c11", "-D_POSIX_C_SOURCE=200809L", "-pthread", "-w"]

BOOK_MAX_STONES = 5     # 5 石の局面で引く手 = 6 手目
TABLE_MIN_BYTES = 64    # これより小さい表は見ない

# 既定の pbrain-g2 が呼んでよい libc の関数。ファイル・通信・外部プログラムを開くものは足さない
ALLOWED_IMPORTS = set("""
abort atoi atol calloc free malloc posix_memalign realloc madvise
memchr memcmp memcpy memmove memset strcasecmp strchr strcmp strcspn strlen strncasecmp strncmp strstr strtok strtok_r strtol
fflush fgets fprintf fputc fputs fwrite printf putchar puts setvbuf snprintf sscanf stderr stdin stdout
clock_gettime time getenv rand srand qsort exit
pthread_create pthread_join pthread_once
pthread_mutex_init pthread_mutex_lock pthread_mutex_unlock pthread_cond_wait pthread_cond_signal pthread_cond_broadcast
libc_start_main cxa_finalize stack_chk_fail gmon_start ITM_deregisterTMCloneTable ITM_registerTMCloneTable
""".split())
ALLOWED_LIBS = {"libc.so.6", "libpthread.so.0"}

# 既定で無効と決めた学習済みの表: (名前, ファイル, 表の定義を見つける正規表現, 有効にする設定, 有効にして比べる深さ)
# 手の並べ方などの表は前の芯 (cs=0) の部品なので、有効にして比べるときは cs=0 にする
LEARNED_OFF = [
    ("手の並べ方の重み (policy_data.c)", "policy_data.c", r"g_policy_\w+(?:\[\d+\])+ = (\{.*?\});", "cs=0,policy=1", 8),
    ("空点の値の補正 (eval_table.c)", "eval_table.c", r"\{\d+, \d+, (-?\d+)\}", "table=1", 8),
    ("脅威の速さの比べ (eval.c race)", "eval.c", r"\.race_(?:own|opp) = (\{.*?\})", "cs=0,race=1", 8),
    ("静かな手の並べ方 (search.c QFIT)", "search.c", r"QFIT_(?:ME|OP)\[P4_COUNT\] = (\{.*?\});", "cs=0,rs=0,qfit=64", 5),
]


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, check=True, **kw).stdout


def check_files():
    bad = []
    names = run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard", "."], cwd=ENGINE).split("\0")
    for name in filter(None, names):
        path = os.path.join(ENGINE, name)
        if not os.path.isfile(path):
            continue
        with open(path, "rb") as f:
            if b"\0" in f.read():
                bad.append("engine/%s: バイナリのファイル" % name)
        if name.startswith("src/") and not name.endswith((".c", ".h", ".inc")):
            bad.append("engine/%s: engine/src に置けるのは .c .h .inc だけ" % name)
        if name.startswith("src/") and name.endswith((".c", ".h", ".inc")):
            text = open(path, encoding="utf-8").read()
            for m in re.finditer(r"#\s*embed\b|\.incbin\b|\b(?:__)?asm(?:__)?\b", text):
                bad.append("engine/%s: %s は使えない (ファイルの埋め込みを検査できないため)" % (name, m.group(0)))
    return bad


def check_imports(exe):
    bad = []
    for line in run(["nm", "-D", "--undefined-only", exe]).splitlines():
        sym = line.split()[-1].split("@")[0]
        name = re.sub(r"^_+(isoc\d+_)?|_chk$|_+$", "", sym)
        if name not in ALLOWED_IMPORTS:
            bad.append("pbrain-g2 が %s を呼んでいる。ファイル・通信・外部プログラムを開くものなら取り除く。"
                       "無害なら engine/ci/check_rules.py の ALLOWED_IMPORTS に足す" % sym)
    for lib in re.findall(r"\(NEEDED\).*\[(.*)\]", run(["readelf", "-d", exe])):
        if lib not in ALLOWED_LIBS:
            bad.append("pbrain-g2 が外部のライブラリ %s を使っている" % lib)
    return bad


def list_tables(tmp):
    """最適化なしで作った .o にある、初期値つきの表の (ファイル, 名前) -> バイト数"""
    jobs = []
    for name in sorted(os.listdir(SRC)):
        if name.endswith(".c"):
            obj = os.path.join(tmp, name[:-2] + ".o")
            jobs.append((name, obj, subprocess.Popen(["gcc", "-O0", *STD, "-c", os.path.join(SRC, name), "-o", obj])))
    out = {}
    for name, obj, p in jobs:
        if p.wait():
            sys.exit("コンパイルできない: %s" % name)
        for line in run(["nm", "-S", "--defined-only", obj]).splitlines():
            f = line.split()
            if len(f) != 4 or f[2] not in "rRdD" or int(f[1], 16) < TABLE_MIN_BYTES:
                continue
            key = (name, re.sub(r"\.\d+$", "", f[3]))   # 関数の中の static には番号が付く
            out[key] = out.get(key, 0) + int(f[1], 16)
    return out


def read_tables():
    out, notes = {}, {}
    if os.path.exists(TABLES):
        for line in open(TABLES, encoding="utf-8"):
            if line.strip() and not line.startswith("#"):
                name, sym, size, note = line.rstrip("\n").split("\t")
                out[(name, sym)] = size
                notes[(name, sym)] = note
    return out, notes


def check_tables(tmp, update):
    now = list_tables(tmp)
    want, notes = read_tables()
    if update:
        with open(TABLES, "w", encoding="utf-8") as f:
            f.write("# engine/src に埋め込まれた、%d バイト以上の初期値つきの表 (check_rules.py --update が書く)\n" % TABLE_MIN_BYTES)
            f.write("# ファイル <tab> 名前 <tab> バイト数 (* = 変わってよい) <tab> 中身。中身は手で書く (手設計か、学習した値か)\n")
            for key in sorted(now):
                size = "*" if want.get(key) == "*" else now[key]
                f.write("%s\t%s\t%s\t%s\n" % (*key, size, notes.get(key, "?")))
        want, notes = read_tables()
    bad = []
    hint = "意図した変更なら make -C engine rules-update で一覧を直し、中身 (手設計か学習した値か) を書く"
    for key in sorted(set(now) | set(want)):
        name = "%s の %s" % key
        if key not in want:
            bad.append("一覧にない表: %s (%d バイト)。%s" % (name, now[key], hint))
        elif key not in now:
            bad.append("一覧にある表がない: %s。%s" % (name, hint))
        elif want[key] != "*" and int(want[key]) != now[key]:
            bad.append("表の大きさが違う: %s (%s → %d バイト)。%s" % (name, want[key], now[key], hint))
        if key in want and notes[key].strip() in ("", "?"):
            bad.append("中身の説明がない: %s (engine/ci/data_tables.txt)" % name)
    return bad


def check_book(tmp):
    sys.path.insert(0, os.path.join(ENGINE, "book"))
    import build_book
    bad = []
    for rule in ("renju", "freestyle"):
        _, stones = build_book.load(rule)
        if stones > BOOK_MAX_STONES:
            bad.append("book_%s.txt に %d 石の局面がある (%d 手目の手)。ブックは 6 手目まで" % (rule, stones, stones + 1))
    data = os.path.join(SRC, "book_data.c")
    build_book.OUT = os.path.join(tmp, "book_data.c")
    with contextlib.redirect_stdout(io.StringIO()):
        build_book.main()
    if open(data).read() != open(build_book.OUT).read():
        bad.append("book_data.c が book_<rule>.txt から作ったものと違う (python3 engine/book/build_book.py で作り直す)")
    return bad


def tree(exe, params="", depth=8):
    env = {k: v for k, v in os.environ.items() if not k.startswith("G2_")}
    if params:
        env["G2_PARAMS"] = params
    with open(POSITIONS) as f:
        r = subprocess.run([exe, "speed", "renju", str(depth)], stdin=f, capture_output=True, text=True, check=True, env=env)
    if "unknown param" in r.stderr:
        sys.exit("設定 %s がない。check_rules.py の LEARNED_OFF を直す" % params)
    return re.findall(r"move (\S+) score +(\S+) depth \d+ nodes +(\d+)", r.stdout)


def check_learned(tmp, exe):
    """学習済みの表の値を崩した版を作り、既定の木が変わらないことを見る。設定で有効にすると変わることも見る (検査が効いている証拠)"""
    work = os.path.join(tmp, "engine")
    shutil.copytree(SRC, os.path.join(work, "src"))
    os.makedirs(os.path.join(work, "tests"))
    shutil.copy(os.path.join(ENGINE, "tests", "g2_test.c"), os.path.join(work, "tests"))
    bad = []
    for title, name, pat, *_ in LEARNED_OFF:
        path = os.path.join(work, "src", name)
        text = open(path, encoding="utf-8").read()

        def spoil(m):
            i = [0]

            def num(v):
                i[0] += 1
                return str(int(v.group(0)) + 60 * (1 + i[0] % 5))
            a, b = m.start(1) - m.start(0), m.end(1) - m.start(0)
            return m.group(0)[:a] + re.sub(r"-?\d+", num, m.group(1)) + m.group(0)[b:]
        text, n = re.subn(pat, spoil, text, flags=re.S)
        if not n:
            bad.append("%s が見つからない。check_rules.py の LEARNED_OFF を直す" % title)
        open(path, "w", encoding="utf-8").write(text)
    if bad:
        return bad
    spoiled = os.path.join(tmp, "g2-test-spoiled")
    srcs = [os.path.join(work, "src", f) for f in sorted(os.listdir(SRC))
            if f.endswith(".c") and f not in ("gomocup.c", "class_entry.c")]
    subprocess.run(["gcc", "-O1", *STD, *srcs, os.path.join(work, "tests", "g2_test.c"), "-o", spoiled], check=True)
    base = tree(exe)
    if len(base) != sum(1 for line in open(POSITIONS) if line.strip()):
        return ["g2-test speed の出力を読めない"]
    # 前の芯 (cs=0) は既定では動かないが、コードには残るので、そちらが使っていないことも見る
    if tree(spoiled) != base or tree(spoiled, "cs=0") != tree(exe, "cs=0"):
        bad.append("既定の探索が、既定で無効と決めた学習済みの表 (%s) のどれかを使っている。既定で有効にする前にコーディネーターに伝え、"
                   "認められたら check_rules.py の LEARNED_OFF から外す" % "、".join(t for t, *_ in LEARNED_OFF))
    for title, _, _, params, depth in LEARNED_OFF:
        if tree(exe, params, depth) == tree(spoiled, params, depth):
            bad.append("検査が効いていない: %s を %s で有効にしても、値を崩した影響が出ない。LEARNED_OFF を直す" % (title, params))
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default=os.path.join(ENGINE, "build"))
    ap.add_argument("--update", action="store_true")
    args = ap.parse_args()
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        for title, fn in (
            ("files", check_files),
            ("imports", lambda: check_imports(os.path.join(args.build, "pbrain-g2"))),
            ("tables", lambda: check_tables(tmp, args.update)),
            ("book", lambda: check_book(tmp)),
            ("learned", lambda: check_learned(tmp, os.path.join(args.build, "g2-test"))),
        ):
            bad = fn()
            failed += len(bad)
            print("%-8s %s" % (title, "NG" if bad else "ok"))
            for b in bad:
                print("  - " + b)
    if failed:
        sys.exit("決まりの検査: %d 件" % failed)
    print("決まりの検査 OK")


if __name__ == "__main__":
    main()
