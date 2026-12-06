// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

static struct {
  struct spinlock lock;
  struct run *freelist;
  uint count;
} kmem[NCPU];

#define STEAL_BATCH 64
#define STEAL_RESERVE 32

// The caller protects the list, or is initializing it before other CPUs start.
static void
put_page(int cpu, struct run *r)
{
  r->next = kmem[cpu].freelist;
  kmem[cpu].freelist = r;
  uint count = __atomic_load_n(&kmem[cpu].count, __ATOMIC_RELAXED);
  __atomic_store_n(&kmem[cpu].count, count + 1, __ATOMIC_RELAXED);
}

void
kinit()
{
  for(int i = 0; i < NCPU; i++)
    initlock(&kmem[i].lock, "kmem");

  // Seed each list to avoid a burst of stealing on the first allocation.
  int boot = cpuid();
  uint initial = 0;
  for(char *p = (char *)PGROUNDUP((uint64)end);
      p + PGSIZE <= (char *)PHYSTOP; p += PGSIZE){
    int cpu = boot;
    if(initial < NCPU * STEAL_BATCH)
      cpu = initial++ % NCPU;
    memset(p, 1, PGSIZE);
    put_page(cpu, (struct run *)p);
  }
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

  r = (struct run*)pa;

  push_off();
  int cpu = cpuid();
  acquire(&kmem[cpu].lock);
  put_page(cpu, r);
  release(&kmem[cpu].lock);
  pop_off();
}

// Refill from the largest available list first, so a large allocation
// can make progress without repeatedly draining CPUs with just a few pages.
static struct run *
steal(int cpu)
{
  uint skipped = 1U << cpu;
  for(int attempt = 1; attempt < NCPU; attempt++){
    int donor = -1;
    uint most = 0;
    for(int i = 0; i < NCPU; i++){
      uint available = __atomic_load_n(&kmem[i].count, __ATOMIC_RELAXED);
      if(!(skipped & (1U << i)) && available > most){
        donor = i;
        most = available;
      }
    }
    if(donor == -1)
      break;

    acquire(&kmem[donor].lock);
    uint count = __atomic_load_n(&kmem[donor].count, __ATOMIC_RELAXED);
    struct run *page = kmem[donor].freelist;
    if(page == 0){
      release(&kmem[donor].lock);
      skipped |= 1U << donor;
      continue;
    }

    // When there are many free pages, split off the tail after a
    // short prefix. This keeps the lock hold time bounded even when
    // a large allocation needs thousands of pages.
    uint batch;
    if(count > 2 * STEAL_BATCH){
      struct run **split = &kmem[donor].freelist;
      for(uint i = 0; i < STEAL_BATCH; i++)
        split = &(*split)->next;
      page = *split;
      *split = 0;
      batch = count - STEAL_BATCH;
    } else {
      batch = count > STEAL_RESERVE ? count - STEAL_RESERVE : 1;
      struct run **split = &kmem[donor].freelist;
      for(uint i = 0; i < batch; i++)
        split = &(*split)->next;
      kmem[donor].freelist = *split;
      *split = 0;
    }
    __atomic_store_n(&kmem[donor].count, count - batch, __ATOMIC_RELAXED);
    release(&kmem[donor].lock);

    // Interrupts are off, so no other process can free onto this CPU's
    // empty list while the detached pages are in transit.
    if(batch > 1){
      acquire(&kmem[cpu].lock);
      kmem[cpu].freelist = page->next;
      __atomic_store_n(&kmem[cpu].count, batch - 1, __ATOMIC_RELAXED);
      release(&kmem[cpu].lock);
    }
    return page;
  }
  return 0;
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  push_off();
  int cpu = cpuid();
  acquire(&kmem[cpu].lock);
  r = kmem[cpu].freelist;
  if(r){
    kmem[cpu].freelist = r->next;
    uint count = __atomic_load_n(&kmem[cpu].count, __ATOMIC_RELAXED);
    __atomic_store_n(&kmem[cpu].count, count - 1, __ATOMIC_RELAXED);
  }
  release(&kmem[cpu].lock);
  if(r == 0)
    r = steal(cpu);
  pop_off();

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}
