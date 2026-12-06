#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "stat.h"
#include "fcntl.h"
#include "defs.h"

static uint64
vmaend(struct vma *v)
{
  return v->start + PGROUNDUP(v->len);
}

// The heap can grow up to the lowest mapping.
uint64
mmaplimit(struct proc *p)
{
  uint64 limit = TRAPFRAME;
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file && v->start < limit)
      limit = v->start;
  }
  return limit;
}

// Reserve an unused range. No pages are allocated until the first access.
uint64
mmapfile(struct proc *p, struct file *f, uint64 len, int prot, int flags)
{
  if(len == 0 || len > TRAPFRAME || prot == 0 ||
     (prot & ~(PROT_READ | PROT_WRITE)) != 0 ||
     (flags != MAP_SHARED && flags != MAP_PRIVATE) ||
     f->type != FD_INODE || !f->readable ||
     (flags == MAP_SHARED && (prot & PROT_WRITE) && !f->writable))
    return -1;

  ilock(f->ip);
  int regular = (f->ip->type == T_FILE);
  iunlock(f->ip);
  if(!regular)
    return -1;

  struct vma *slot = 0;
  for(int i = 0; i < NVMA; i++){
    if(p->vmas[i].file == 0){
      slot = &p->vmas[i];
      break;
    }
  }
  if(slot == 0)
    return -1;

  uint64 span = PGROUNDUP(len);
  uint64 floor = PGROUNDUP(p->sz);
  uint64 top = TRAPFRAME;
  while(top >= floor && top - floor >= span){
    uint64 start = top - span;
    uint64 next = top;
    for(int i = 0; i < NVMA; i++){
      struct vma *v = &p->vmas[i];
      if(v->file && v->start < top && vmaend(v) > start && v->start < next)
        next = v->start;
    }
    if(next == top){
      *slot = (struct vma){start, len, 0, prot, flags, filedup(f)};
      return start;
    }
    top = next;
  }
  return -1;
}

// Read the file at the page's mapping offset, independently of the fd offset.
uint64
mmapfault(struct proc *p, uint64 va, int write)
{
  va = PGROUNDDOWN(va);
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file == 0 || va < v->start || va >= vmaend(v))
      continue;
    if((write && (v->prot & PROT_WRITE) == 0) || ismapped(p->pagetable, va))
      return 0;

    char *page = kalloc();
    if(page == 0)
      return 0;
    memset(page, 0, PGSIZE);
    uint64 off = v->offset + va - v->start;
    uint64 len = v->len - (va - v->start);
    if(len > PGSIZE)
      len = PGSIZE;
    struct inode *ip = v->file->ip;
    int n = 0;
    ilock(ip);
    if(off < ip->size)
      n = readi(ip, 0, (uint64)page, off, len);
    iunlock(ip);

    // RISC-V requires readable permissions on a writable leaf PTE.
    int perm = PTE_U | PTE_R;
    if(v->prot & PROT_WRITE)
      perm |= PTE_W;
    if(n >= 0 && mappages(p->pagetable, va, PGSIZE, (uint64)page, perm) == 0)
      return (uint64)page;
    kfree(page);
    return 0;
  }
  return 0;
}

// Write back dirty shared pages, stopping at EOF without extending the file.
static int
mmapwriteback(struct proc *p, struct vma *v, uint64 start, uint64 end)
{
  if(v->flags != MAP_SHARED || (v->prot & PROT_WRITE) == 0)
    return 0;

  struct inode *ip = v->file->ip;
  for(uint64 va = start; va < end; va += PGSIZE){
    pte_t *pte = walk(p->pagetable, va, 0);
    if(pte == 0 || (*pte & (PTE_V | PTE_D)) != (PTE_V | PTE_D))
      continue;

    uint64 off = v->offset + va - v->start;
    uint64 len = v->len - (va - v->start);
    if(len > PGSIZE)
      len = PGSIZE;
    begin_op();
    ilock(ip);
    if(off >= ip->size)
      len = 0;
    else if(len > ip->size - off)
      len = ip->size - off;
    int n = len ? writei(ip, 0, PTE2PA(*pte), off, len) : 0;
    iunlock(ip);
    end_op();
    if(n != len)
      return -1;
    *pte &= ~PTE_D;
  }
  return 0;
}

static void
mmapremove(struct proc *p, struct vma *v, uint64 start, uint64 end)
{
  uvmunmap(p->pagetable, start, (end - start) / PGSIZE, 1);
  if(start == v->start && end == vmaend(v)){
    fileclose(v->file);
    v->file = 0;
  } else if(start == v->start){
    uint64 removed = end - start;
    v->start = end;
    v->len -= removed;
    v->offset += removed;
  } else {
    v->len = start - v->start;
  }
}

int
mmapunmap(struct proc *p, uint64 start, uint64 len)
{
  if(start % PGSIZE != 0 || len == 0 || start >= TRAPFRAME || len > TRAPFRAME - start)
    return -1;
  uint64 end = start + PGROUNDUP(len);

  // This lab supports removing an entire VMA or trimming either edge.
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file && start > v->start && end < vmaend(v))
      return -1;
  }
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file == 0 || end <= v->start || start >= vmaend(v))
      continue;
    uint64 lo = start > v->start ? start : v->start;
    uint64 hi = end < vmaend(v) ? end : vmaend(v);
    if(mmapwriteback(p, v, lo, hi) < 0)
      return -1;
    mmapremove(p, v, lo, hi);
  }
  return 0;
}

void
mmapclose(struct proc *p)
{
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file){
      uint64 end = vmaend(v);
      mmapwriteback(p, v, v->start, end);
      mmapremove(p, v, v->start, end);
    }
  }
}

int
mmapfork(struct proc *p, struct proc *child)
{
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file && uvmcopyrange(p->pagetable, child->pagetable,
                              v->start, vmaend(v)) < 0){
      // The failed range cleaned itself up. Drop earlier copied ranges.
      for(int j = 0; j < i; j++){
        struct vma *prev = &p->vmas[j];
        if(prev->file)
          uvmunmap(child->pagetable, prev->start, PGROUNDUP(prev->len) / PGSIZE, 1);
      }
      return -1;
    }
  }
  for(int i = 0; i < NVMA; i++){
    struct vma *v = &p->vmas[i];
    if(v->file){
      child->vmas[i] = *v;
      filedup(v->file);
    }
  }
  return 0;
}
