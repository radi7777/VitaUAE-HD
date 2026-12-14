#!/usr/bin/env python3
"""Counterpart of nettest.c: 7001 echo (TCP, UDP), 7002 calls back on port 7100,
7003 sends 8 MB, 7004 receives 4 MB and checks it."""
import socket, threading, time

def pattern(n):
    return bytes((i * 7 + (i >> 8)) & 255 for i in range(n))

BIG = pattern(65536) * 128

def echo(c, a):
    while d := c.recv(65536):
        if d == b'later': time.sleep(.5)
        c.sendall(d)

def callback(c, a):
    with socket.create_connection((a[0], 7100), 5) as s:
        s.sendall(b'callback')
        time.sleep(1)

def source(c, a):
    c.sendall(BIG)

def sink(c, a):
    d = bytearray()
    while b := c.recv(65536): d += b
    c.sendall(b'OK' if d == BIG[:4 << 20] else b'NO')
    print('received', len(d), flush=True)

def serve(port, f):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('', port)); s.listen(5)
    def one(c, a):
        print(port, a, flush=True)
        with c:
            try: f(c, a)
            except OSError as e: print(port, e, flush=True)
    while True:
        threading.Thread(target=one, args=s.accept(), daemon=True).start()

for p, f in (7001, echo), (7002, callback), (7003, source), (7004, sink):
    threading.Thread(target=serve, args=(p, f), daemon=True).start()
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
u.bind(('', 7001))
while True:
    d, a = u.recvfrom(2048)
    print('udp', a, flush=True)
    u.sendto(d, a)
