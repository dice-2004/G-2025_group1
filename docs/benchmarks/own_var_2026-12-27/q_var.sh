# 15.90 own の係数を 1 つずつ: 100 万ノード、相手 = 今の既定 (100 万ノード)、nnbal44+b44。NAME:PARAMS の並び
cd /home/user/G-2025_group1; S=/mnt/project-files/novel-search; R=/root/core/var; mkdir -p $R $S/core/var; B=/root/core/pbrain-g2-own1
C="max_node=1000000+p_vct_pct=2+p_ts_pct=2"
for O in ${OL:-nn}; do for a in "$@"; do N=${a%%:*}; P=${a#*:}
 F=$S/sameeval2/nnbal44.txt; [ $O = b44 ] && F=$S/sameeval2/b44.txt
 D=$R/v_${N}_$O; [ -f $D.done ] && continue
 python3 bench/match.py "cmd:$B+$C+p_cs=1$P@own" "cmd:$B+$C@g2def" --rule renju --tc 30000 --openings $F --opening-moves 3 -j 4 --out $D --quiet --resume >> $D.log 2>&1
 [ "$(grep -c . $D/games.jsonl)" -ge 88 ] && touch $D.done
 mkdir -p $S/core/var/v_${N}_$O && cp $D/config.json $D/games.jsonl $S/core/var/v_${N}_$O/
done; done
