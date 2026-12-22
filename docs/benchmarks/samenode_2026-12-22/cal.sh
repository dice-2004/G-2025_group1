#!/bin/bash
cd /home/user/diag/t13
for spec in "mcs70:rs_mcs=70" "mh:rs_mepw=0,rs_mepc=1" "me:rs_rl=1,rs_mcpf=1,rs_mcx=1"; do
  n=${spec%%:*}; p=${spec#*:}
  [ -s sep_g2$n.txt ] || python3 sep.py g2 1000000 $p > sep_g2$n.txt
  python3 sepan.py g2$n > /dev/null 2>&1
done
echo done > cal.done
