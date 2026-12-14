/*
 * bsdsocket.library, host side for the PS Vita.
 *
 * Talks to sceNet directly: its error numbers, socket options and address
 * layout are the BSD ones AmiTCP uses, so next to nothing needs translating.
 *
 * Every native socket is non-blocking. A call is first tried on the spot; only
 * if the Amiga program really has to wait does the work go to the task's own
 * thread, which signals the task when it is done. Amiga memory is only touched
 * from the trap itself, except for the data buffers of send and recv.
 */
#include "sysconfig.h"
#include "sysdeps.h"

#include "options.h"
#include "memory.h"
#include "newcpu.h"
#include "autoconf.h"
#include "traps.h"
#include "td-sdl/thread.h"
#include "native2amiga.h"
#include "bsdsocket.h"

#include <pthread.h>
#include <arpa/inet.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#ifdef BSDSOCKET

#ifdef NET_TRACE /* every step ends up on the card, even if the system goes down */
#include <psp2/io/fcntl.h>
#include <psp2/io/devctl.h>
static void net_trace(const char *f, int a, int b)
{
  char line[128];
  int n = snprintf(line, sizeof line, "%lld ", (long long)sceKernelGetProcessTimeWide());
  n += snprintf(line + n, sizeof line - n, f, a, b);
  line[n++] = '\n';
  SceUID fd = sceIoOpen("ux0:data/uae4arm/nettrace.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
  if (fd >= 0) {
    sceIoWrite(fd, line, n);
    sceIoSyncByFd(fd, 0);
    sceIoClose(fd);
  }
}
#define TRACE(f, a, b) net_trace(f, (int)(a), (int)(b))
#else
#define TRACE(f, a, b)
#endif

#define SIGBIT(sb) (((uae_u32)1) << (sb)->signal)
#define A_EINTR 4
#define A_EBADF 9
#define A_ENOMEM 12
#define A_EFAULT 14
#define A_EINVAL 22
#define A_EMFILE 24
#define A_EAGAIN 35
#define A_EINPROGRESS 36
#define A_ENOPROTOOPT 42
#define A_EOPNOTSUPP 45

#define SO_EVENTMASK 0x2001
#define HOST_NAME "vita"

enum { JOB_QUIT, JOB_CONNECT, JOB_SEND, JOB_RECV, JOB_NAME, JOB_ADDR, JOB_SELECT, JOB_ACCEPT };

/* ---- native sockets ---- */

struct NetSock {
  int s;                /* sceNet id, valid if refs > 0 */
  int refs;             /* Dup2Socket and the socket pool share one id */
  bool blocking, listening, connecting;
  SceInt64 rcvtimeo, sndtimeo;  /* us, 0 = forever */
  int soerr;            /* error the event thread took from the socket */
  uae_u32 mask;         /* SO_EVENTMASK, REP_* */
  uae_u32 pending;      /* events not yet fetched, REP_* */
  uae_u32 armed;        /* events that may be reported again */
  struct socketbase *sb;
};

#define MAXSOCKS 256
#define MAXWAIT 64

static NetSock socks[MAXSOCKS];
static pthread_mutex_t sock_lock = PTHREAD_MUTEX_INITIALIZER;

struct Lock {
  Lock() { pthread_mutex_lock(&sock_lock); }
  ~Lock() { pthread_mutex_unlock(&sock_lock); }
};

struct WaitItem {
  int s;
  bool rd, wr;          /* in: wanted, out: ready */
};

struct NetTask {
  int eid;              /* epoll of this task */
  volatile int abort;
  volatile int rid;     /* running name lookup, 0 = none */
  int job, s, err, herr;
  SceInt64 timeout;     /* us, < 0 = forever */
  uae_u8 *buf;
  int len, flags, result;
  SceNetSockaddrIn addr;
  bool has_addr;
  char name[256];
  WaitItem items[MAXWAIT];
  int nitems;
};

static uae_sem_t sem_queue;
static int ev_eid = -1;
static volatile bool ev_run;
static uae_thread_id ev_thread;

static NetSock *find(int s)
{
  if (s < 0)
    return NULL;
  for (int i = 0; i < MAXSOCKS; i++)
    if (socks[i].refs && socks[i].s == s)
      return &socks[i];
  return NULL;
}

static int neterr(int r)
{
  return r & 0xff;
}

static bool add_sock(int s)
{
  int on = 1;
  sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &on, sizeof on);
  Lock l;
  for (int i = 0; i < MAXSOCKS; i++) {
    if (!socks[i].refs) {
      memset(&socks[i], 0, sizeof socks[i]);
      socks[i].s = s;
      socks[i].refs = 1;
      socks[i].blocking = true;
      return true;
    }
  }
  return false;
}

/* drops one reference, closes the socket with the last one */
static int drop_sock(int s)
{
  {
    Lock l;
    NetSock *n = find(s);
    if (n && --n->refs > 0)
      return 0;
  }
  return sceNetSocketClose(s);
}

void host_addref(int s)
{
  Lock l;
  NetSock *n = find(s);
  if (n)
    n->refs++;
}

static void wake_events(void)
{
  if (ev_eid >= 0)
    sceNetEpollAbort(ev_eid, 0);
}

static void rearm(int s, uae_u32 events)
{
  bool wake = false;
  {
    Lock l;
    NetSock *n = find(s);
    if (n && (n->mask & events)) {
      n->armed |= events;
      wake = true;
    }
  }
  if (wake)
    wake_events();
}

static bool is_blocking(int s, SceInt64 *rcv, SceInt64 *snd)
{
  Lock l;
  NetSock *n = find(s);
  if (!n)
    return false;
  if (rcv)
    *rcv = n->rcvtimeo;
  if (snd)
    *snd = n->sndtimeo;
  return n->blocking;
}

/* Waits for the wanted directions; returns the number of ready sockets, 0 on
   timeout, -1 when aborted. The short slices only matter if an abort arrives
   just before the wait starts. */
