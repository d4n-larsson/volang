#!/usr/bin/env python3
"""Simulated players for the arena: each walks about and shoots at the nearest other player. Someone to
play against, and a check of the server: it prints how many frames a second each player was sent.

  python3 sim.py [--players N] [--seconds S] [--port P] [--seed S]     (--seconds 0: until Ctrl-C)
"""
import argparse
import base64
import json
import math
import os
import random
import selectors
import socket
import struct
import sys
import time

NAMES = ["ada", "bix", "cleo", "dot", "eli", "fern", "gus", "hal"]


class Player:
    def __init__(self, port, name, rng):
        self.name, self.rng, self.slot, self.full, self.closed = name, rng, -1, False, False
        self.frames, self.score, self.walk, self.until, self.said = 0, 0, 0, 0, 0
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(f"GET /play?name={name} HTTP/1.1\r\nHost: localhost:{port}\r\nUpgrade: websocket\r\n"
                          f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        head = b""
        while b"\r\n\r\n" not in head:
            got = self.sock.recv(4096)
            if not got:
                sys.exit("the server closed the connection")
            head += got
        line, _, self.buf = head.partition(b"\r\n\r\n")
        if line.split()[1] != b"101":
            sys.exit(f"refused: {line.splitlines()[0].decode()}")
        self.send(1, b"join")

    def send(self, op, data):
        mask = os.urandom(4)
        self.sock.sendall(bytes([0x80 | op, 0x80 | len(data)]) + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(data)))

    def receive(self):
        got = self.sock.recv(65536)
        if not got:
            self.closed = True
        self.buf += got
        while len(self.buf) >= 2:
            n, at = self.buf[1] & 127, 2
            if n == 126:
                if len(self.buf) < 4:
                    return
                n, at = struct.unpack(">H", self.buf[2:4])[0], 4
            if len(self.buf) < at + n:
                return
            op, data, self.buf = self.buf[0] & 15, self.buf[at:at + n], self.buf[at + n:]
            if op == 1:
                m = json.loads(data)
                if m["kind"] == "you":
                    self.slot = m["slot"]
                self.full = self.full or m["kind"] == "full"
            elif op == 2:
                self.frames += 1
                self.act(data)
            elif op == 8:
                self.closed = True
            elif op == 9:
                self.send(10, data)

    def act(self, frame):
        players = [struct.unpack_from(">BHHHBHB", frame, 5 + 11 * i) for i in range(frame[4])]
        me = next((p for p in players if p[0] == self.slot), None)
        if not me:
            return
        self.score, now = me[5], time.time()
        others = [p for p in players if p[0] != self.slot and p[4]]
        if now < self.said + 0.1:  # ten inputs a second, about as many as a person's
            return
        if now > self.until:
            self.walk, self.until = self.rng.choice([1, 2, 4, 8, 5, 6, 9, 10]), now + self.rng.uniform(0.3, 1.2)
        self.said, aim, fire = now, 0, 0
        if others:
            o = min(others, key=lambda p: math.dist(p[1:3], me[1:3]))
            aim = int((math.atan2(o[2] - me[2], o[1] - me[1]) + self.rng.gauss(0, 0.12)) / math.tau * 65536) & 65535
            fire = 16 if self.rng.random() < 0.5 else 0
        self.send(2, struct.pack(">BH", self.walk | fire, aim))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--players", type=int, default=3)
    ap.add_argument("--seconds", type=float, default=0)
    ap.add_argument("--port", type=int, default=8094)
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()
    rng = random.Random(args.seed)
    try:
        players = [Player(args.port, NAMES[i % len(NAMES)], rng) for i in range(args.players)]
    except ConnectionRefusedError:
        sys.exit(f"nothing listens on port {args.port}: start the server first")
    sel = selectors.DefaultSelector()
    for p in players:
        sel.register(p.sock, selectors.EVENT_READ, p)
    start = time.time()
    try:
        while (not args.seconds or time.time() - start < args.seconds) and sel.get_map():
            for key, _ in sel.select(timeout=0.5):
                p = key.data
                try:
                    p.receive()
                except OSError:
                    p.closed = True
                if p.closed or p.full:
                    sel.unregister(p.sock)
                    p.sock.close()
    except KeyboardInterrupt:
        pass
    took = time.time() - start
    for p in players:
        print(f"{p.name}: " + ("the arena was full" if p.full else f"{p.frames / took:.1f} frames a second, score {p.score}"))
    return 0 if all(p.full or (p.frames and not p.closed) for p in players) else 1


if __name__ == "__main__":
    sys.exit(main())
