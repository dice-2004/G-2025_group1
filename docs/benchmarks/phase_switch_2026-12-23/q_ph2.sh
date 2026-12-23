R=/mnt/project-files/novel-search/runs; L=/home/user/work/runs
(while sleep 120; do for n in ph_e32 ph_l32 ph_full ph_lim; do [ -d $L/$n ] && { mkdir -p $R/$n; cp $L/$n/games.jsonl $R/$n/games.jsonl.tmp 2>/dev/null && mv $R/$n/games.jsonl.tmp $R/$n/games.jsonl; }; done; done) & SY=$!
( while [ ! -f $R/ph_l32.done ]; do sleep 20; done; J=2 O=nb44h bash $R/q_wo.sh ph_lim g2-xq "" nnsw-limit 3000 ) & P1=$!
( while [ ! -f $R/ph_e32.done ]; do sleep 20; done; J=2 O=nb22h bash $R/q_wo.sh ph_full g2-xq "" nnsw-full 3000 ) & P2=$!
wait $P1 $P2; kill $SY
