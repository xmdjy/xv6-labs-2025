#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "net.h"

// xv6's ethernet and IP addresses
static uint8 local_mac[ETHADDR_LEN] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
static uint32 local_ip = MAKE_IP_ADDR(10, 0, 2, 15);

// qemu host's ethernet address.
static uint8 host_mac[ETHADDR_LEN] = { 0x52, 0x55, 0x0a, 0x00, 0x02, 0x02 };

#define UDP_PORTS (1 << 16)
#define PORTS_PER_BLOCK 128
#define UDP_QUEUE_LIMIT 16

// Each received frame occupies a page. Its unused end holds queue metadata.
struct datagram {
  struct datagram *next;
  char *frame;
  char *payload;
  uint32 src;
  uint16 sport;
  uint16 len;
};

struct udp_queue {
  struct datagram *head;
  struct datagram *tail;
  int count;
  int bound;
};

// Allocate groups of ports as needed. netlock protects the table and queues.
static struct udp_queue *port_blocks[UDP_PORTS / PORTS_PER_BLOCK];
_Static_assert(PORTS_PER_BLOCK * sizeof(struct udp_queue) <= PGSIZE,
               "UDP port block must fit in one page");
static struct spinlock netlock;

static struct udp_queue *
bound_queue(int port)
{
  struct udp_queue *block = port_blocks[port / PORTS_PER_BLOCK];
  if(block == 0)
    return 0;
  struct udp_queue *queue = &block[port % PORTS_PER_BLOCK];
  return queue->bound ? queue : 0;
}

void
netinit(void)
{
  initlock(&netlock, "netlock");
}


//
// bind(int port)
// prepare to receive UDP packets address to the port,
// i.e. allocate any queues &c needed.
//
uint64
sys_bind(void)
{
  int port;
  argint(0, &port);
  if((uint)port >= UDP_PORTS)
    return -1;

  acquire(&netlock);
  struct udp_queue **block = &port_blocks[port / PORTS_PER_BLOCK];
  if(*block == 0){
    *block = kalloc();
    if(*block == 0){
      release(&netlock);
      return -1;
    }
    memset(*block, 0, PGSIZE);
  }
  (*block)[port % PORTS_PER_BLOCK].bound = 1;
  release(&netlock);
  return 0;
}

//
// unbind(int port)
// release any resources previously created by bind(port);
// from now on UDP packets addressed to port should be dropped.
//
uint64
sys_unbind(void)
{
  //
  // Optional: Your code here.
  //

  return 0;
}

//
// recv(int dport, int *src, short *sport, char *buf, int maxlen)
// if there's a received UDP packet already queued that was
// addressed to dport, then return it.
// otherwise wait for such a packet.
//
// sets *src to the IP source address.
// sets *sport to the UDP source port.
// copies up to maxlen bytes of UDP payload to buf.
// returns the number of bytes copied,
// and -1 if there was an error.
//
// dport, *src, and *sport are host byte order.
// bind(dport) must previously have been called.
//
uint64
sys_recv(void)
{
  int dport, maxlen;
  uint64 srcaddr, sportaddr, bufaddr;
  argint(0, &dport);
  argaddr(1, &srcaddr);
  argaddr(2, &sportaddr);
  argaddr(3, &bufaddr);
  argint(4, &maxlen);
  if((uint)dport >= UDP_PORTS || maxlen < 0)
    return -1;

  struct proc *p = myproc();
  acquire(&netlock);
  struct udp_queue *queue = bound_queue(dport);
  if(queue == 0){
    release(&netlock);
    return -1;
  }
  while(queue->head == 0){
    if(killed(p)){
      release(&netlock);
      return -1;
    }
    sleep(queue, &netlock);
  }

  struct datagram *pkt = queue->head;
  queue->head = pkt->next;
  if(queue->head == 0)
    queue->tail = 0;
  queue->count--;
  release(&netlock);

  int copied = pkt->len;
  if(copied > maxlen)
    copied = maxlen;
  if(copyout(p->pagetable, srcaddr, (char *)&pkt->src, sizeof(pkt->src)) < 0 ||
     copyout(p->pagetable, sportaddr, (char *)&pkt->sport, sizeof(pkt->sport)) < 0 ||
     copyout(p->pagetable, bufaddr, pkt->payload, copied) < 0)
    copied = -1;
  kfree(pkt->frame);
  return copied;
}

