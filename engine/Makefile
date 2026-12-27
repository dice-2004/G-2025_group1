# G2 エンジン (新エンジン) のビルド
#   make            -> build/pbrain-g2 (Gomocup エンジン), build/g2-test (テストツール)
#   make test       -> 差分更新の自己検証と、Python レフェリーとの禁じ手判定照合、開局ブックの表引き照合
CC ?= gcc
CFLAGS ?= -O3 -flto -std=c11 -Wall -Wextra -D_POSIX_C_SOURCE=200809L -pthread
BUILD = build

CORE = $(filter-out src/gomocup.c src/class_entry.c,$(wildcard src/*.c))
HDRS = $(wildcard src/*.h src/*.inc)

all: $(BUILD)/pbrain-g2 $(BUILD)/g2-test $(BUILD)/g2-tss $(BUILD)/g2-book

$(BUILD)/pbrain-g2: $(CORE) src/gomocup.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE) src/gomocup.c -o $@

# 木の形の集計つき (測定用。環境変数 G2_TSTAT = 書き出すファイル)。既定のビルドには入らない
$(BUILD)/pbrain-g2-tstat: $(CORE) src/gomocup.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DG2_TSTAT $(CORE) src/gomocup.c -o $@

tstat: $(BUILD)/pbrain-g2-tstat

# 根の手ごとの読みを標準エラーに出す (測定用。bench/root_order.py)。既定のビルドには入らない
$(BUILD)/g2-test-rdump: $(CORE) tests/g2_test.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DG2_RDUMP $(CORE) tests/g2_test.c -o $@

rdump: $(BUILD)/g2-test-rdump

# 読み筋の追跡 (G2_TRPATH="x,y ..." の筋に沿った節点で、筋の手の順位・削り・刈りを標準エラーに出す。15.43)
$(BUILD)/g2-test-trace: $(CORE) tests/g2_test.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DG2_TRACE $(CORE) tests/g2_test.c -o $@

trace: $(BUILD)/g2-test-trace

$(BUILD)/g2-test: $(CORE) tests/g2_test.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE) tests/g2_test.c -o $@

$(BUILD)/g2-tss: $(CORE) tests/tss_test.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE) tests/tss_test.c -o $@

$(BUILD)/g2-book: $(CORE) tests/book_test.c $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE) tests/book_test.c -o $@

test: all
	$(BUILD)/g2-test selftest 4
	$(BUILD)/g2-test selftest 0
	$(BUILD)/g2-test selftest 1
	python3 tests/compare_forbidden.py --positions 300
	$(BUILD)/g2-tss puzzles tests/puzzles/tactics.txt
	python3 book/check_book.py

# PR の自動検査 (.github/workflows/ci.yml) と同じもの。説明は ci/README.md
check: test tree-check rules-check

# 既定の探索の木 (手・点・深さ・ノード数) が ci/expected_tree.txt と同じか
TREE_ENV = env -u G2_PARAMS -u G2_NODES -u G2_KEEPGAME
tree-check: $(BUILD)/g2-test
	@$(TREE_ENV) bash ../bench/speed/verify.sh $(BUILD)/g2-test $(BUILD)/tree.txt
	@if diff ci/expected_tree.txt $(BUILD)/tree.txt > $(BUILD)/tree.diff; then \
		echo "既定の探索の木は同じ"; grep '^total' $(BUILD)/tree.txt; \
	else \
		head -40 $(BUILD)/tree.diff; \
		echo "既定の探索の木が変わった (< 期待値、> 今)。意図しない変更なら直す。意図した変更なら make -C engine tree-update で期待値を更新し、同じ PR に入れる"; \
		exit 1; \
	fi

tree-update: $(BUILD)/g2-test
	$(TREE_ENV) bash ../bench/speed/verify.sh $(BUILD)/g2-test ci/expected_tree.txt
	@grep '^total' ci/expected_tree.txt

# アルゴリズム特化の決まりのうち、機械で確かめられるもの
rules-check: $(BUILD)/pbrain-g2 $(BUILD)/g2-test
	python3 ci/check_rules.py --build $(BUILD)

rules-update: $(BUILD)/pbrain-g2 $(BUILD)/g2-test
	python3 ci/check_rules.py --build $(BUILD) --update

clean:
	rm -rf $(BUILD)

.PHONY: trace all test clean tstat check tree-check tree-update rules-check rules-update
