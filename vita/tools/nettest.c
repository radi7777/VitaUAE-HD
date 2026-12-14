/* bsdsocket.library test, run from the Startup-Sequence of a test drive:
   nettest <ip of nettest_server.py> <host name to look up>
   Results go to the console and to SYS:result.txt. */
#include <exec/types.h>
#include <dos/dos.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <netdb.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/socket.h>

struct Library *SocketBase;
static BPTR log;
static int bad;
static char buf[65536];
static LONG err;

static void out(const char *f, ...)
{
  static char line[300];
  va_list a;
  va_start(a, f);
  vsnprintf(line, sizeof line, f, a);
  va_end(a);
  PutStr(line);
  Flush(Output());
  Write(log, line, strlen(line));
}

static void check(const char *what, int ok, LONG v)
{
  if (!ok)
    bad++;
  out("%-28s %s  (%ld, errno %ld)\n", what, ok ? "ok" : "FAILED", (long)v, (long)err);
}

static LONG ms(void)
{
  struct DateStamp d;
  DateStamp(&d);
  return d.ds_Minute * 60000 + d.ds_Tick * 20;
}

static void addr(struct sockaddr_in *a, ULONG ip, int port)
{
  memset(a, 0, sizeof *a);
  a->sin_len = sizeof *a;
  a->sin_family = AF_INET;
  a->sin_port = port;
  a->sin_addr.s_addr = ip;
}

static int conn(ULONG ip, int port)
{
  struct sockaddr_in a;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  addr(&a, ip, port);
  if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) {
    CloseSocket(s);
    return -1;
  }
  return s;
}