// This code is lifted from FreeBSD's ping.c, and is copyright by the Regents
// of the University of California.
static unsigned short
in_cksum(const unsigned char *addr, int len)
{
  int nleft = len;
  const unsigned short *w = (const unsigned short *)addr;
  unsigned int sum = 0;
  unsigned short answer = 0;

  /*
   * Our algorithm is simple, using a 32 bit accumulator (sum), we add
   * sequential 16 bit words to it, and at the end, fold back all the
   * carry bits from the top 16 bits into the lower 16 bits.
   */
  while (nleft > 1)  {
    sum += *w++;
    nleft -= 2;
  }

  /* mop up an odd byte, if necessary */
  if (nleft == 1) {
    *(unsigned char *)(&answer) = *(const unsigned char *)w;
    sum += answer;
  }

  /* add back carry outs from top 16 bits to low 16 bits */
  sum = (sum & 0xffff) + (sum >> 16);
  sum += (sum >> 16);
  /* guaranteed now that the lower 16 bits of sum are correct */

  answer = ~sum; /* truncate to 16 bits */
  return answer;
}

//
// send(int sport, int dst, int dport, char *buf, int len)
//
uint64
sys_send(void)
{
  struct proc *p = myproc();
  int sport;
  int dst;
  int dport;
  uint64 bufaddr;
  int len;

  argint(0, &sport);
  argint(1, &dst);
  argint(2, &dport);
  argaddr(3, &bufaddr);
  argint(4, &len);

  int headers = sizeof(struct eth) + sizeof(struct ip) + sizeof(struct udp);
  if(len < 0 || len > PGSIZE - headers)
    return -1;
  int total = headers + len;

  char *buf = kalloc();
  if(buf == 0){
    printf("sys_send: kalloc failed\n");
    return -1;
  }
  memset(buf, 0, PGSIZE);

  struct eth *eth = (struct eth *) buf;
  memmove(eth->dhost, host_mac, ETHADDR_LEN);
  memmove(eth->shost, local_mac, ETHADDR_LEN);
  eth->type = htons(ETHTYPE_IP);

  struct ip *ip = (struct ip *)(eth + 1);
  ip->ip_vhl = 0x45; // version 4, header length 4*5
  ip->ip_tos = 0;
  ip->ip_len = htons(sizeof(struct ip) + sizeof(struct udp) + len);
  ip->ip_id = 0;
  ip->ip_off = 0;
  ip->ip_ttl = 100;
  ip->ip_p = IPPROTO_UDP;
  ip->ip_src = htonl(local_ip);
  ip->ip_dst = htonl(dst);
  ip->ip_sum = in_cksum((unsigned char *)ip, sizeof(*ip));

  struct udp *udp = (struct udp *)(ip + 1);
  udp->sport = htons(sport);
  udp->dport = htons(dport);
  udp->ulen = htons(len + sizeof(struct udp));

  char *payload = (char *)(udp + 1);
  if(copyin(p->pagetable, payload, bufaddr, len) < 0){
    kfree(buf);
    printf("send: copyin failed\n");
    return -1;
  }

  if(e1000_transmit(buf, total) < 0){
    kfree(buf);
    return -1;
  }
  return 0;
}

