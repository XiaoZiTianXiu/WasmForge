import math
import os
import sys
import time
import random
from flow.cmd import Cmd, Arg

#-------------------------------------------------------------------------------
def zzz_one():
    ts = os.get_terminal_size()
    w = ts.columns - 2
    h = ts.lines - 6

    p = " .,;:*+'`^%Mx$oR?"

    s0 = [[0.0] * w for x in range(h)]

    for n in range(160):
        st = time.perf_counter()
        if n > 100:
            s0[0] = [0.0] * w
        else:
            for i in range(w):
                if random.random() < 0.1:
                    r = random.random()
                    s0[0][i] = 0.0 if r >= 0.5 else 0.999

        for y in range(1, h):
            for x in range(1, w - 1):
                k  = s0[y - 1][x]
                k += s0[y - 1][x - 1]
                k += s0[y - 1][x + 1]
                k += s0[y - 0][x - 1]
                k += s0[y - 0][x + 1]
                s0[y][x] = k / 5.01

        bl = 0
        for s in range(2, h):
            sc = ""
            for t in s0[h - s]:
                i = int((t ** 1.0) * len(p))
                bl += 1 if i > 0 else 0
                sc += f"\x1b[9{(i % 6) + 1}m" + p[i]
            sys.stdout.write(sc + "\n")
        sys.stdout.write(f"\x1b[0m\x1b[{h - 2}A")

        if bl == 0:
            break

        tt = time.perf_counter() - st
        if tt < 0.03:
            time.sleep(0.03 - tt)

#-------------------------------------------------------------------------------
def zzz_two():
    ts = os.get_terminal_size()
    w = ts.columns - 1
    h = ts.lines - 5
    ft = 0.03
    p = "-.,:;xR+'^\"$^`*M|"
    m = 25
    for n in (*(x + 2 for x in range(m)), *range(m, 1, -1)):
        st = time.perf_counter()
        for sy in range(h):
            s = ""
            for sx in range(w):
                x = ((sx * (2.67 / w)) - 2.1)
                y = (((sy + 0.5) * (2.4 / h)) - 1.2)
                u = v = 0
                for i in range(n):
                    u2, v2 = (u * u, v * v)
                    if u2 + v2 > 3.2:
                        break
                    t = u2 - v2 + x
                    v = 2 * u * v + y
                    u = t
                if i >= n - 1:
                    s += " "
                else:
                    j = ((i * 2) % 14) + 1
                    s += f"\x1b[9{j & 7}m" + p[(i % len(p))]
            sys.stdout.write(s + "\n")
        sys.stdout.write(f"\x1b[0m\x1b[{h}A")
        if (et := ft - time.perf_counter() + st) > 0.0:
            time.sleep(et)

#-------------------------------------------------------------------------------
def zzz_three():
    ts = os.get_terminal_size()
    w = ts.columns - 2
    h = ts.lines - 5
    ft = 0.03
    p = " .,;:*+'`^%Mx$oR?"
    total = 200
    fin = fout = 40

    for n in range(total):
        st = time.perf_counter()
        t = n * 0.08
        fade = max(0.0, min(n / fin, 1.0, (total - 1 - n) / fout))
        for sy in range(h):
            row = []
            for sx in range(w):
                cx = sx * 8.0 / w
                cy = sy * 4.0 / h
                v  = math.sin(cx + t)
                v += math.sin(cy + t * 0.7)
                v += math.sin((cx + cy) / 2 + t * 1.1)
                v += math.sin(math.sqrt(cx * cx + cy * cy) + t * 0.9)
                v = (v / 8.0 + 0.5) * fade
                i = max(0, min(len(p) - 1, int(v * len(p))))
                row.append(" " if i == 0 else f"\x1b[9{(i % 6) + 1}m{p[i]}")
            sys.stdout.write("".join(row) + "\n")
        sys.stdout.write(f"\x1b[0m\x1b[{h}A")
        if n >= total - fout and fade <= 0.0:
            break
        if (et := ft - time.perf_counter() + st) > 0.0:
            time.sleep(et)

