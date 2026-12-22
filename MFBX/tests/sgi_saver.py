#!/usr/bin/env python3
"""sgi_saver.py [DISPLAY-NUMBER] : SGI's SCREEN-SAVER extension of a private test server, in both byte orders.

Speaks the X protocol itself, so it needs no client library.  It forces the screen saver on and off: not for a display in use."""
import socket
import struct
import sys


class X:
    def __init__(self, n, order):
        self.o, self.seq, self.ev = order, 0, []
        self.s = socket.socket(socket.AF_UNIX)
        self.s.settimeout(3)
        self.s.connect('/tmp/.X11-unix/X%d' % n)
        self.s.sendall(struct.pack(order + 'cxHHHHxx', b'l' if order == '<' else b'B', 11, 0, 0, 0))
        ok, _, _, _, more = struct.unpack(order + 'BBHHH', self.read(8))
        self.read(more * 4)
        assert ok == 1, 'no connection'

    def read(self, n):
        b = b''
        while len(b) < n:
            c = self.s.recv(n - len(b))
            assert c, 'closed'
            b += c
        return b

    def send(self, op, data, body=b''):
        body += bytes(-len(body) % 4)
        self.s.sendall(struct.pack(self.o + 'BBH', op, data, 1 + len(body) // 4) + body)
        self.seq += 1

    def reply(self):
        while True:
            b = self.read(32)
            if b[0] == 1:
                assert struct.unpack(self.o + 'H', b[2:4])[0] == self.seq, 'wrong sequence number'
                return b + self.read(4 * struct.unpack(self.o + 'I', b[4:8])[0])
            if b[0] == 0:
                return b
            self.ev.append(b)

    def sync(self):
        self.send(43, 0)                                        # GetInputFocus
        self.reply()

    def ext(self, name):
        self.send(98, 0, struct.pack(self.o + 'Hxx', len(name)) + name)
        b = self.reply()
        return b[8], b[9], b[10]

    def saver(self, minor, screen=None):
        self.send(self.op, minor, b'' if screen is None else struct.pack(self.o + 'I', screen))
        return self.reply()

    def events(self):
        self.sync()
        e, self.ev = [(b[0] - self.base, struct.unpack(self.o + 'I', b[4:8])[0]) for b in self.ev], []
        return e

    def force(self, on):
        self.send(115, on)                                      # ForceScreenSaver
        return self.events()


bad = 0


def t(what, got, want):
    global bad
    bad += got != want
    print('%-4s %s%s' % ('ok' if got == want else 'FAIL', what, '' if got == want else ': %r, not %r' % (got, want)))


n = int(sys.argv[1]) if len(sys.argv) > 1 else 96
for order in '<>':
    print('little-endian client' if order == '<' else 'big-endian client')
    a, b = X(n, order), X(n, order)
    for c in (a, b):
        there, c.op, c.base = c.ext(b'SCREEN-SAVER')
        assert there, 'the server has no SCREEN-SAVER extension'
    t('version', struct.unpack(order + 'HH', a.saver(0)[8:12]), (1, 0))
    t('no events before anyone registers', a.force(1) + a.force(0), [])
    t('register', a.saver(1, 0)[1], 1)
    t('a second saver is refused', b.saver(1, 0)[1], 0)
    t('a screen that does not exist', a.saver(1, 7)[1], 0)
    t('start', a.force(1), [(0, 0)])
    t('stop', a.force(0), [(1, 0)])
    t('someone else cannot unregister it', b.saver(2, 0)[1], 0)
    t('unregister', a.saver(2, 0)[1], 1)
    t('no more events', a.force(1) + a.force(0), [])
    a.force(1)
    t('registering while the screen is blank', a.saver(1, 0)[1], 1)
    t('... starts at once', a.events(), [(0, 0)])
    a.s.close()                                                 # the saver dies
    b.sync()
    t('after its death the next one may register', b.saver(1, 0)[1], 1)
    b.force(0)
    t('unknown request is an error', b.saver(9)[0], 0)
    b.saver(2, 0)
    b.s.close()
sys.exit(bool(bad))