static int __attribute__((noinline)) run(int argc, char **argv)
{
  struct sockaddr_in a;
  struct hostent *h;
  struct timeval tv;
  fd_set rd, wr;
  LONG s, s2, r, t, n, v, l;
  ULONG ip, sig;

  if (argc < 3) { /* file system only: no network */
    log = Open("SYS:fs.txt", MODE_NEWFILE);
    for (n = 0; n < 400; n++) {
      static char line[40];
      sprintf(line, "line %ld\n", (long)n);
      if (Write(log, line, strlen(line)) != strlen(line))
        bad++;
    }
    Seek(log, 0, OFFSET_BEGINNING);
    n = Read(log, buf, sizeof buf);
    Close(log);
    log = Open("SYS:fs2.txt", MODE_NEWFILE);
    out("file system: read %ld, %d errors\n", (long)n, bad);
    Close(log);
    return 0;
  }
  log = Open("SYS:result.txt", MODE_NEWFILE);
  SocketBase = OpenLibrary("bsdsocket.library", 4);
  check("OpenLibrary", SocketBase != 0, (LONG)SocketBase);
  if (!SocketBase)
    return 20;
  {
    ULONG tags[] = { SBTM_SETVAL(SBTC_ERRNOLONGPTR), (ULONG)&err, TAG_DONE };
    SocketBaseTagList((struct TagItem *)tags);
  }
  ip = inet_addr(argv[1]);
  check("inet_addr", ip != 0xffffffff, ip);
  out("my address                   %s\n", Inet_NtoA(gethostid()));
  r = gethostname(buf, 64);
  check("gethostname", r == 0 && buf[0], r);

  h = gethostbyname(argv[2]);
  check("gethostbyname", h != 0, h ? *(LONG *)h->h_addr : 0);
  if (h)
    out("  %s = %s\n", h->h_name, Inet_NtoA(*(ULONG *)h->h_addr));
  t = ms();
  h = gethostbyname("does-not-exist.invalid");
  check("gethostbyname, unknown", h == 0, ms() - t);
  check("getservbyname", getservbyname("http", "tcp") && getservbyname("http", "tcp")->s_port == 80, 0);
  check("getprotobyname", getprotobyname("udp") && getprotobyname("udp")->p_proto == 17, 0);

  /* echo, blocking */
  s = conn(ip, 7001);
  check("connect", s >= 0, s);
  r = send(s, "hello", 5, 0);
  check("send", r == 5, r);
  r = recv(s, buf, 5, MSG_WAITALL);
  check("recv", r == 5 && !memcmp(buf, "hello", 5), r);
  l = sizeof a;
  r = getpeername(s, (struct sockaddr *)&a, &l);
  check("getpeername", r == 0 && a.sin_port == 7001 && a.sin_addr.s_addr == ip, a.sin_port);

  /* WaitSelect: timeout, data, signal */
  FD_ZERO(&rd); FD_SET(s, &rd);
  tv.tv_sec = 1; tv.tv_usec = 0;
  t = ms();
  r = WaitSelect(s + 1, &rd, 0, 0, &tv, 0);
  t = ms() - t;
  check("WaitSelect timeout 1 s", r == 0 && !FD_ISSET(s, &rd) && t > 900 && t < 1200, t);
  send(s, "later", 5, 0); /* the server answers this after 0.5 s */
  FD_ZERO(&rd); FD_SET(s, &rd);
  tv.tv_sec = 5;
  t = ms();
  r = WaitSelect(s + 1, &rd, 0, 0, &tv, 0);
  t = ms() - t;
  check("WaitSelect data", r == 1 && FD_ISSET(s, &rd) && t > 300 && t < 1500, t);
  v = -1;
  r = IoctlSocket(s, FIONREAD, (char *)&v);
  check("FIONREAD", r == 0 && v == 5, v);
  recv(s, buf, 5, MSG_WAITALL);
  Signal(FindTask(0), SIGBREAKF_CTRL_E);
  sig = SIGBREAKF_CTRL_E;
  FD_ZERO(&rd); FD_SET(s, &rd);
  r = WaitSelect(s + 1, &rd, 0, 0, &tv, &sig);
  check("WaitSelect signal", r == 0 && sig == SIGBREAKF_CTRL_E, sig);
  Signal(FindTask(0), SIGBREAKF_CTRL_C);
  r = recv(s, buf, 5, 0);
  check("recv, break", r == -1 && err == 4, r);
  SetSignal(0, SIGBREAKF_CTRL_C);

  /* non-blocking */
  v = 1;
  IoctlSocket(s, FIONBIO, (char *)&v);
  r = recv(s, buf, 5, 0);
  check("recv, non-blocking", r == -1 && err == 35, r);
  FD_ZERO(&wr); FD_SET(s, &wr);
  r = WaitSelect(s + 1, 0, &wr, 0, &tv, 0);
  check("WaitSelect write", r == 1 && FD_ISSET(s, &wr), r);

  /* events */
  {
    ULONG tags[] = { SBTM_SETVAL(SBTC_SIGEVENTMASK), SIGBREAKF_CTRL_F, TAG_DONE };
    SocketBaseTagList((struct TagItem *)tags);
    SetSignal(0, SIGBREAKF_CTRL_F);
    v = FD_READ | FD_CLOSE;
    r = setsockopt(s, SOL_SOCKET, SO_EVENTMASK, &v, 4);
    check("SO_EVENTMASK", r == 0, r);
    send(s, "event", 5, 0);
    tv.tv_sec = 3;
    sig = SIGBREAKF_CTRL_F;
    WaitSelect(0, 0, 0, 0, &tv, &sig);
    v = 0;
    r = GetSocketEvents((ULONG *)&v);
    check("event read", r == s && (v & FD_READ) && sig, v);
    recv(s, buf, 5, 0);
    shutdown(s, 1); /* the server hangs up */
    sig = SIGBREAKF_CTRL_F;
    WaitSelect(0, 0, 0, 0, &tv, &sig);
    v = 0;
    r = GetSocketEvents((ULONG *)&v);
    check("event close", r == s && (v & FD_CLOSE), v);
  }
  r = CloseSocket(s);
  check("CloseSocket", r == 0, r);

  t = ms();
  s = conn(ip, 7999);
  check("connect, refused", s == -1 && err == 61, ms() - t);

  /* non-blocking connect */
  s = socket(AF_INET, SOCK_STREAM, 0);
  v = 1;
  IoctlSocket(s, FIONBIO, (char *)&v);
  addr(&a, ip, 7001);
  r = connect(s, (struct sockaddr *)&a, sizeof a);
  check("connect, in progress", r == -1 && err == 36, r);
  FD_ZERO(&wr); FD_SET(s, &wr);
  tv.tv_sec = 5;
  r = WaitSelect(s + 1, 0, &wr, 0, &tv, 0);
  v = -1; l = 4;
  getsockopt(s, SOL_SOCKET, SO_ERROR, &v, &l);
  check("  connected", r == 1 && v == 0, v);
  CloseSocket(s);

  /* UDP */
  s = socket(AF_INET, SOCK_DGRAM, 0);
  addr(&a, ip, 7001);
  r = sendto(s, "datagram", 8, 0, (struct sockaddr *)&a, sizeof a);
  check("sendto", r == 8, r);
  l = sizeof a;
  memset(&a, 0, sizeof a);
  r = recvfrom(s, buf, 100, 0, (struct sockaddr *)&a, &l);
  check("recvfrom", r == 8 && a.sin_addr.s_addr == ip && a.sin_port == 7001, r);
  CloseSocket(s);

  /* server side: ask the Mac to call back */
  s = socket(AF_INET, SOCK_STREAM, 0);
  addr(&a, INADDR_ANY, 7100);
  r = bind(s, (struct sockaddr *)&a, sizeof a);
  if (!r)
    r = listen(s, 5);
  check("bind, listen", r == 0, r);
  s2 = conn(ip, 7002);
  l = sizeof a;
  r = accept(s, (struct sockaddr *)&a, &l);
  check("accept", r >= 0 && a.sin_addr.s_addr == ip, r);
  n = recv(r, buf, 8, MSG_WAITALL);
  check("recv from client", n == 8 && !memcmp(buf, "callback", 8), n);
  CloseSocket(r); CloseSocket(s2); CloseSocket(s);

  /* duplicates */
  s = conn(ip, 7001);
  s2 = Dup2Socket(s, -1);
  check("Dup2Socket", s2 >= 0 && s2 != s, s2);
  CloseSocket(s);
  send(s2, "again", 5, 0);
  r = recv(s2, buf, 5, MSG_WAITALL);
  check("  still open", r == 5, r);
  CloseSocket(s2);

  /* speed, with checksum of the received bytes */
  s = conn(ip, 7003);
  t = ms(); n = 0; v = 0;
  while ((r = recv(s, buf, sizeof buf, 0)) > 0) {
    for (l = 0; l < r; l++)
      if ((UBYTE)buf[l] != (UBYTE)((n + l) * 7 + ((n + l) >> 8)))
        v++;
    n += r;
  }
  t = ms() - t;
  check("receive 8 MB", n == 8 << 20 && v == 0, v);
  out("  %ld KB/s\n", (long)(n / 1024 * 1000 / (t ? t : 1)));
  CloseSocket(s);
  s = conn(ip, 7004);
  t = ms();
  for (n = 0; n < 4 << 20; n += r) {
    for (l = 0; l < sizeof buf; l++)
      buf[l] = (n + l) * 7 + ((n + l) >> 8);
    r = send(s, buf, sizeof buf, 0);
    if (r <= 0)
      break;
  }
  shutdown(s, 1);
  r = recv(s, buf, 2, MSG_WAITALL);
  t = ms() - t;
  check("send 4 MB", n == 4 << 20 && r == 2 && buf[0] == 'O', r);
  out("  %ld KB/s\n", (long)(n / 1024 * 1000 / (t ? t : 1)));
  CloseSocket(s);

  /* left open on purpose: closing the library must clean up */
  conn(ip, 7001);
  CloseLibrary(SocketBase);
  SocketBase = OpenLibrary("bsdsocket.library", 4);
  check("reopen", SocketBase != 0, (LONG)SocketBase);
  CloseLibrary(SocketBase);
  out("%s, %d failed\n", bad ? "ERRORS" : "ALL OK", bad);
  Close(log);
  return bad ? 20 : 0; /* ends a script */
}

/* the 4 KB stack of a shell is too small for printf and the C library */
static int c_argc, c_ret;
static char **c_argv;
static struct StackSwapStruct sss;

int main(int argc, char **argv)
{
  static ULONG stack[16384];
  c_argc = argc;
  c_argv = argv;
  sss.stk_Lower = stack;
  sss.stk_Upper = (ULONG)(stack + 16384);
  sss.stk_Pointer = stack + 16384;
  StackSwap(&sss);
  c_ret = run(c_argc, c_argv);
  StackSwap(&sss);
  return c_ret;
}
