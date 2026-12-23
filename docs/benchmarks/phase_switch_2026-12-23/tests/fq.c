#include <stdio.h>
#include <string.h>
#include "board.h"
#include "pattern.h"
#include "types.h"
int main(void){
  static Board b; Rule rule = rule_from_gomocup(4); pattern_init(&rule);
  char line[8192];
  while(fgets(line,sizeof line,stdin)){
    board_init(&b,15,&rule); char*s=line; int x,y,k;
    while(sscanf(s," %d,%d%n",&x,&y,&k)==2){board_move(&b,to_pos(x,y)); s+=k;}
    int q1=0,q2=0;
    for(int q=0;q<NCELL;q++){ if(b.cell[q]!=EMPTY) continue;
      if(board_is_forbidden(&b,q)){ q1++; if(b.pat4[BLACK][q]>=P4_FLEX3) q2++; } }
    printf("%d %d\n",q1,q2);
  }
}
