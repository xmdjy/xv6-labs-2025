#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fs.h"
#include "kernel/fcntl.h"
#include "kernel/param.h"
#include "user/user.h"

struct path {
  struct path *next;
  char name[];
};

static struct path *
newpath(const char *name)
{
  struct path *entry = malloc(sizeof(*entry) + strlen(name) + 1);

  if(entry == 0){
    fprintf(2, "find: out of memory\n");
    exit(1);
  }
  strcpy(entry->name, name);
  return entry;
}

// Read a directory completely so a deep tree only needs one open directory.
static int
children(int fd, const char *parent, struct path **pending)
{
  char name[MAXPATH];
  struct dirent de;
  struct path *first = 0, **tail = &first;
  int prefix = strlen(parent);
  int failed = 0, n;

  memmove(name, parent, prefix);
  if(prefix && name[prefix - 1] != '/' && prefix < sizeof(name))
    name[prefix++] = '/';

  while((n = read(fd, &de, sizeof(de))) == sizeof(de)){
    char component[DIRSIZ + 1];
    if(de.inum == 0)
      continue;
    memmove(component, de.name, DIRSIZ);
    component[DIRSIZ] = '\0';
    if(strcmp(component, ".") == 0 || strcmp(component, "..") == 0)
      continue;
    if(prefix + strlen(component) >= sizeof(name)){
      fprintf(2, "find: path too long: %s/%s\n", parent, component);
      failed = 1;
      continue;
    }
    strcpy(name + prefix, component);
    *tail = newpath(name);
    tail = &(*tail)->next;
  }

  *tail = *pending;
  *pending = first;
  if(n != 0){
    fprintf(2, "find: cannot read %s\n", parent);
    failed = 1;
  }
  return failed;
}

int
main(int argc, char *argv[])
{
  struct path *pending;
  int failed = 0;

  if(argc != 3){
    fprintf(2, "Usage: find path name\n");
    exit(1);
  }
  if(strlen(argv[1]) >= MAXPATH){
    fprintf(2, "find: path too long: %s\n", argv[1]);
    exit(1);
  }

  pending = newpath(argv[1]);
  pending->next = 0;
  while(pending){
    struct path *entry = pending;
    struct stat st;
    int fd = open(entry->name, O_RDONLY);

    pending = entry->next;
    if(fd < 0 || fstat(fd, &st) < 0){
      fprintf(2, "find: cannot inspect %s\n", entry->name);
      failed = 1;
    } else if(st.type == T_DIR){
      failed |= children(fd, entry->name, &pending);
    } else if(st.type == T_FILE){
      char *base = entry->name;
      for(char *p = entry->name; *p; p++){
        if(*p == '/')
          base = p + 1;
      }
      if(strcmp(base, argv[2]) == 0)
        printf("%s\n", entry->name);
    }
    if(fd >= 0)
      close(fd);
    free(entry);
  }
  exit(failed);
}
