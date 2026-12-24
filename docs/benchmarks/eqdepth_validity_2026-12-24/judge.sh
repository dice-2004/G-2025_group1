#!/bin/bash
W=/home/user/eqd3; S=/mnt/project-files/novel-search/eqdepth; cd $W
export G2BIN=$W/g2-test-8088e0a1 RAPFI=$W/pbrain-rapfi-abl-7bd636ae RAPFI_CWD=$W/rcwd RAPFI_RC=$W/pbrain-rapfi-rc-6676c70b
GS=$W/judge_all.jsonl; RC=$W/judge_rc_all.jsonl
BASE="$S/r_g2.jsonl $S/r_sw.jsonl $S/r_g2n.jsonl $S/r_swn.jsonl"
OPT="--decided-from $BASE -P 4 --use $S/pos_use.tsv"
while true; do
  DONE=0; [ -f $W/runs.done ] && DONE=1
  RUNS="$S/r_g2n.jsonl $(ls $W/r3_*.jsonl)"
  python3 eqd.py judge $GS $S/pos.tsv $RUNS $OPT --more $RC
  python3 eqd.py judge $RC $S/pos.tsv $RUNS $OPT --judges rc --more $GS
  [ $DONE = 1 ] && break
  sleep 30
done
touch $W/judge.done
