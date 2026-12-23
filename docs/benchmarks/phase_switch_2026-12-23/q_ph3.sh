R=/mnt/project-files/novel-search/runs; L=/home/user/work/runs
while [ ! -f $R/ph_lim.done ]; do sleep 20; done
(while sleep 120; do n=ph_full2; [ -d $L/$n ] && { mkdir -p $R/$n; cp $L/$n/games.jsonl $R/$n/games.jsonl.tmp 2>/dev/null && mv $R/$n/games.jsonl.tmp $R/$n/games.jsonl; }; done) & SY=$!
J=2 O=nb22h2 bash $R/q_wo.sh ph_full2 g2-xq "" nnsw-full 3000
kill $SY
