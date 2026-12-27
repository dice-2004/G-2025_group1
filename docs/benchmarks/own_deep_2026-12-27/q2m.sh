# q2m.sh OUTDIR OPENINGS NAME PARAMS [SUFFIX] : own2 (+PARAMS) 対 今の既定、両方 250 万ノード、88 局。--resume で続きから。リポジトリの根で動かす
S=/mnt/project-files/novel-search; B=$1/pbrain-g2-own2; mkdir -p $1; [ -x $B ] || { cp $S/core/pbrain-g2-own2 $B; chmod +x $B; }
F=$S/sameeval2/$2.txt; D=$1/v_$3_$2_2500000; O=v_$3_$2_2500000$5
C="max_node=2500000+p_vct_pct=2+p_ts_pct=2"
python3 bench/match.py "cmd:$B+$C+p_cs=1$4@own" "cmd:$B+$C@g2def" --rule renju --tc 30000 --openings $F --opening-moves 3 -j ${J:-4} --out $D --quiet --resume >> $D.log 2>&1
mkdir -p $S/core/var/$O && cp $D/config.json $D/games.jsonl $S/core/var/$O/