static int wait_sockets(int eid, WaitItem *items, int n, SceInt64 timeout, volatile int *abort)
{
  SceNetEpollEvent ev[MAXWAIT];
  SceInt64 end = timeout < 0 ? 0 : sceKernelGetProcessTimeWide() + timeout;
  int ready = 0;

  TRACE("wait for %d, %d ms", n, timeout / 1000);
  for (int i = 0; i < n; i++) {
    SceNetEpollEvent e;
    memset(&e, 0, sizeof e);
    e.events = (items[i].rd ? SCE_NET_EPOLLIN : 0) | (items[i].wr ? SCE_NET_EPOLLOUT : 0);
    e.data.u32 = i;
    sceNetEpollControl(eid, SCE_NET_EPOLL_CTL_ADD, items[i].s, &e);
  }
  for (;;) {
    if (abort && *abort) {
      TRACE("aborted", 0, 0);
      ready = -1;
      break;
    }
    int slice = 50000;
    if (timeout >= 0) {
      SceInt64 left = end - sceKernelGetProcessTimeWide();
      if (left < 0)
        left = 0;
      if (left < slice)
        slice = (int)left;
    }
    memset(ev, 0, sizeof ev);
    int r = n ? sceNetEpollWait(eid, ev, MAXWAIT, slice) : 0;
    if (!n && slice)
      sceKernelDelayThread(slice < 10000 ? slice : 10000);
    if (r > 0) {
      bool rd[MAXWAIT] = { false }, wr[MAXWAIT] = { false };
      for (int i = 0; i < r; i++) {
        unsigned k = ev[i].data.u32;
        if (k >= (unsigned)n)
          continue;
        bool bad = ev[i].events & (SCE_NET_EPOLLERR | SCE_NET_EPOLLHUP);
        rd[k] = items[k].rd && (bad || (ev[i].events & SCE_NET_EPOLLIN));
        wr[k] = items[k].wr && (bad || (ev[i].events & SCE_NET_EPOLLOUT));
        ready += rd[k] || wr[k];
      }
      if (ready) {
        for (int i = 0; i < n; i++) {
          items[i].rd = rd[i];
          items[i].wr = wr[i];
        }
        break;
      }
    } else if (r < 0 && neterr(r) != A_EINTR) {
      sceKernelDelayThread(5000);
    }
    if (timeout >= 0 && sceKernelGetProcessTimeWide() >= end)
      break;
  }
  TRACE("wait over, %d", ready, 0);
  for (int i = 0; i < n; i++)
    sceNetEpollControl(eid, SCE_NET_EPOLL_CTL_DEL, items[i].s, NULL);
  if (ready <= 0)
    for (int i = 0; i < n; i++)
      items[i].rd = items[i].wr = false;
  return ready;
}

/* ---- one attempt of each call, result < 0 = -errno ---- */

static int take_soerr(int s)
{
  {
    Lock l;
    NetSock *n = find(s);
    if (n && n->soerr) {
      int e = n->soerr;
      n->soerr = 0;
      return e;
    }
  }
  int e = 0;
  unsigned int len = sizeof e;
  int r = sceNetGetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_ERROR, &e, &len);
  return r < 0 ? neterr(r) : e & 0xff;
}

static int try_send(NetTask *t)
{
  /* a blocking send only returns once everything is on its way */
  while (t->result < t->len || t->len == 0) {
    int r = t->has_addr
      ? sceNetSendto(t->s, t->buf + t->result, t->len - t->result, t->flags, (SceNetSockaddr *)&t->addr, sizeof t->addr)
      : sceNetSend(t->s, t->buf + t->result, t->len - t->result, t->flags);
    if (r < 0)
      return -neterr(r);
    t->result += r;
    if (t->len == 0)
      break;
  }
  return 0;
}

static int try_recv(NetTask *t)
{
  for (;;) {
    unsigned int alen = sizeof t->addr;
    int r = t->has_addr
      ? sceNetRecvfrom(t->s, t->buf + t->result, t->len - t->result, t->flags & ~SCE_NET_MSG_WAITALL, (SceNetSockaddr *)&t->addr, &alen)
      : sceNetRecv(t->s, t->buf + t->result, t->len - t->result, t->flags & ~SCE_NET_MSG_WAITALL);
    if (r < 0)
      return -neterr(r);
    t->result += r;
    if (r == 0 || t->result >= t->len || !(t->flags & SCE_NET_MSG_WAITALL) || (t->flags & SCE_NET_MSG_PEEK))
      return 0;
  }
}

static int try_accept(NetTask *t)
{
  unsigned int alen = sizeof t->addr;
  memset(&t->addr, 0, sizeof t->addr);
  int r = sceNetAccept(t->s, (SceNetSockaddr *)&t->addr, &alen);
  if (r < 0)
    return -neterr(r);
  t->result = r;
  return 0;
}

static int map_herr(int r)
{
  switch ((unsigned)r) {
    case SCE_NET_ERROR_RESOLVER_ENOHOST: return 1;
    case SCE_NET_ERROR_RESOLVER_ENORECORD: return 4;
    case SCE_NET_ERROR_RESOLVER_ENODNS:
    case SCE_NET_ERROR_RESOLVER_ETIMEDOUT:
    case SCE_NET_ERROR_RESOLVER_ESERVERFAILURE: return 2;
    default: return 3;
  }
}

static void lookup(NetTask *t)
{
  TRACE("lookup, job %d", t->job, 0);
  int rid = sceNetResolverCreate("uae4arm_dns", NULL, 0);
  t->herr = 3;
  if (rid < 0) {
    write_log("bsdsocket: resolver %08x\n", rid);
    return;
  }
  t->rid = rid;
  if (!t->abort) {
    int r = t->job == JOB_NAME
      ? sceNetResolverStartNtoa(rid, t->name, &t->addr.sin_addr, 0, 0, 0)
      : sceNetResolverStartAton(rid, &t->addr.sin_addr, t->name, sizeof t->name, 0, 0, 0);
    t->herr = r < 0 ? map_herr(r) : 0;
    if (r < 0)
      write_log("bsdsocket: lookup failed, %08x\n", r);
  }
  t->rid = 0;
  TRACE("lookup herr %d", t->herr, 0);
  sceNetResolverDestroy(rid);
}

static void run_job(NetTask *t)
{
  if (t->job == JOB_NAME || t->job == JOB_ADDR) {
    lookup(t);
    return;
  }
  if (t->job == JOB_SELECT) {
    t->result = wait_sockets(t->eid, t->items, t->nitems, t->timeout, &t->abort);
    return;
  }
  bool rd = t->job == JOB_RECV || t->job == JOB_ACCEPT;
  TRACE("job %d socket %d", t->job, t->s);
  for (;;) {
    WaitItem it = { t->s, rd, !rd };
    int r = wait_sockets(t->eid, &it, 1, t->timeout, &t->abort);
    if (r < 0) {
      t->err = A_EINTR;
      return;
    }
    if (r == 0) {
      t->err = A_EAGAIN;
      return;
    }
    switch (t->job) {
      case JOB_CONNECT: r = -take_soerr(t->s); break;
      case JOB_SEND: r = try_send(t); break;
      case JOB_RECV: r = try_recv(t); break;
      default: r = try_accept(t); break;
    }
    if (r != -A_EAGAIN) {
      t->err = -r;
      return;
    }
  }
}