void
ip_rx(char *buf, int len)
{
  // don't delete this printf; make grade depends on it.
  static int seen_ip = 0;
  if(seen_ip == 0)
    printf("ip_rx: received an IP packet\n");
  seen_ip = 1;

  // The Ethernet header leaves the IP header unaligned on RISC-V.
  struct ip ip;
  memmove(&ip, buf + sizeof(struct eth), sizeof(ip));
  int hlen = (ip.ip_vhl & 0xf) * 4;
  int iplen = ntohs(ip.ip_len);
  if((ip.ip_vhl >> 4) != 4 || hlen < sizeof(ip) ||
     ip.ip_p != IPPROTO_UDP || (ntohs(ip.ip_off) & 0x3fff) != 0 ||
     iplen < hlen + sizeof(struct udp) || iplen > len - sizeof(struct eth))
    goto drop;

  struct udp udp;
  memmove(&udp, buf + sizeof(struct eth) + hlen, sizeof(udp));
  int udplen = ntohs(udp.ulen);
  if(udplen < sizeof(udp) || udplen > iplen - hlen)
    goto drop;

  acquire(&netlock);
  struct udp_queue *queue = bound_queue(ntohs(udp.dport));
  if(queue == 0 || queue->count == UDP_QUEUE_LIMIT){
    release(&netlock);
    goto drop;
  }

  struct datagram *pkt = (struct datagram *)(buf + PGSIZE - sizeof(*pkt));
  pkt->next = 0;
  pkt->frame = buf;
  pkt->payload = buf + sizeof(struct eth) + hlen + sizeof(udp);
  pkt->src = ntohl(ip.ip_src);
  pkt->sport = ntohs(udp.sport);
  pkt->len = udplen - sizeof(udp);
  if(queue->tail)
    queue->tail->next = pkt;
  else
    queue->head = pkt;
  queue->tail = pkt;
  queue->count++;
  wakeup(queue);
  release(&netlock);
  return;

drop:
  kfree(buf);
}

//
// send an ARP reply packet to tell qemu to map
// xv6's ip address to its ethernet address.
// this is the bare minimum needed to persuade
// qemu to send IP packets to xv6; the real ARP
// protocol is more complex.
//
void
arp_rx(char *inbuf)
{
  static int seen_arp = 0;

  if(seen_arp){
    kfree(inbuf);
    return;
  }
  printf("arp_rx: received an ARP packet\n");
  seen_arp = 1;

  struct eth *ineth = (struct eth *) inbuf;
  struct arp *inarp = (struct arp *) (ineth + 1);

  char *buf = kalloc();
  if(buf == 0)
    panic("send_arp_reply");
  
  struct eth *eth = (struct eth *) buf;
  memmove(eth->dhost, ineth->shost, ETHADDR_LEN); // ethernet destination = query source
  memmove(eth->shost, local_mac, ETHADDR_LEN); // ethernet source = xv6's ethernet address
  eth->type = htons(ETHTYPE_ARP);

  struct arp *arp = (struct arp *)(eth + 1);
  arp->hrd = htons(ARP_HRD_ETHER);
  arp->pro = htons(ETHTYPE_IP);
  arp->hln = ETHADDR_LEN;
  arp->pln = sizeof(uint32);
  arp->op = htons(ARP_OP_REPLY);

  memmove(arp->sha, local_mac, ETHADDR_LEN);
  arp->sip = htonl(local_ip);
  memmove(arp->tha, ineth->shost, ETHADDR_LEN);
  arp->tip = inarp->sip;

  if(e1000_transmit(buf, sizeof(*eth) + sizeof(*arp)) < 0)
    kfree(buf);

  kfree(inbuf);
}

void
net_rx(char *buf, int len)
{
  struct eth *eth = (struct eth *) buf;

  if(len >= sizeof(struct eth) + sizeof(struct arp) &&
     ntohs(eth->type) == ETHTYPE_ARP){
    arp_rx(buf);
  } else if(len >= sizeof(struct eth) + sizeof(struct ip) &&
     ntohs(eth->type) == ETHTYPE_IP){
    ip_rx(buf, len);
  } else {
    kfree(buf);
  }
}
