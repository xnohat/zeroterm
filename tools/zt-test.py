#!/usr/bin/env python3
"""Off-screen test driver: runs zeroterm against a file "framebuffer" and a FIFO
keyboard, so nothing touches the real screen or keys.

    t = ZT(); t.type("ls\n"); t.shot("/tmp/a.png"); t.close()
"""
import os, struct, subprocess, tempfile, time

K = dict(ESC=1, BS=14, TAB=15, ENTER=28, CTRL=29, SHIFT=42, ALT=56, SPACE=57, UP=103, DOWN=108,
         LEFT=105, RIGHT=106, PGUP=104, PGDN=109, HOME=102, END=107, HELP=138)
ROWS = {2: "1234567890", 16: "qwertyuiop", 30: "asdfghjkl", 44: "zxcvbnm"}
CODE = {c: base + i for base, s in ROWS.items() for i, c in enumerate(s)}
SYM = {'!': 26, '@': 27, '#': 39, '$': 40, '%': 41, '^': 43, '&': 51, '*': 52, '(': 53, ')': 94,
       '~': 55, '`': 69, '_': 70, '-': 71, '+': 72, '=': 73, '[': 74, ']': 75, '{': 76, '}': 77,
       ';': 79, ':': 80, "'": 81, '"': 82, '<': 83, '>': 85, '\\': 86, '|': 89, ',': 90, '.': 91,
       '/': 92, '?': 93}


class ZT:
    def __init__(self, env=None, args=()):
        self.dir = tempfile.mkdtemp(prefix="zt-")
        self.fb = os.path.join(self.dir, "fb")
        self.fifo = os.path.join(self.dir, "kbd")
        os.mkfifo(self.fifo)
        e = dict(os.environ, ZEROTERM_FB=self.fb, ZEROTERM_INPUT=self.fifo,
                 HOME=self.dir, XDG_CONFIG_HOME=self.dir + "/cfg", XDG_DATA_HOME=self.dir + "/data",
                 SHELL="/bin/bash", PS1="$ ")
        e.update(env or {})
        exe = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "zeroterm")
        self.p = subprocess.Popen([exe, *args], env=e, cwd=os.path.dirname(exe))
        self.k = os.open(self.fifo, os.O_WRONLY)
        time.sleep(0.6)

    def ev(self, code, val):
        os.write(self.k, struct.pack("<qqHHi", 0, 0, 1, code, val) + struct.pack("<qqHHi", 0, 0, 0, 0, 0))

    def key(self, code, mods=(), wait=0.03):
        code = K.get(code, code)
        for m in mods: self.ev(K[m], 1)
        self.ev(code, 1); self.ev(code, 0)
        for m in mods: self.ev(K[m], 0)
        time.sleep(wait)

    def type(self, s, wait=0.4):
        for c in s:
            if c == "\n": self.key("ENTER", wait=0.01)
            elif c == " ": self.key("SPACE", wait=0.01)
            elif c in SYM: self.key(SYM[c], wait=0.01)
            elif c.lower() in CODE: self.key(CODE[c.lower()], ("SHIFT",) if c.isupper() else (), wait=0.01)
            else: raise ValueError(c)
        time.sleep(wait)

    def shot(self, path, scale=3):
        from PIL import Image
        raw = open(self.fb, "rb").read()
        im = Image.new("RGB", (320, 170))
        px = im.load()
        for i in range(320 * 170):
            v = raw[2 * i] | raw[2 * i + 1] << 8
            px[i % 320, i // 320] = ((v >> 11) << 3, (v >> 5 & 63) << 2, (v & 31) << 3)
        im.resize((320 * scale, 170 * scale), Image.NEAREST).save(path)

    def rss(self):
        for line in open("/proc/%d/status" % self.p.pid):
            if line.startswith(("VmRSS", "RssAnon")): print(line.strip())

    def close(self):
        os.close(self.k)
        self.p.terminate()
        try: self.p.wait(3)
        except Exception: self.p.kill()