static int task_thread(void *arg)
{
  struct socketbase *sb = (struct socketbase *)arg;
  NetTask *t = sb->net;
  for (;;) {
    uae_sem_wait(&sb->sem);
    if (t->job == JOB_QUIT)
      return 0;
    run_job(t);
    if (t->job == JOB_QUIT)
      return 0;
    TRACE("done, err %d result %d", t->err, t->result);
    uae_Signal(sb->ownertask, SIGBIT(sb));
  }
}

void sockabort(SB)
{
  NetTask *t = sb->net;
  TRACE("abort, job %d", t->job, 0);
  t->abort = 1;
  sceNetEpollAbort(t->eid, 0);
  if (t->rid)
    sceNetResolverAbort(t->rid, 0);
}

/* Hands the job to the thread and lets the Amiga task wait for it. Returns the
   signals out of extra|eintrsigs that ended the wait early. In every case the
   thread is idle again afterwards. */
static uae_u32 run_and_wait(TrapContext *ctx, SB, int job, uae_u32 extra)
{
  NetTask *t = sb->net;
  t->job = job;
  t->abort = 0;
  uae_sem_post(&sb->sem);

  trap_call_add_dreg(ctx, 0, SIGBIT(sb) | sb->eintrsigs | extra);
  uae_u32 sigs = trap_call_lib(ctx, sb->sysbase, -0x13e); /* Wait */
  if (!(sigs & SIGBIT(sb))) {
    sockabort(sb);
    trap_call_add_dreg(ctx, 0, SIGBIT(sb));
    trap_call_lib(ctx, sb->sysbase, -0x13e);
  }
  return sigs & (sb->eintrsigs | extra) & ~SIGBIT(sb);
}

/* same for the plain calls: a break is left pending for the program */
static void block_on(TrapContext *ctx, SB, int job)
{
  uae_u32 sigs = run_and_wait(ctx, sb, job, 0);
  sb->eintr = sigs != 0;
  if (sigs) {
    trap_call_add_dreg(ctx, 0, sigs);
    trap_call_add_dreg(ctx, 1, sigs);
    trap_call_lib(ctx, sb->sysbase, -0x132); /* SetSignal */
  }
}

/* ---- asynchronous events (SO_EVENTMASK) ---- */

static uae_u32 check_events(const NetSock &n, bool rd, bool wr, int *soerr)
{
  uae_u32 ev = 0;
  if (n.connecting) {
    if (!rd && !wr)
      return 0;
    *soerr = take_soerr(n.s);
    return *soerr ? REP_CONNECT | REP_ERROR : REP_CONNECT | REP_WRITE;
  }
  if (wr)
    ev |= REP_WRITE;
  if (rd) {
    if (n.listening) {
      ev |= REP_ACCEPT;
    } else {
      char c;
      int r = sceNetRecv(n.s, &c, 1, SCE_NET_MSG_PEEK | SCE_NET_MSG_DONTWAIT);
      if (r > 0)
        ev |= REP_READ;
      else if (r == 0)
        ev |= REP_CLOSE;
      else if (neterr(r) != A_EAGAIN && neterr(r) != 57)
        ev |= REP_ERROR | REP_CLOSE;
    }
  }
  return ev;
}

static int event_thread(void *)
{
  static NetSock list[MAXWAIT];
  static WaitItem items[MAXWAIT];

  while (ev_run) {
    int n = 0;
    {
      Lock l;
      for (int i = 0; i < MAXSOCKS && n < MAXWAIT; i++) {
        NetSock &k = socks[i];
        if (!k.refs || !k.sb)
          continue;
        uae_u32 want = k.mask & k.armed;
        bool rd = !k.connecting && (want & (REP_ACCEPT | REP_READ | REP_CLOSE | REP_ERROR));
        bool wr = k.connecting || (want & REP_WRITE);
        if (!rd && !wr)
          continue;
        list[n] = k;
        items[n].s = k.s;
        items[n].rd = rd;
        items[n].wr = wr;
        n++;
      }
    }
    if (!n) {
      sceKernelDelayThread(20000);
      continue;
    }
    if (wait_sockets(ev_eid, items, n, 20000, NULL) <= 0)
      continue;
    for (int i = 0; i < n; i++) {
      int soerr = 0;
      uae_u32 ev = check_events(list[i], items[i].rd, items[i].wr, &soerr);
      if (!ev)
        continue;
      struct socketbase *sb = NULL;
      Lock l;
      NetSock *k = find(list[i].s);
      if (!k || k->sb != list[i].sb)
        continue;
      if (soerr)
        k->soerr = soerr;
      if (ev & REP_CONNECT)
        k->connecting = false;
      /* data in front of the end: the close follows once it has been read */
      k->armed &= ~(ev & ~(REP_CONNECT));
      if (ev & REP_READ)
        k->armed &= ~REP_CLOSE;
      if (ev & REP_CLOSE)
        k->armed &= ~(REP_READ | REP_ERROR);
      ev &= k->mask;
      if (ev) {
        k->pending |= ev;
        sb = k->sb;
        addtosigqueue(sb, 1);
      }
    }
  }
  return 0;
}

static void set_mask(SB, int s, uae_u32 mask)
{
  {
    Lock l;
    NetSock *n = find(s);
    if (!n)
      return;
    n->mask = mask & REP_ALL;
    n->armed = REP_ALL;
    n->pending = 0;
    n->sb = mask ? sb : NULL;
    if (mask && !ev_run) {
      ev_eid = sceNetEpollCreate("uae4arm_events", 0);
      ev_run = true;
      uae_start_thread("bsdevents", event_thread, NULL, &ev_thread);
    }
  }
  wake_events();
}

uae_u32 host_getsocketevents(TrapContext *ctx, SB, uaecptr ptr)
{
  TRACE("host_getsocketevents", 0, 0);
  for (int i = sb->dtablesize; i--; sb->eventindex++) {
    if (sb->eventindex >= sb->dtablesize)
      sb->eventindex = 0;
    uae_u32 ev = 0;
    {
      Lock l;
      NetSock *n = find(sb->dtable[sb->eventindex]);
      if (n && n->sb == sb) {
        ev = n->pending;
        n->pending = 0;
      }
    }
    if (ev) {
      trap_put_long(ctx, ptr, ev);
      return sb->eventindex;
    }
  }
  return -1;
}

/* ---- Amiga side ---- */

static int native(TrapContext *ctx, SB, uae_u32 sd)
{
  int s = getsock(ctx, sb, sd + 1);
  if (s < 0) {
    sb->resultval = -1;
    bsdsocklib_seterrno(ctx, sb, A_EBADF);
    return -1;
  }
  return s;
}

