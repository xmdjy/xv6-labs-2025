#include "kernel/types.h"
#include "user/user.h"
#include "kernel/fcntl.h"

static int memdump(const char *fmt, const void *data, int len, int pointers);

int
main(int argc, char *argv[])
{
  if(argc == 1){
    printf("Example 1:\n");
    int a[2] = { 61810, 2025 };
    memdump("ii", a, sizeof(a), 1);
    
    printf("Example 2:\n");
    memdump("S", "a string", sizeof("a string"), 1);
    
    printf("Example 3:\n");
    char *s = "another";
    memdump("s", &s, sizeof(s), 1);

    struct sss {
      char *ptr;
      int num1;
      short num2;
      char byte;
      char bytes[8];
    } example;
    
    example.ptr = "hello";
    example.num1 = 1819438967;
    example.num2 = 100;
    example.byte = 'z';
    strcpy(example.bytes, "xyzzy");
    
    printf("Example 4:\n");
    memdump("pihcS", &example, sizeof(example), 1);
    
    printf("Example 5:\n");
    memdump("sccccc", &example, sizeof(example), 1);
  } else if(argc == 2){
    // format in argv[1], up to 512 bytes of data from standard input.
    char data[512];
    int n = 0;
    memset(data, '\0', sizeof(data));
    while(n < sizeof(data)){
      int nn = read(0, data + n, sizeof(data) - n);
      if(nn <= 0)
        break;
      n += nn;
    }
    exit(memdump(argv[1], data, n, 0) < 0);
  } else {
    printf("Usage: memdump [format]\n");
    exit(1);
  }
  exit(0);
}

static void
printhex(uint64 value)
{
  const char digits[] = "0123456789ABCDEF";
  char output[17];
  int i = sizeof(output);

  output[--i] = '\0';
  do {
    output[--i] = digits[value & 15];
    value >>= 4;
  } while(value);
  printf("%s\n", output + i);
}

static int
memdump(const char *fmt, const void *data, int len, int pointers)
{
  const char *next = data;

  for(; *fmt; fmt++){
    int width;

    switch(*fmt){
    case 'i': width = 4; break;
    case 'h': width = 2; break;
    case 'c': width = 1; break;
    case 'p':
    case 's': width = 8; break;
    case 'S':
      for(int i = 0; i < len && next[i]; i++)
        write(1, next + i, 1);
      write(1, "\n", 1);
      return 0;
    default:
      fprintf(2, "memdump: unknown format '%c'\n", *fmt);
      return -1;
    }

    if(width > len){
      fprintf(2, "memdump: not enough data for '%c'\n", *fmt);
      return -1;
    }

    // The data can start at any byte boundary.
    if(*fmt == 'i'){
      int value;
      memmove(&value, next, sizeof(value));
      printf("%d\n", value);
    } else if(*fmt == 'h'){
      short value;
      memmove(&value, next, sizeof(value));
      printf("%d\n", (int)value);
    } else if(*fmt == 'c'){
      printf("%c\n", *next);
    } else if(*fmt == 'p'){
      uint64 value;
      memmove(&value, next, sizeof(value));
      printhex(value);
    } else {
      const char *value;
      if(!pointers){
        fprintf(2, "memdump: 's' requires an in-process string pointer\n");
        return -1;
      }
      memmove(&value, next, sizeof(value));
      printf("%s\n", value);
    }
    next += width;
    len -= width;
  }
  return 0;
}
