"""Generates src/viewer/app.ico: dark rounded tile with an orange isometric cube (PNG-in-ICO)."""
import math, struct, zlib, sys

def png(w, h, px):
    raw = b''.join(b'\x00' + bytes(px[y*w*4:(y+1)*w*4]) for y in range(h))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')

def inside_poly(x, y, pts):
    c = False
    for i in range(len(pts)):
        x1, y1 = pts[i]; x2, y2 = pts[(i + 1) % len(pts)]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1: c = not c
    return c

def render(S):
    ss = 4
    px = [0] * (S * S * 4)
    r = 0.22  # corner radius (fraction)
    cx, cy, k = 0.5, 0.53, 0.30
    top = (cx, cy - k); right = (cx + k * 0.87, cy - k * 0.5); left = (cx - k * 0.87, cy - k * 0.5)
    mid = (cx, cy); bl = (cx - k * 0.87, cy + k * 0.5); br = (cx + k * 0.87, cy + k * 0.5); bot = (cx, cy + k)
    faces = [([top, right, mid, left], (255, 178, 80)), ([left, mid, bot, bl], (236, 128, 34)), ([mid, right, br, bot], (180, 88, 22))]
    for y in range(S):
        for x in range(S):
            acc = [0, 0, 0, 0]
            for sy in range(ss):
                for sx in range(ss):
                    u = (x + (sx + .5) / ss) / S; v = (y + (sy + .5) / ss) / S
                    # rounded square
                    dx = max(abs(u - .5) - (.5 - r) + 0.0, 0); dy = max(abs(v - .5) - (.5 - r), 0)
                    if math.hypot(dx, dy) > r - 0.02: continue
                    col = (34 + int(18 * (1 - v)), 37 + int(18 * (1 - v)), 44 + int(20 * (1 - v)))
                    for pts, c in faces:
                        if inside_poly(u, v, pts): col = c
                    acc[0] += col[0]; acc[1] += col[1]; acc[2] += col[2]; acc[3] += 255
            n = ss * ss
            a = acc[3] / n
            i = (y * S + x) * 4
            if a > 0:
                px[i:i+4] = [int(acc[0] / (acc[3] / 255)), int(acc[1] / (acc[3] / 255)), int(acc[2] / (acc[3] / 255)), int(a)]
    return png(S, S, px)

sizes = [16, 24, 32, 48, 64, 256]
imgs = [render(s) for s in sizes]
out = struct.pack('<HHH', 0, 1, len(sizes))
off = 6 + 16 * len(sizes)
for s, d in zip(sizes, imgs):
    out += struct.pack('<BBBBHHII', s % 256, s % 256, 0, 0, 1, 32, len(d), off); off += len(d)
open(sys.argv[1], 'wb').write(out + b''.join(imgs))
open(sys.argv[2], 'wb').write(imgs[-1])