static int fail(TrapContext *ctx, SB, int err)
{
  sb->resultval = -1;
  bsdsocklib_seterrno(ctx, sb, err);
  return -1;
}

/* Amiga and Vita use the same layout, only the last 8 bytes must be 0 */
static bool get_addr(TrapContext *ctx, SceNetSockaddrIn *a, uaecptr p, uae_u32 len)
{
  memset(a, 0, sizeof *a);
  if (len < 8 || !trap_valid_address(ctx, p, 8))
    return false;
  trap_get_bytes(ctx, a, p, 8);
  a->sin_len = sizeof *a;
  if (!a->sin_family)
    a->sin_family = SCE_NET_AF_INET;
  return true;
}

static void put_addr(TrapContext *ctx, const SceNetSockaddrIn *a, uaecptr p, uaecptr lenp)
{
  uae_u8 raw[16];
  if (!p || !lenp || !trap_valid_address(ctx, lenp, 4))
    return;
  uae_u32 len = trap_get_long(ctx, lenp);
  if (len > sizeof raw)
    len = sizeof raw;
  if (!trap_valid_address(ctx, p, len))
    return;
  memset(raw, 0, sizeof raw);
  memcpy(raw, a, 8);
  raw[0] = sizeof raw;
  raw[1] = SCE_NET_AF_INET;
  trap_put_bytes(ctx, raw, p, len);
  trap_put_long(ctx, lenp, sizeof raw);
}

int host_socket(TrapContext *ctx, SB, int af, int type, int protocol)
{
  TRACE("host_socket", 0, 0);
  int on = 1;
  int s = sceNetSocket("uae4arm", af, type, protocol);
  if (s < 0)
    return fail(ctx, sb, neterr(s));
  sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_REUSEADDR, &on, sizeof on);
  if (!add_sock(s)) {
    sceNetSocketClose(s);
    return fail(ctx, sb, A_EMFILE);
  }
  int sd = getsd(ctx, sb, s);
  if (sd < 0) {
    drop_sock(s);
    return -1;
  }
  sb->ftable[sd - 1] = SF_BLOCKING | (type == SCE_NET_SOCK_DGRAM ? SF_DGRAM : 0);
  callfdcallback(ctx, sb, sd - 1, FDCB_ALLOC);
  return sd - 1;
}

uae_u32 host_bind(TrapContext *ctx, SB, uae_u32 sd, uae_u32 name, uae_u32 namelen)
{
  TRACE("host_bind", 0, 0);
  SceNetSockaddrIn a;
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  if (!get_addr(ctx, &a, name, namelen))
    return fail(ctx, sb, A_EINVAL);
  int r = sceNetBind(s, (SceNetSockaddr *)&a, sizeof a);
  return r < 0 ? fail(ctx, sb, neterr(r)) : 0;
}

uae_u32 host_listen(TrapContext *ctx, SB, uae_u32 sd, uae_u32 backlog)
{
  TRACE("host_listen", 0, 0);
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  int r = sceNetListen(s, backlog);
  if (r < 0)
    return fail(ctx, sb, neterr(r));
  Lock l;
  NetSock *n = find(s);
  if (n)
    n->listening = true;
  return 0;
}

void host_accept(TrapContext *ctx, SB, uae_u32 sd, uae_u32 name, uae_u32 namelen)
{
  TRACE("host_accept", 0, 0);
  NetTask *t = sb->net;
  SceInt64 to = 0;
  int s = native(ctx, sb, sd);
  if (s < 0)
    return;
  t->s = s;
  t->err = 0;
  int e = -try_accept(t);
  if (e == A_EAGAIN && is_blocking(s, &to, NULL)) {
    t->timeout = to ? to : -1;
    block_on(ctx, sb, JOB_ACCEPT);
    e = t->err;
  }
  rearm(s, REP_ACCEPT);
  if (e) {
    fail(ctx, sb, e);
    return;
  }
  int c = t->result;
  if (!add_sock(c)) {
    sceNetSocketClose(c);
    fail(ctx, sb, A_EMFILE);
    return;
  }
  int nsd = getsd(ctx, sb, c);
  if (nsd < 0) {
    drop_sock(c);
    sb->resultval = -1;
    return;
  }
  callfdcallback(ctx, sb, nsd - 1, FDCB_ALLOC);
  put_addr(ctx, &t->addr, name, namelen);
  sb->resultval = nsd - 1;
}

void host_connect(TrapContext *ctx, SB, uae_u32 sd, uae_u32 name, uae_u32 namelen)
{
  TRACE("host_connect", 0, 0);
  NetTask *t = sb->net;
  SceNetSockaddrIn a;
  SceInt64 to = 0;
  int s = native(ctx, sb, sd);
  if (s < 0)
    return;
  if (!get_addr(ctx, &a, name, namelen)) {
    fail(ctx, sb, A_EINVAL);
    return;
  }
  int r = sceNetConnect(s, (SceNetSockaddr *)&a, sizeof a);
  int e = r < 0 ? neterr(r) : 0;
  if (e == A_EINPROGRESS || e == A_EAGAIN) {
    if (is_blocking(s, NULL, &to)) {
      t->s = s;
      t->err = 0;
      t->timeout = to ? to : -1;
      block_on(ctx, sb, JOB_CONNECT);
      e = t->err;
    } else {
      {
        Lock l;
        NetSock *n = find(s);
        if (n)
          n->connecting = true;
      }
      e = A_EINPROGRESS;
      wake_events();
    }
  }
  if (e) {
    fail(ctx, sb, e);
    return;
  }
  sb->resultval = 0;
  bsdsocklib_seterrno(ctx, sb, 0);
}

static bool set_buffer(TrapContext *ctx, SB, uae_u32 msg, uae_u8 *hmsg, uae_u32 len)
{
  NetTask *t = sb->net;
  if (!hmsg && len && !trap_valid_address(ctx, msg, len)) {
    fail(ctx, sb, A_EFAULT);
    return false;
  }
  t->buf = hmsg ? hmsg : len ? get_real_address(msg) : (uae_u8 *)t->name;
  t->len = len;
  t->result = 0;
  t->err = 0;
  return true;
}

