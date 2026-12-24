#!/bin/bash
W=/home/user/eqd3; S=/mnt/project-files/novel-search/eqdepth; cd $W
export G2BIN=$W/g2-test-cur RAPFI=$W/pbrain-rapfi-abl-7bd636ae RAPFI_CWD=$W/rcwd
while read n p; do
  python3 eqd.py run $W/r3_$n.jsonl $S/pos_use.tsv "g2:$p" 0 --nodes 1000000 -P 4 > /dev/null
done <<'L'
B rs_rcm=0,rs_rfu=0,rs_rl=1,rs_mcpf=1,rs_mcx=1,rs_mep=0,rs_mepw=0,rs_ord=2048
rl rs_rl=1
ov4 rs_ovs=4
evbl2 ev_bl=2
oh128 rs_ord=128
evbl1 ev_bl=1
ov8 rs_ovs=8
B0 rs_rl=1,rs_mcpf=1,rs_mcx=1,rs_mep=0,rs_mepw=0
tr1 rs_tr=1,rs_lmr=120
ov64 rs_ovs=64
ov32 rs_ovs=32
tr2 rs_tr=2,rs_lmr=125
rlm rs_rl=1,rs_rlm=1
def26 def_scale=26
ctl rs_ovs=16
hnoff rs_wm=0
iboff rs_xd=0
mhoff rs_mep=0,rs_mepw=0
tact1 rs_tact=1
L
touch $W/runs.done
