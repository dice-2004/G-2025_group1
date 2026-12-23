R=/mnt/project-files/novel-search/runs; L=/home/user/work/runs
export J=2 O=nb44h
(while sleep 120; do for n in ph_e18 ph_l18 ph_e32 ph_l32 ph_full ph_lim; do [ -d $L/$n ] && { mkdir -p $R/$n; cp $L/$n/games.jsonl $R/$n/games.jsonl.tmp 2>/dev/null && mv $R/$n/games.jsonl.tmp $R/$n/games.jsonl; }; done; done) & SY=$!
run2() { bash $R/q_wo.sh $1 g2-xq "" $2 3000 & P1=$!; bash $R/q_wo.sh $3 g2-xq "" $4 3000 & P2=$!; wait $P1 $P2; }
run2 ph_e18 nnsw-early18 ph_l18 nnsw-late18
run2 ph_e32 nnsw-early32 ph_l32 nnsw-late32
run2 ph_full nnsw-full ph_lim nnsw-limit
kill $SY