void host_sendto(TrapContext *ctx, SB, uae_u32 sd, uae_u32 msg, uae_u8 *hmsg, uae_u32 len, uae_u32 flags, uae_u32 to, uae_u32 tolen)
{
  TRACE("host_sendto", 0, 0);
  NetTask *t = sb->net;
  SceInt64 tmo = 0;
  int s = native(ctx, sb, sd);
  if (s < 0 || !set_buffer(ctx, sb, msg, hmsg, len))
    return;
  t->s = s;
  t->flags = flags & SCE_NET_MSG_DONTWAIT;
  t->has_addr = to != 0;
  if (to && !get_addr(ctx, &t->addr, to, tolen)) {
    fail(ctx, sb, A_EINVAL);
    return;
  }
  int e = -try_send(t);
  if (e == A_EAGAIN) {
    if (!(flags & SCE_NET_MSG_DONTWAIT) && is_blocking(s, NULL, &tmo)) {
      t->timeout = tmo ? tmo : -1;
      block_on(ctx, sb, JOB_SEND);
      e = t->err;
    } else {
      rearm(s, REP_WRITE);
    }
  }
  if (e && !t->result) {
    fail(ctx, sb, e);
    return;
  }
  sb->resultval = t->result;
}

void host_recvfrom(TrapContext *ctx, SB, uae_u32 sd, uae_u32 msg, uae_u8 *hmsg, uae_u32 len, uae_u32 flags, uae_u32 addr, uae_u32 addrlen)
{
  TRACE("host_recvfrom", 0, 0);
  NetTask *t = sb->net;
  SceInt64 tmo = 0;
  int s = native(ctx, sb, sd);
  if (s < 0 || !set_buffer(ctx, sb, msg, hmsg, len))
    return;
  if (flags & 1) { /* no out-of-band data */
    fail(ctx, sb, A_EOPNOTSUPP);
    return;
  }
  t->s = s;
  t->flags = flags & (SCE_NET_MSG_PEEK | SCE_NET_MSG_WAITALL | SCE_NET_MSG_DONTWAIT);
  t->has_addr = addr != 0;
  memset(&t->addr, 0, sizeof t->addr);
  int e = -try_recv(t);
  if (e == A_EAGAIN && !(flags & SCE_NET_MSG_DONTWAIT) && is_blocking(s, &tmo, NULL)) {
    t->timeout = tmo ? tmo : -1;
    block_on(ctx, sb, JOB_RECV);
    e = t->err;
  }
  rearm(s, REP_READ | REP_CLOSE | REP_ERROR);
  if (e && !t->result) {
    fail(ctx, sb, e);
    return;
  }
  if (addr)
    put_addr(ctx, &t->addr, addr, addrlen);
  sb->resultval = t->result;
}

uae_u32 host_shutdown(TrapContext *ctx, SB, uae_u32 sd, uae_u32 how)
{
  TRACE("host_shutdown", 0, 0);
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  int r = sceNetShutdown(s, how);
  return r < 0 ? fail(ctx, sb, neterr(r)) : 0;
}

int host_CloseSocket(TrapContext *ctx, SB, int sd)
{
  TRACE("host_CloseSocket", 0, 0);
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  {
    Lock l;
    NetSock *n = find(s);
    if (n && n->sb == sb) {
      n->sb = NULL;
      n->mask = n->pending = 0;
    }
  }
  releasesock(ctx, sb, sd + 1);
  int r = drop_sock(s);
  return r < 0 ? fail(ctx, sb, neterr(r)) : 0;
}

void host_closesocketquick(int s)
{
  if (s >= 0)
    drop_sock(s);
}

int host_dup2socket(TrapContext *ctx, SB, int fd1, int fd2)
{
  TRACE("host_dup2socket", 0, 0);
  int s = native(ctx, sb, fd1);
  if (s < 0)
    return -1;
  if (fd2 == -1) {
    int sd = getsd(ctx, sb, -3); /* matches nothing, so: a free entry */
    if (sd < 0)
      return -1;
    fd2 = sd - 1;
  } else {
    if ((unsigned)fd2 >= (unsigned)sb->dtablesize)
      return fail(ctx, sb, A_EBADF);
    if (fd2 == fd1)
      return fd2;
    int old = sb->dtable[fd2];
    if (old >= 0)
      drop_sock(old);
  }
  host_addref(s);
  setsd(ctx, sb, fd2 + 1, s);
  sb->ftable[fd2] = sb->ftable[fd1];
  return fd2;
}

uae_u32 host_getsockname(TrapContext *ctx, SB, uae_u32 sd, uae_u32 name, uae_u32 namelen)
{
  TRACE("host_getsockname", 0, 0);
  SceNetSockaddrIn a;
  unsigned int len = sizeof a;
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  memset(&a, 0, sizeof a);
  int r = sceNetGetsockname(s, (SceNetSockaddr *)&a, &len);
  if (r < 0)
    return fail(ctx, sb, neterr(r));
  put_addr(ctx, &a, name, namelen);
  return 0;
}

uae_u32 host_getpeername(TrapContext *ctx, SB, uae_u32 sd, uae_u32 name, uae_u32 namelen)
{
  TRACE("host_getpeername", 0, 0);
  SceNetSockaddrIn a;
  unsigned int len = sizeof a;
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  memset(&a, 0, sizeof a);
  int r = sceNetGetpeername(s, (SceNetSockaddr *)&a, &len);
  if (r < 0)
    return fail(ctx, sb, neterr(r));
  put_addr(ctx, &a, name, namelen);
  return 0;
}

/* ---- options ---- */

#define OPT(level, name) (((level) << 16) | (name))
#define SOL 0xffff

static bool raw_option(uae_u32 level, uae_u32 name)
{
  return level == 0 && (name == 9 || name == 12 || name == 13); /* multicast addresses */
}

void host_setsockopt(TrapContext *ctx, SB, uae_u32 sd, uae_u32 level, uae_u32 optname, uae_u32 optval, uae_u32 optlen)
{
  TRACE("host_setsockopt", 0, 0);
  int s = native(ctx, sb, sd);
  if (s < 0)
    return;
  if (!optval || !optlen || !trap_valid_address(ctx, optval, optlen)) {
    fail(ctx, sb, A_EFAULT);
    return;
  }
  int v[2];
  unsigned int len = 4;
  v[0] = optlen >= 4 ? trap_get_long(ctx, optval) : optlen >= 2 ? trap_get_word(ctx, optval) : trap_get_byte(ctx, optval);
  v[1] = optlen >= 8 ? trap_get_long(ctx, optval + 4) : 0;
  sb->resultval = 0;

  if (level == SOL) {
    switch (optname) {
      case 0x0001: /* DEBUG */
      case 0x0010: /* DONTROUTE */
      case 0x0040: /* USELOOPBACK */
        return;
      case SO_EVENTMASK:
        set_mask(sb, s, v[0]);
        return;
      case SCE_NET_SO_SNDTIMEO:
      case SCE_NET_SO_RCVTIMEO: {
        Lock l;
        NetSock *n = find(s);
        if (n)
          (optname == SCE_NET_SO_SNDTIMEO ? n->sndtimeo : n->rcvtimeo) = (SceInt64)(uae_u32)v[0] * 1000000 + v[1];
        return;
      }
      case SCE_NET_SO_LINGER:
        len = 8;
        break;
    }
  } else if (raw_option(level, optname)) {
    len = optlen > 8 ? 8 : optlen;
    trap_get_bytes(ctx, v, optval, len);
  }
  int r = sceNetSetsockopt(s, level, optname, v, len);
  if (r < 0)
    fail(ctx, sb, neterr(r));
}

