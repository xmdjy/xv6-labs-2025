#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static int
scan(int fd)
{
  char input[256];
  uint capacity = 64;
  char *digits = malloc(capacity);
  uint length = 0;
  int remainder = 0, number = 1;
  int n;

  if(digits == 0)
    return -1;

  do {
    n = read(fd, input, sizeof(input));
    for(int i = 0; i < n || (n == 0 && i == 0); i++){
      char c = n ? input[i] : ' ';

      if(c && strchr(" -\r\t\n./,", c)){
        if(number && length && (remainder % 5 == 0 || remainder % 6 == 0)){
          uint first = 0;
          while(first + 1 < length && digits[first] == '0')
            first++;
          write(1, digits + first, length - first);
          write(1, "\n", 1);
        }
        number = 1;
        length = 0;
        remainder = 0;
      } else if(c < '0' || c > '9'){
        number = 0;
      } else if(number){
        if(length == capacity){
          char *larger = malloc(2 * capacity);
          if(larger == 0){
            free(digits);
            return -1;
          }
          memmove(larger, digits, length);
          free(digits);
          digits = larger;
          capacity *= 2;
        }
        digits[length++] = c;
        remainder = (10 * remainder + c - '0') % 30;
      }
    }
  } while(n > 0);

  free(digits);
  return n;
}

int
main(int argc, char *argv[])
{
  int failed = 0;

  if(argc == 1){
    if(scan(0) < 0){
      fprintf(2, "sixfive: cannot scan standard input\n");
      exit(1);
    }
    exit(0);
  }

  for(int i = 1; i < argc; i++){
    int fd = open(argv[i], O_RDONLY);
    if(fd < 0){
      fprintf(2, "sixfive: cannot open %s\n", argv[i]);
      failed = 1;
      continue;
    }
    if(scan(fd) < 0){
      fprintf(2, "sixfive: cannot scan %s\n", argv[i]);
      failed = 1;
    }
    close(fd);
  }
  exit(failed);
}
