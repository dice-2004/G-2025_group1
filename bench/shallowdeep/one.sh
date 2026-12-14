#!/bin/bash
# usage: one.sh N idx  (reads line idx of pos.txt, prints "idx result")
l=$(sed -n "${2}p" /home/user/work/sd/pos.txt)
r=$(echo "$l" | G2_NODES=$1 /home/user/work/bin/g2t-sd timed renju ${MS:-5000} 1 2>/dev/null)
echo "$2 $r"
