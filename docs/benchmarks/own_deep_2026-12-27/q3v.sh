#!/bin/bash
# q3v.sh <リポジトリ> <出力先> <名前> <PARAMS> <回の名前> : own2 (+PARAMS) 対 今の既定 G2、3 秒、同じ実行ファイル。J=並列数。--resume で続きから
S=/mnt/project-files/novel-search; mkdir -p $HOME/core; cp -n $S/core/pbrain-g2-own2 $HOME/core/; chmod +x $HOME/core/pbrain-g2-own2; cd $1; B=$HOME/core/pbrain-g2-own2
python3 bench/match.py "cmd:$B+p_cs=1$4@own3s" "cmd:$B@g2def" --rule renju --tc 3000 --openings $S/runs/nb44x2.txt -j ${J:-3} --out $2/r_$3_g2_$5 --quiet --resume
