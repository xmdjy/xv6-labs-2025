#include "kernel/types.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  const char *arg;
  int ticks = 0;

  if(argc != 2 || argv[1][0] == '\0'){
    fprintf(2, "Usage: sleep ticks\n");
    exit(1);
  }

  for(arg = argv[1]; *arg; arg++){
    if(*arg < '0' || *arg > '9' || ticks > (2147483647 - (*arg - '0')) / 10){
      fprintf(2, "sleep: invalid tick count\n");
      exit(1);
    }
    ticks = ticks * 10 + (*arg - '0');
  }

  exit(pause(ticks) < 0);
}