uae_u32 host_getsockopt(TrapContext *ctx, SB, uae_u32 sd, uae_u32 level, uae_u32 optname, uae_u32 optval, uae_u32 optlen)
{
  TRACE("host_getsockopt", 0, 0);
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  if (!trap_valid_address(ctx, optval, 4) || !trap_valid_address(ctx, optlen, 4))
    return fail(ctx, sb, A_EFAULT);
  uae_u32 room = trap_get_long(ctx, optlen);
  int v[2] = { 0, 0 };
  unsigned int len = 4;

  if (level == SOL && optname == SCE_NET_SO_ERROR) {
    v[0] = take_soerr(s);
  } else if (level == SOL && optname == SO_EVENTMASK) {
    Lock l;
    NetSock *n = find(s);
    v[0] = n ? n->mask : 0;
  } else if (level == SOL && (optname == SCE_NET_SO_SNDTIMEO || optname == SCE_NET_SO_RCVTIMEO)) {
    Lock l;
    NetSock *n = find(s);
    SceInt64 us = !n ? 0 : optname == SCE_NET_SO_SNDTIMEO ? n->sndtimeo : n->rcvtimeo;
    v[0] = (int)(us / 1000000);
    v[1] = (int)(us % 1000000);
    len = 8;
  } else {
    if (level == SOL && optname == SCE_NET_SO_LINGER)
      len = 8;
    int r = sceNetGetsockopt(s, level, optname, v, &len);
    if (r < 0)
      return fail(ctx, sb, neterr(r));
  }
  if (len > 8)
    len = 8;
  if (len > room)
    len = room;
  if (raw_option(level, optname)) {
    trap_put_bytes(ctx, v, optval, len);
  } else if (len < 4) {
    if (len == 2)
      trap_put_word(ctx, optval, v[0]);
    else if (len == 1)
      trap_put_byte(ctx, optval, v[0]);
  } else {
    trap_put_long(ctx, optval, v[0]);
    if (len == 8)
      trap_put_long(ctx, optval + 4, v[1]);
  }
  trap_put_long(ctx, optlen, len);
  return 0;
}

uae_u32 host_IoctlSocket(TrapContext *ctx, SB, uae_u32 sd, uae_u32 request, uae_u32 arg)
{
  TRACE("host_IoctlSocket", 0, 0);
  int s = native(ctx, sb, sd);
  if (s < 0)
    return -1;
  if (!trap_valid_address(ctx, arg, 4))
    return fail(ctx, sb, A_EFAULT);

  switch (request) {
    case 0x8004667E: { /* FIONBIO */
      bool nb = trap_get_long(ctx, arg) != 0;
      Lock l;
      NetSock *n = find(s);
      if (n)
        n->blocking = !nb;
      if (nb)
        sb->ftable[sd] &= ~SF_BLOCKING;
      else
        sb->ftable[sd] |= SF_BLOCKING;
      return 0;
    }
    case 0x4004667F: { /* FIONREAD */
      SceNetSockInfo info;
      memset(&info, 0, sizeof info);
      int r = sceNetGetSockInfo(s, &info, 1, 0);
      if (r < 0)
        return fail(ctx, sb, neterr(r));
      trap_put_long(ctx, arg, info.recv_queue_length);
      return 0;
    }
    case 0x40047307: /* SIOCATMARK */
      trap_put_long(ctx, arg, 0);
      return 0;
    case 0x8004667D: /* FIOASYNC */
    case 0x8004667C: /* FIOSETOWN */
      return 0;
    case 0x4004667B: /* FIOGETOWN */
      trap_put_long(ctx, arg, sb->ownertask);
      return 0;
  }
  write_log("bsdsocket: IoctlSocket %08x not supported\n", request);
  return fail(ctx, sb, A_EINVAL);
}

/* ---- WaitSelect ---- */

void host_WaitSelect(TrapContext *ctx, SB, uae_u32 nfds, uae_u32 readfds, uae_u32 writefds, uae_u32 exceptfds, uae_u32 timeout, uae_u32 sigmp)
{
  TRACE("host_WaitSelect", 0, 0);
  NetTask *t = sb->net;
  uae_u32 sets[3] = { readfds, writefds, exceptfds };
  uae_u32 wssigs = sigmp ? trap_get_long(ctx, sigmp) : 0;
  uae_u32 out[2][MAXWAIT / 32 * 4] = { { 0 } };
  int map[MAXWAIT], count = 0, r = 0;
  uae_u32 sigs = 0;

  if (nfds > (uae_u32)sb->dtablesize)
    nfds = sb->dtablesize;
  if (nfds > sizeof out[0] * 8)
    nfds = sizeof out[0] * 8;

  t->nitems = 0;
  for (uae_u32 i = 0; i < nfds; i++) {
    bool want[2];
    for (int k = 0; k < 2; k++)
      want[k] = sets[k] && (trap_get_long(ctx, sets[k] + i / 32 * 4) & (1u << (i & 31)));
    if (!want[0] && !want[1])
      continue;
    int s = getsock(ctx, sb, i + 1);
    if (s < 0) {
      fail(ctx, sb, A_EBADF);
      return;
    }
    if (t->nitems == MAXWAIT)
      break;
    map[t->nitems] = i;
    t->items[t->nitems].s = s;
    t->items[t->nitems].rd = want[0];
    t->items[t->nitems].wr = want[1];
    t->nitems++;
  }
  t->timeout = timeout
    ? (SceInt64)trap_get_long(ctx, timeout) * 1000000 + trap_get_long(ctx, timeout + 4) : -1;

  if (wssigs) {
    trap_call_add_dreg(ctx, 0, 0);
    trap_call_add_dreg(ctx, 1, wssigs);
    sigs = trap_call_lib(ctx, sb->sysbase, -0x132) & wssigs; /* SetSignal */
  }
  if (!sigs) {
    WaitItem first[MAXWAIT];
    memcpy(first, t->items, sizeof first);
    r = t->nitems ? wait_sockets(t->eid, t->items, t->nitems, 0, NULL) : 0;
    if (!r && t->timeout != 0) {
      memcpy(t->items, first, sizeof first);
      sigs = run_and_wait(ctx, sb, JOB_SELECT, wssigs);
      r = t->result;
    }
  }
  if (sigmp)
    trap_put_long(ctx, sigmp, sigs);
  if (sigs || r < 0)
    r = 0;

  if (r) {
    for (int i = 0; i < t->nitems; i++) {
      if (t->items[i].rd) {
        out[0][map[i] / 32] |= 1u << (map[i] & 31);
        count++;
      }
      if (t->items[i].wr) {
        out[1][map[i] / 32] |= 1u << (map[i] & 31);
        count++;
      }
    }
  }
  for (int k = 0; k < 3; k++)
    if (sets[k])
      for (uae_u32 i = 0; i < (nfds + 31) / 32; i++)
        trap_put_long(ctx, sets[k] + i * 4, k < 2 ? out[k][i] : 0);

  if (sigs & sb->eintrsigs & ~wssigs) {
    fail(ctx, sb, A_EINTR);
    return;
  }
  sb->resultval = count;
  bsdsocklib_seterrno(ctx, sb, 0);
}