#-------------------------------------------------------------------------------
def zzz_four():
    ts = os.get_terminal_size()
    w = ts.columns - 2
    h = ts.lines - 5
    ft = 0.03
    p = " .,;:*+'`^%Mx$oR?"
    total = 200
    fin = fout = 40

    for n in range(total):
        st = time.perf_counter()
        t = n * 0.06
        fade = max(0.0, min(n / fin, 1.0, (total - 1 - n) / fout))
        zoom = (math.sin(t * 0.6) + 2.0) * 0.12
        cos_a = math.cos(t) * zoom
        sin_a = math.sin(t) * zoom
        cx0 = w * 0.5
        cy0 = h * 0.5
        for sy in range(h):
            row = []
            dy = sy - cy0
            for sx in range(w):
                dx = sx - cx0
                tx = dx * cos_a - dy * sin_a
                ty = dx * sin_a + dy * cos_a
                v = ((int(tx) ^ int(ty)) & 0xF) / 16.0 * fade
                i = max(0, min(len(p) - 1, int(v * len(p))))
                row.append(" " if i == 0 else f"\x1b[9{(i % 6) + 1}m{p[i]}")
            sys.stdout.write("".join(row) + "\n")
        sys.stdout.write(f"\x1b[0m\x1b[{h}A")
        if n >= total - fout and fade <= 0.0:
            break
        if (et := ft - time.perf_counter() + st) > 0.0:
            time.sleep(et)

#-------------------------------------------------------------------------------
def zzz_five():
    ts = os.get_terminal_size()
    w = ts.columns - 2
    h = ts.lines - 5
    ft = 0.03
    p = " .,;:*+'`^%Mx$oR?"
    total = 200
    fin = fout = 40
    aspect = 2.1
    r_max = min(w / 2.0, h * aspect / 2.0)

    for n in range(total):
        st = time.perf_counter()
        t = n * 0.05
        fade = max(0.0, min(n / fin, 1.0, (total - 1 - n) / fout))
        cx = w * 0.5 + math.sin(t * 0.31) * w * 0.12
        cy = h * 0.5 + math.sin(t * 0.19 + 1.3) * h * 0.12
        for sy in range(h):
            row = []
            dy = (sy - cy) * aspect
            for sx in range(w):
                dx = sx - cx
                r = math.sqrt(dx * dx + dy * dy)
                if r < 1.5:
                    row.append(" ")
                    continue
                a = math.atan2(dy, dx)
                flower = 1.0 + 0.2 * math.sin(a * 5 + t * 0.3)
                depth = math.log(max(r_max / r, 1.0)) * flower + t * 0.15
                v = (math.sin(depth * 3) + 1) * 0.5 * fade
                i = max(0, min(len(p) - 1, int(v * len(p))))
                if i == 0:
                    row.append(" ")
                else:
                    c = (int(a * 3 / math.pi + t * 0.1) % 6) + 1
                    row.append(f"\x1b[9{c}m{p[i]}")
            sys.stdout.write("".join(row) + "\n")
        sys.stdout.write(f"\x1b[0m\x1b[{h}A")
        if n >= total - fout and fade <= 0.0:
            break
        if (et := ft - time.perf_counter() + st) > 0.0:
            time.sleep(et)

#-------------------------------------------------------------------------------
class Zzz(Cmd):
    """ Take a break """

    time = Arg(-1, "seconds to snooze for")

    def main(self):
        try:
            random.seed(time.time())
            sys.stdout.write("\x1b[?25l")
            effects = [v for k, v in globals().items() if k.startswith("zzz_")]
            n = self.args.time
            (effects[n] if 0 <= n < len(effects) else random.choice(effects))()
        except KeyboardInterrupt:
            pass
        finally:
            sys.stdout.write("\x1b[?25h")
