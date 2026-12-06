// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

// Reserve aligned RAM for superpages. Under pressure, a reserved
// region can supply regular pages and coalesce when all are returned.
#define NSUPER 16
#define SUPERBASE (PHYSTOP - NSUPER * SUPERPGSIZE)
#define PAGES_PER_SUPER (SUPERPGSIZE / PGSIZE)

struct superblock {
  int whole;
  int available;
  char used[PAGES_PER_SUPER];
};

struct {
  struct spinlock lock;
  struct run *freelist;
  struct superblock blocks[NSUPER];
} kmem;

void
kinit()
{
  initlock(&kmem.lock, "kmem");
  freerange(end, (void*)SUPERBASE);
  for(int i = 0; i < NSUPER; i++)
    kmem.blocks[i].available = PAGES_PER_SUPER;
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by pa,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  acquire(&kmem.lock);
  if((uint64)pa >= SUPERBASE){
    uint64 offset = (uint64)pa - SUPERBASE;
    struct superblock *block = &kmem.blocks[offset / SUPERPGSIZE];
    int page = (offset % SUPERPGSIZE) / PGSIZE;
    if(block->whole || !block->used[page])
      panic("kfree: superblock");
    block->used[page] = 0;
    block->available++;
    release(&kmem.lock);
    return;
  }

  r = (struct run*)pa;
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// Allocate a small page from the reserve with kmem.lock held.
static struct run *
superallocsmall(void)
{
  int chosen = -1;

  for(int i = 0; i < NSUPER; i++){
    int available = kmem.blocks[i].available;
    if(available > 0 &&
       (chosen < 0 || available < kmem.blocks[chosen].available))
      chosen = i;
  }
  if(chosen < 0)
    return 0;

  struct superblock *block = &kmem.blocks[chosen];
  for(int i = 0; i < PAGES_PER_SUPER; i++){
    if(!block->used[i]){
      block->used[i] = 1;
      block->available--;
      return (struct run*)(SUPERBASE + chosen * SUPERPGSIZE + i * PGSIZE);
    }
  }
  panic("superallocsmall");
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
    kmem.freelist = r->next;
  else
    r = superallocsmall();
  release(&kmem.lock);

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}

// Allocate an aligned 2 MiB region.
void *
superalloc(void)
{
  acquire(&kmem.lock);
  for(int i = 0; i < NSUPER; i++){
    struct superblock *block = &kmem.blocks[i];
    if(block->available == PAGES_PER_SUPER){
      block->whole = 1;
      block->available = 0;
      release(&kmem.lock);
      return (void *)(SUPERBASE + i * SUPERPGSIZE);
    }
  }
  release(&kmem.lock);
  return 0;
}

static struct superblock *
superblock(void *pa)
{
  uint64 addr = (uint64)pa;
  if(addr < SUPERBASE || addr >= PHYSTOP || addr % SUPERPGSIZE != 0)
    panic("superblock");
  return &kmem.blocks[(addr - SUPERBASE) / SUPERPGSIZE];
}

void
superfree(void *pa)
{
  struct superblock *block = superblock(pa);

  acquire(&kmem.lock);
  if(!block->whole)
    panic("superfree");
  block->whole = 0;
  block->available = PAGES_PER_SUPER;
  release(&kmem.lock);
}

// Convert an allocated superpage to individually freeable pages.
void
supersplit(void *pa)
{
  struct superblock *block = superblock(pa);

  acquire(&kmem.lock);
  if(!block->whole)
    panic("supersplit");
  memset(block->used, 1, sizeof(block->used));
  block->whole = 0;
  release(&kmem.lock);
}