/* ---- names ---- */

static uae_u32 own_address(void)
{
  SceNetCtlInfo info;
  struct in_addr a;
  memset(&info, 0, sizeof info);
  if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) < 0 || !inet_aton(info.ip_address, &a))
    return htonl(0x7f000001);
  return a.s_addr;
}

uae_u32 host_gethostid(void)
{
  return ntohl(own_address());
}

static void put_hostent(TrapContext *ctx, SB, const char *name, uae_u32 addr)
{
  uaecptr h = sb->hostent;
  trap_put_long(ctx, h, h + 36);
  trap_put_long(ctx, h + 4, h + 20);
  trap_put_long(ctx, h + 8, SCE_NET_AF_INET);
  trap_put_long(ctx, h + 12, 4);
  trap_put_long(ctx, h + 16, h + 24);
  trap_put_long(ctx, h + 20, 0);
  trap_put_long(ctx, h + 24, h + 32);
  trap_put_long(ctx, h + 28, 0);
  trap_put_long(ctx, h + 32, ntohl(addr));
  trap_put_bytes(ctx, name, h + 36, strlen(name) + 1);
}

/* addrtype -1: by name, else by address */
void host_gethostbynameaddr(TrapContext *ctx, SB, uae_u32 name, uae_u32 namelen, uae_s32 addrtype)
{
  TRACE("host_gethostbynameaddr", 0, 0);
  NetTask *t = sb->net;
  struct in_addr a;

  if (!trap_valid_address(ctx, name, 1)) {
    bsdsocklib_setherrno(ctx, sb, 3);
    return;
  }
  memset(t->name, 0, sizeof t->name);
  memset(&t->addr, 0, sizeof t->addr);
  t->herr = 0;
  if (addrtype == -1) {
    trap_get_string(ctx, t->name, name, sizeof t->name - 1);
    if (inet_aton(t->name, &a))
      t->addr.sin_addr.s_addr = a.s_addr;
    else if (!strcasecmp(t->name, "localhost"))
      t->addr.sin_addr.s_addr = htonl(0x7f000001);
    else if (!strcasecmp(t->name, HOST_NAME))
      t->addr.sin_addr.s_addr = own_address();
    else
      block_on(ctx, sb, JOB_NAME);
  } else {
    t->addr.sin_addr.s_addr = htonl(trap_get_long(ctx, name));
    block_on(ctx, sb, JOB_ADDR);
  }
  if (!t->herr)
    put_hostent(ctx, sb, t->name, t->addr.sin_addr.s_addr);
  bsdsocklib_setherrno(ctx, sb, t->herr);
}

static const struct { const char *name; int port; const char *proto; } services[] = {
  { "echo", 7, "tcp" }, { "discard", 9, "tcp" }, { "daytime", 13, "tcp" }, { "ftp-data", 20, "tcp" },
  { "ftp", 21, "tcp" }, { "ssh", 22, "tcp" }, { "telnet", 23, "tcp" }, { "smtp", 25, "tcp" },
  { "time", 37, "tcp" }, { "time", 37, "udp" }, { "whois", 43, "tcp" }, { "domain", 53, "udp" },
  { "domain", 53, "tcp" }, { "tftp", 69, "udp" }, { "gopher", 70, "tcp" }, { "finger", 79, "tcp" },
  { "http", 80, "tcp" }, { "www", 80, "tcp" }, { "pop3", 110, "tcp" }, { "auth", 113, "tcp" },
  { "ident", 113, "tcp" }, { "nntp", 119, "tcp" }, { "ntp", 123, "udp" }, { "imap", 143, "tcp" },
  { "imap2", 143, "tcp" }, { "irc", 194, "tcp" }, { "https", 443, "tcp" }, { "microsoft-ds", 445, "tcp" },
  { "smtps", 465, "tcp" }, { "syslog", 514, "udp" }, { "printer", 515, "tcp" }, { "submission", 587, "tcp" },
  { "rsync", 873, "tcp" }, { "imaps", 993, "tcp" }, { "pop3s", 995, "tcp" }, { "ircd", 6667, "tcp" },
};

static const struct { const char *name; int num; } protocols[] = {
  { "ip", 0 }, { "icmp", 1 }, { "igmp", 2 }, { "tcp", 6 }, { "udp", 17 },
};

void host_getservbynameport(TrapContext *ctx, SB, uae_u32 name, uae_u32 proto, uae_u32 type)
{
  TRACE("host_getservbynameport", 0, 0);
  char p[32] = "", n[64] = "";
  if (proto && trap_valid_address(ctx, proto, 1))
    trap_get_string(ctx, p, proto, sizeof p - 1);
  if (!type && trap_valid_address(ctx, name, 1))
    trap_get_string(ctx, n, name, sizeof n - 1);

  for (auto &e : services) {
    if ((p[0] && strcasecmp(p, e.proto)) || (type ? e.port != (int)(name & 0xffff) : strcasecmp(n, e.name)))
      continue;
    if (!sb->servent) {
      sb->serventsize = 64;
      sb->servent = uae_AllocMem(ctx, sb->serventsize, 0, sb->sysbase);
    }
    uaecptr a = sb->servent;
    if (!a) {
      bsdsocklib_seterrno(ctx, sb, A_ENOMEM);
      return;
    }
    trap_put_long(ctx, a, a + 20);
    trap_put_long(ctx, a + 4, a + 16);
    trap_put_long(ctx, a + 8, e.port);
    trap_put_long(ctx, a + 12, a + 48);
    trap_put_long(ctx, a + 16, 0);
    trap_put_bytes(ctx, e.name, a + 20, strlen(e.name) + 1);
    trap_put_bytes(ctx, e.proto, a + 48, strlen(e.proto) + 1);
    bsdsocklib_seterrno(ctx, sb, 0);
    return;
  }
  bsdsocklib_seterrno(ctx, sb, 2);
}

