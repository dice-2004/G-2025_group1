# c2ab + RP (c2r) 対 今の既定 G2、1 手 3 秒、同じ実行ファイル。リポジトリの直下で: J=4 bash run.sh 名前 開局(nb_all|nb_a|nb_b)   --resume で続きから
S=/mnt/project-files/novel-search; mkdir -p $HOME/ord; X=$HOME/ord/pbrain-g2-rp2; [ -e $X ] || cp $S/invorder/pbrain-g2-rp2 $X; chmod +x $X
C=+p_cs_hb_a=0+p_cs_hb_q=16+p_cs_ohist=30+p_cs_ocm=15+p_cs_r_hist=4096+p_cs_lmr_a=50+p_cs_lmr_b=90+p_cs_r_weak=0+p_cs_fut_a=200+p_cs_fut_b=200+p_cs_rh=1+p_cs_rp=64
D=$HOME/ord/$1
( while sleep 600; do mkdir -p $S/core/r3s/$1; cp $D/*.json* $S/core/r3s/$1/ 2>/dev/null; done ) & W=$!
python3 bench/match.py "cmd:$X+p_cs=1$C@own3s" "cmd:$X@g2def" --rule renju --tc 3000 --openings $S/core/r3s/$2.txt -j ${J:-3} --out $D --quiet --resume
kill $W; mkdir -p $S/core/r3s/$1; cp $D/*.json* $S/core/r3s/$1/
