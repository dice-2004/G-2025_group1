IFS=$'\t' read tag pos
r=$(echo "$pos" | G2_NODES=1000000 /home/user/work/wt_e4/engine/build/g2-test timed renju 20000 2>/dev/null | awk '$NF=="search"{print $1}')
c=$(echo "$pos" | /home/user/work/wt_e4/engine/build/g2-test candfeat renju | tr ' ' '\n' | grep "^$r:")
echo -e "$tag\t$r\t$c"