static void put_protoent(TrapContext *ctx, SB, const char *name, int num)
{
  for (auto &e : protocols) {
    if (name ? strcasecmp(name, e.name) : num != e.num)
      continue;
    if (!sb->protoent) {
      sb->protoentsize = 32;
      sb->protoent = uae_AllocMem(ctx, sb->protoentsize, 0, sb->sysbase);
    }
    uaecptr a = sb->protoent;
    if (!a) {
      bsdsocklib_seterrno(ctx, sb, A_ENOMEM);
      return;
    }
    trap_put_long(ctx, a, a + 16);
    trap_put_long(ctx, a + 4, a + 12);
    trap_put_long(ctx, a + 8, e.num);
    trap_put_long(ctx, a + 12, 0);
    trap_put_bytes(ctx, e.name, a + 16, strlen(e.name) + 1);
    bsdsocklib_seterrno(ctx, sb, 0);
    return;
  }
  bsdsocklib_seterrno(ctx, sb, 2);
}

void host_getprotobyname(TrapContext *ctx, SB, uae_u32 name)
{
  TRACE("host_getprotobyname", 0, 0);
  char n[32] = "";
  if (trap_valid_address(ctx, name, 1))
    trap_get_string(ctx, n, name, sizeof n - 1);
  put_protoent(ctx, sb, n, 0);
}

void host_getprotobynumber(TrapContext *ctx, SB, uae_u32 number)
{
  TRACE("host_getprotobynumber", 0, 0);
  put_protoent(ctx, sb, NULL, number);
}

uae_u32 host_Inet_NtoA(TrapContext *ctx, SB, uae_u32 in)
{
  TRACE("host_Inet_NtoA", 0, 0);
  char text[16];
  snprintf(text, sizeof text, "%u.%u.%u.%u", (unsigned)(in >> 24), (unsigned)(in >> 16) & 255, (unsigned)(in >> 8) & 255, (unsigned)in & 255);
  uaecptr buf = trap_get_areg(ctx, 6) + offsetof(struct UAEBSDBase, scratchbuf);
  trap_put_bytes(ctx, text, buf, strlen(text) + 1);
  return buf;
}

uae_u32 host_inet_addr(TrapContext *ctx, uae_u32 cp)
{
  TRACE("host_inet_addr", 0, 0);
  char text[64] = "";
  struct in_addr a;
  if (!trap_valid_address(ctx, cp, 1))
    return 0xffffffff;
  trap_get_string(ctx, text, cp, sizeof text - 1);
  return inet_aton(text, &a) ? ntohl(a.s_addr) : 0xffffffff;
}

uae_u32 host_gethostname(TrapContext *ctx, uae_u32 name, uae_u32 namelen)
{
  TRACE("host_gethostname", 0, 0);
  uae_u32 len = sizeof HOST_NAME;
  if (!namelen || !trap_valid_address(ctx, name, namelen))
    return -1;
  if (len > namelen)
    len = namelen;
  trap_put_bytes(ctx, HOST_NAME, name, len);
  return 0;
}

/* ---- setup ---- */

int host_sbinit(TrapContext *ctx, SB)
{
  TRACE("host_sbinit", 0, 0);
  sb->net = new NetTask();
  sb->net->eid = sceNetEpollCreate("uae4arm_task", 0);
  if (sb->net->eid < 0 || uae_sem_init(&sb->sem, 0, 0)) {
    write_log("bsdsocket: cannot set up task, %08x\n", sb->net->eid);
    delete sb->net;
    sb->net = NULL;
    return 0;
  }
  sb->hostentsize = 1024;
  sb->hostent = uae_AllocMem(ctx, sb->hostentsize, 0, sb->sysbase);
  if (!sb->hostent || uae_start_thread("bsdsocket", task_thread, sb, &sb->thread) == BAD_THREAD) {
    write_log("bsdsocket: cannot start thread\n");
    uae_sem_destroy(&sb->sem);
    sceNetEpollDestroy(sb->net->eid);
    delete sb->net;
    sb->net = NULL;
    return 0;
  }
  return 1;
}

void host_sbcleanup(SB)
{
  TRACE("host_sbcleanup", 0, 0);
  if (!sb || !sb->net)
    return;
  /* a reset can come in the middle of a call: abort first, then quit */
  sb->net->job = JOB_QUIT;
  sockabort(sb);
  uae_sem_post(&sb->sem);
  uae_wait_thread(sb->thread);
  uae_sem_destroy(&sb->sem);
  {
    Lock l;
    for (int i = 0; i < MAXSOCKS; i++) {
      if (socks[i].refs && socks[i].sb == sb) {
        socks[i].sb = NULL;
        socks[i].mask = socks[i].pending = 0;
      }
    }
  }
  for (int i = 0; i < sb->dtablesize; i++)
    if (sb->dtable[i] >= 0)
      drop_sock(sb->dtable[i]);
  sceNetEpollDestroy(sb->net->eid);
  delete sb->net;
  sb->net = NULL;
}

void host_sbreset(void)
{
  if (ev_run) {
    ev_run = false;
    wake_events();
    uae_wait_thread(ev_thread);
    sceNetEpollDestroy(ev_eid);
    ev_eid = -1;
  }
}

bool vita_net_start(void)
{
  static bool up;
  if (up)
    return true;
  if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) != SCE_SYSMODULE_LOADED)
    sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
  if (sceNetShowNetstat() == (int)SCE_NET_ERROR_ENOTINIT) {
    static uae_u8 memory[1024 * 1024] __attribute__((aligned(64)));
    SceNetInitParam p = { memory, sizeof memory, 0 };
    int r = sceNetInit(&p);
    if (r < 0) {
      write_log("bsdsocket: sceNetInit %08x\n", r);
      return false;
    }
  }
  sceNetCtlInit(); /* an error only means that it is up already */
  up = true;
  return true;
}

int init_socket_layer(void)
{
  if (!currprefs.socket_emu || !vita_net_start())
    return 0;
  if (!sem_queue && uae_sem_init(&sem_queue, 0, 1))
    return 0;
  return 1;
}

void locksigqueue(void)
{
  uae_sem_wait(&sem_queue);
}

void unlocksigqueue(void)
{
  uae_sem_post(&sem_queue);
}

#endif
