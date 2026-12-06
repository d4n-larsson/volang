#!/usr/bin/env python3
"""Simulated players for the match lobby: each connects, asks to play, and plays its matches to the end
with random legal moves. Prints how many matches finished and whether any player was refused.

  python3 sim.py [--players N] [--port P] [--seed S]
"""
import argparse
import base64
import os
import random
import selectors
import signal
import socket
import struct
import sys
import time


class Player:
    def __init__(self, port, name):
        self.name, self.buf, self.heap, self.done = name, b"", 21, False
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=30)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(f"GET /play?name={name} HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                          f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        head = b""
        while b"\r\n\r\n" not in head:
            got = self.sock.recv(4096)
            if not got:
                break
            head += got
        line, _, self.buf = head.partition(b"\r\n\r\n")
        self.status = int(line.split()[1]) if line else 0
        self.sock.setblocking(False)

    def send(self, text):
        data, mask = text.encode(), os.urandom(4)
        head = bytes([0x81, 0x80 | len(data)]) if len(data) < 126 else bytes([0x81, 0x80 | 126]) + struct.pack(">H", len(data))
        self.sock.setblocking(True)
        self.sock.sendall(head + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(data)))
        self.sock.setblocking(False)

    def messages(self):
        try:
            got = self.sock.recv(65536)
        except BlockingIOError:
            return []
        if not got:
            self.done = True
            return []
        self.buf += got
        out = []
        while len(self.buf) >= 2:
            n, at = self.buf[1] & 127, 2
            if n == 126:
                if len(self.buf) < 4:
                    break
                n, at = struct.unpack(">H", self.buf[2:4])[0], 4
            if len(self.buf) < at + n:
                break
            op, payload, self.buf = self.buf[0] & 15, self.buf[at:at + n], self.buf[at + n:]
            if op == 1:
                out.append(payload.decode())
            elif op == 9:
                self.sock.setblocking(True)
                self.sock.sendall(bytes([0x8A, 0x80]) + b"\0\0\0\0")
                self.sock.setblocking(False)
        return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--players", type=int, default=500)
    ap.add_argument("--port", type=int, default=8093)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--timeout", type=float, default=120)
    ap.add_argument("--stop-after", type=float, default=0, help="SIGTERM to --pid after this many seconds, mid-match")
    ap.add_argument("--pid", type=int, default=0, help="the server's process (for --stop-after)")
    args = ap.parse_args()
    if args.stop_after and not args.pid:
        ap.error("--stop-after needs --pid (the server's process)")
    if args.stop_after:
        args.timeout = args.stop_after
    rng = random.Random(args.seed)
    players = [Player(args.port, f"p{i}") for i in range(args.players)]
    refused = sum(p.status != 101 for p in players)
    sel = selectors.DefaultSelector()
    for p in players:
        if p.status == 101:
            sel.register(p.sock, selectors.EVENT_READ, p)
            p.send("play")
    finished, played = set(), {p.name: 0 for p in players}
    end = time.time() + args.timeout
    while time.time() < end and len(finished) * 2 < args.players - refused:
        for key, _ in sel.select(timeout=1):
            p = key.data
            for m in p.messages():
                if m.startswith("start:"):
                    p.heap = 21
                elif " took " in m and " left, " in m:
                    p.heap = int(m.split(": ")[1].split()[0])
                if "lost:" in m:
                    finished.add(m)  # one line per match (names make it unique)
                    played[p.name] += 1
                if m.endswith(f" {p.name} to move"):
                    p.send(f"take {rng.randint(1, min(3, p.heap))}")
    if args.stop_after:  # the server stops while matches are being played; the players stay connected
        os.kill(args.pid, signal.SIGTERM)
        closed = 0
        for p in players:
            p.sock.setblocking(True)
            p.sock.settimeout(10)
            try:
                while p.sock.recv(65536):
                    pass
                closed += 1
            except OSError:
                pass
        print(f"players {args.players}, refused {refused}, matches finished {len(finished)}, closed by the stop {closed}")
        return 0 if refused == 0 and closed == len(players) else 1
    print(f"players {args.players}, refused {refused}, matches finished {len(finished)} of {(args.players - refused) // 2}")
    for p in players:
        p.sock.close()
    return 0 if refused == 0 and len(finished) * 2 == args.players - refused else 1


if __name__ == "__main__":
    sys.exit(main())
