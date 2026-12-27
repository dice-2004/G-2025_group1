# c2r と今の既定を、それぞれ rapfi-n1m と 1 手 TC ミリ秒で同時に打つ (同じ実行ファイル)。リポジトリの直下で: J=2 TC=3000 bash n1m.sh 名前 開局(nb_all|nb_a|nb_b)。結果は 名前_c2r と 名前_ctl。J は片方の並列数
S=/mnt/project-files/novel-search; mkdir -p $HOME/ord; X=$HOME/ord/pbrain-g2-rp2; [ -e $X ] || cp $S/invorder/pbrain-g2-rp2 $X; chmod +x $X
C=+p_cs=1+p_cs_hb_a=0+p_cs_hb_q=16+p_cs_ohist=30+p_cs_ocm=15+p_cs_r_hist=4096+p_cs_lmr_a=50+p_cs_lmr_b=90+p_cs_r_weak=0+p_cs_fut_a=200+p_cs_fut_b=200+p_cs_rh=1+p_cs_rp=64
cpy() { for a in c2r ctl; do mkdir -p $S/core/r3s/$1_$a; cp $HOME/ord/$1_$a/*.json* $S/core/r3s/$1_$a/ 2>/dev/null; done; }
( while sleep 600; do cpy $1; done ) & W=$!
one() { python3 bench/match.py "cmd:$X$3@$2" rapfi-n1m --rule renju --tc ${TC:-3000} --openings $S/core/r3s/$4.txt -j ${J:-2} --out $HOME/ord/$1_$2 --quiet --resume; }
one $1 c2r "$C" $2 & A=$!; one $1 ctl "" $2 & B=$!; wait $A $B
kill $W; cpy $1
