#!/usr/bin/env python3
"""Show the port's log from a Wii (needs sd:/fsa/netlog on the card). Waits for the game, and again
after it exits or crashes: keepalive probes notice a console that stopped without closing.
usage: wii_log.py wii-address"""
import socket, sys, time

while True:
    try:
        s = socket.create_connection((sys.argv[1], 4405), 3)
    except OSError:
        time.sleep(1)
        continue
    s.settimeout(None)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
    for option, value in ((socket.TCP_KEEPIDLE, 3), (socket.TCP_KEEPINTVL, 2), (socket.TCP_KEEPCNT, 3)):
        s.setsockopt(socket.IPPROTO_TCP, option, value)
    print("--- connected", flush=True)
    try:
        while data := s.recv(4096):
            sys.stdout.write(data.decode(errors="replace"))
            sys.stdout.flush()
    except OSError:
        pass
    print("--- gone", flush=True)
    s.close()
