"""The surface textures of the game, 1024x1024, in assets/textures/: ground, bark, birch, stone, rock,
ruins, the foliage cut-outs and the close-up details of weapons, hands and monsters.

Needs numpy, so it runs with Blender's Python (no scene involved):
Usage:  blender -b --factory-startup -P tools/gen_hd_textures.py [-- name...]

Sizes are fractions of the texture, never pixels. Sky, fog and pickup sprites are in gen_forest_textures.py.
"""
import math
import os
import struct
import sys
import zlib

import numpy as np

N = 1024
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "textures")
V, U = np.mgrid[0:N, 0:N] / N                       # V down the rows, U across


def png(name, rgb, alpha=None):
    a = np.ones((N, N)) * 255 if alpha is None else alpha * 255
    px = np.clip(np.dstack((rgb, a)) + 0.5, 0, 255).astype(np.uint8)
    raw = b"".join(b"\0" + row.tobytes() for row in px)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    with open(os.path.join(OUT, name + ".png"), "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
    print("  wrote", name, "mean", [int(v) for v in px[..., :3].reshape(-1, 3).mean(0)])


# ------------------------------------------------------- tileable fields ----

def noise(cx, cy, seed, u=U, v=V):
    """value noise with cx x cy cells across the tile, 0..1"""
    g = np.random.default_rng(seed).random((cy, cx))
    x, y = u * cx, v * cy
    xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - xi, y - yi
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    x0, x1, y0, y1 = xi % cx, (xi + 1) % cx, yi % cy, (yi + 1) % cy
    top = g[y0, x0] + (g[y0, x1] - g[y0, x0]) * fx
    bot = g[y1, x0] + (g[y1, x1] - g[y1, x0]) * fx
    return top + (bot - top) * fy


def fbm(cx, cy, seed, octaves=5, u=U, v=V):
    tot = sum(0.55 ** o * noise(cx << o, cy << o, seed + o * 31, u, v) for o in range(octaves))
    return tot / sum(0.55 ** o for o in range(octaves))


def voronoi(nx, ny, seed, u=U, v=V, squash=1.0):
    """distance to the nearest and second nearest of nx x ny scattered points, and a random value per cell"""
    g = np.random.default_rng(seed).random((ny, nx, 3))
    x, y = u * nx, v * ny
    xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
    d1, d2, tone = np.full(x.shape, 9.0), np.full(x.shape, 9.0), np.zeros(x.shape)
    for j in (-1, 0, 1):
        for i in (-1, 0, 1):
            p = g[(yi + j) % ny, (xi + i) % nx]
            d = np.hypot(x - (xi + i) - 0.15 - 0.7 * p[..., 0], (y - (yi + j) - p[..., 1]) * squash)
            near = d < d1
            d2 = np.where(near, d1, np.minimum(d2, d))
            tone = np.where(near, p[..., 2], tone)
            d1 = np.minimum(d1, d)
    return d1, d2, tone


def sstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    a, b = np.asarray(a, float), np.asarray(b, float)
    return a + (b - a) * np.asarray(t)[..., None]


def relief(h, k, lo=0.45, hi=1.6):
    """light from the upper left on a height field, plus darkness in the hollows"""
    s = max(1, N // 512)
    slope = (np.roll(h, -s, 1) - np.roll(h, s, 1)) + 0.7 * (np.roll(h, -s, 0) - np.roll(h, s, 0))
    wide = sum(np.roll(np.roll(h, a * 9, 0), b * 9, 1) for a in (-1, 0, 1) for b in (-1, 0, 1)) / 9
    return np.clip(1 + k * slope + 0.6 * (h - wide), lo, hi)


def level(rgb, mean):
    """brings the average brightness to what the models' colours were made for"""
    return rgb * (mean / rgb.mean())


# ------------------------------------------------------------- stamps ----

class Canvas:
    """colour, height and coverage; shapes are stamped with soft edges, wrapping around when tiling"""

    def __init__(self, rgb=None, h=None, wrap=True):
        self.c = np.zeros((N, N, 3)) if rgb is None else rgb
        self.h = np.zeros((N, N)) if h is None else h
        self.a = np.zeros((N, N))
        self.wrap = wrap

    def blade(self, p0, p1, w, col, shape="needle", bend=0.0, height=0.3, rib=0.25, veins=0, serr=0, shadow=0.0):
        """from p0 to p1 (fractions of the tile), half width w; a lit half, a shaded half, a midrib"""
        x0, y0, x1, y1 = p0[0] * N, p0[1] * N, p1[0] * N, p1[1] * N
        dx, dy = x1 - x0, y1 - y0
        ln = math.hypot(dx, dy)
        if ln < 1:
            return
        dx, dy = dx / ln, dy / ln
        wpx, bpx = max(w * N, 0.7), bend * N
        m = wpx + abs(bpx) + 8
        xs = np.arange(int(min(x0, x1) - m), int(max(x0, x1) + m) + 1)
        ys = np.arange(int(min(y0, y1) - m), int(max(y0, y1) + m) + 1)
        if not self.wrap:
            xs, ys = xs[(xs >= 0) & (xs < N)], ys[(ys >= 0) & (ys < N)]
        if not len(xs) or not len(ys):
            return
        X, Y = np.meshgrid(xs - x0, ys - y0)
        t = (X * dx + Y * dy) / ln
        s = (Y * dx - X * dy) - bpx * 4 * np.clip(t, 0, 1) * (1 - np.clip(t, 0, 1))
        tc = np.clip(t, 0, 1)
        if shape == "leaf":                                             # pointed oval
            half = wpx * np.sin(np.pi * tc ** 0.8) ** 0.75
        elif shape == "needle":
            half = wpx * (1 - tc ** 2.5) * np.minimum(1, 0.5 + tc * 3)
        else:                                                           # twig: round ends
            half = np.full(t.shape, wpx) * (1 - 0.4 * tc)
        if serr:
            half = half * (1 - 0.14 * np.abs((tc * serr) % 1 - 0.5) * 2)
        cover = np.clip(half - np.abs(s) + 0.5, 0, 1) * np.clip((t * ln + 1), 0, 1) * np.clip((1 - t) * ln + 1, 0, 1)
        across = s / np.maximum(half, 0.5)
        shade = 1.0 + 0.20 * np.tanh(-across * 4) - 0.22 * across * across
        shade *= 1 + rib * np.exp(-(s / (wpx * 0.09 + 0.8)) ** 2)        # midrib
        if veins:
            ridge = np.abs((tc * veins - np.abs(across) * 0.9) % 1 - 0.5) * 2
            shade *= 1 + 0.14 * sstep(0.82, 1.0, ridge) * (np.abs(across) < 0.85)
        ix, iy = np.ix_(ys % N, xs % N)
        if shadow:
            off = int(N * 0.004) + 1
            sx, sy = np.ix_((ys + off) % N, (xs + off) % N)
            self.c[sx, sy] *= (1 - shadow * cover)[..., None]
        col = np.asarray(col, float)
        self.c[ix, iy] = self.c[ix, iy] * (1 - cover[..., None]) + (col * shade[..., None]) * cover[..., None]
        self.h[ix, iy] = np.maximum(self.h[ix, iy], cover * height * (1 - 0.5 * across * across))
        self.a[ix, iy] = np.maximum(self.a[ix, iy], cover)


def leaves_of_the_ground(c, rnd, n, size, cols):
    for _ in range(n):
        p = rnd.random(2)
        a, ln = rnd.uniform(0, math.tau), size * rnd.uniform(0.7, 1.3)
        q = p + (math.cos(a) * ln, math.sin(a) * ln)
        col = np.array(cols[rnd.integers(len(cols))]) * rnd.uniform(0.6, 1.1)
        c.blade(p - (q - p) * 0.15, p, 0.0016, col * 0.6, "twig", height=0.4, shadow=0.25)     # stalk
        c.blade(p, q, ln * rnd.uniform(0.22, 0.36), col, "leaf", rnd.uniform(-0.01, 0.01), rnd.uniform(0.35, 0.8),
                veins=rnd.integers(5, 9), serr=int(rnd.integers(0, 2)) * 14, shadow=0.45)


# ------------------------------------------------------------ surfaces ----

def ground():
    rnd = np.random.default_rng(7)
    soil, grit = fbm(5, 5, 11, 7), noise(320, 320, 12)
    h = 0.35 * soil + 0.12 * grit + 0.10 * noise(128, 128, 13)
    c = Canvas(mix((30, 23, 17), (90, 74, 54), sstep(0.25, 0.8, soil)) * (0.75 + 0.5 * grit)[..., None], h)
    for _ in range(2600):                                       # grit and small stones
        p, a = rnd.random(2), rnd.uniform(0, math.tau)
        r = rnd.uniform(0.0018, 0.006)
        col = np.array([(96, 88, 76), (60, 54, 48), (120, 112, 98)][rnd.integers(3)])
        c.blade(p, p + (math.cos(a) * r * 2.4, math.sin(a) * r * 2.4), r, col, "leaf", height=0.45, rib=0, shadow=0.4)
    for _ in range(1500):                                       # rotten needles
        p, a = rnd.random(2), rnd.uniform(0, math.tau)
        col = np.array([(110, 78, 40), (86, 58, 32), (128, 100, 56)][rnd.integers(3)])
        c.blade(p, p + (math.cos(a) * 0.045, math.sin(a) * 0.045), 0.0012, col, height=0.3, shadow=0.2)
    brown = [(90, 64, 40), (70, 50, 32), (108, 86, 48), (58, 44, 36), (80, 76, 46), (100, 68, 38)]
    leaves_of_the_ground(c, rnd, 300, 0.068, brown)
    for _ in range(70):                                         # twigs with a side shoot
        p, a = rnd.random(2), rnd.uniform(0, math.tau)
        d = np.array((math.cos(a), math.sin(a)))
        q = p + d * rnd.uniform(0.07, 0.18)
        c.blade(p, q, 0.0035, (74, 54, 36), "twig", rnd.uniform(-0.012, 0.012), 0.9, rib=0.5, shadow=0.5)
        m = p + (q - p) * rnd.uniform(0.3, 0.7)
        c.blade(m, m + (math.cos(a + 0.8) * 0.05, math.sin(a + 0.8) * 0.05), 0.002, (66, 48, 32), "twig", height=0.8,
                shadow=0.35)
    moss = sstep(0.56, 0.70, fbm(4, 4, 23, 6))
    fuzz = noise(220, 220, 24) * 0.6 + noise(440, 440, 25) * 0.4
    k = moss * sstep(0.25, 0.6, fuzz + moss * 0.4)
    rgb = mix(c.c, mix((28, 48, 18), (96, 120, 46), fuzz), k * 0.92)
    png("ground", level(rgb * relief(c.h + 0.3 * k * fuzz, 1.6)[..., None], 55))


def bark():
    """furrowed conifer bark: tall plates split by deep winding cracks, thin scales, lichen"""
    u = U + (fbm(3, 4, 42) - 0.5) * 0.17 + (noise(40, 24, 46) - 0.5) * 0.012
    v = V + (fbm(3, 4, 43) - 0.5) * 0.22 + (noise(30, 40, 47) - 0.5) * 0.014
    d1, d2, tone = voronoi(10, 3, 41, u, v, 0.7)
    ridge = sstep(0.0, 0.36, d2 - d1)
    scale = (fbm(6, 30, 45, 4, u, v) * 7) % 1                   # flakes peeling off the plates
    fine, grain = fbm(64, 40, 44, 4), noise(300, 70, 48)
    hair = sstep(0.46, 0.50, fbm(14, 70, 49, 3)) * (1 - sstep(0.50, 0.54, fbm(14, 70, 49, 3)))
    h = ridge * (0.62 + 0.22 * scale + 0.5 * (fine - 0.5) + 0.18 * (grain - 0.5) - 0.16 * hair)
    plate = mix((98, 80, 66), (134, 122, 108), tone * 0.7 + 0.6 * (fbm(24, 12, 50) - 0.5) + 0.15)
    c = mix((44, 35, 29), plate, sstep(0.04, 0.55, h)) * (0.70 + 0.5 * fine + 0.3 * (grain - 0.5))[..., None]
    lich = sstep(0.60, 0.72, fbm(5, 5, 53, 6)) * sstep(0.3, 0.7, h)
    speck = sstep(0.45, 0.62, fbm(90, 90, 54, 3))
    c = mix(c, mix((96, 116, 82), (158, 170, 132), noise(200, 200, 55)), lich * speck)
    png("bark", level(c * relief(h, 2.6)[..., None], 57))


def birch():
    """grey-white paper bark: horizontal lenticels, dark eyes where boughs were, peeling strips"""
    rnd = np.random.default_rng(607)
    paper = fbm(3, 96, 619, 4)                                  # thin layers across
    blot = fbm(4, 4, 601, 6)
    c = mix((190, 186, 172), (234, 231, 218), blot) * (0.82 + 0.36 * paper + 0.10 * (noise(360, 360, 602) - 0.5))[..., None]
    peel = sstep(0.57, 0.70, fbm(3, 14, 613, 5))
    c = mix(c, (176, 146, 118), peel * 0.75)
    c = mix(c, (130, 128, 120), sstep(0.60, 0.80, fbm(6, 8, 603, 6)) * 0.55)
    can = Canvas(c, 0.25 * paper + 0.12 * peel)
    for _ in range(420):                                        # lenticels, a pale lip under each
        x, y = rnd.random(2)
        ln, w = rnd.choice((0.015, 0.025, 0.035, 0.06, 0.11)), rnd.uniform(0.0016, 0.0045)
        col = np.array([(58, 50, 44), (96, 86, 74), (40, 36, 34)][rnd.integers(3)])
        can.blade((x, y + w * 1.3), (x + ln, y + w * 1.3), w * 0.8, (240, 236, 224), "leaf", height=0.5, rib=0)
        can.blade((x, y), (x + ln, y), w, col, "leaf", rnd.uniform(-0.002, 0.002), 0.1, rib=-0.3)
    for _ in range(3):                                          # eyes
        x, y, w = rnd.random(), rnd.random(), rnd.uniform(0.045, 0.085)
        for s in (-1, 1):
            can.blade((x, y - w * 0.22), (x + s * w, y + w * 0.34), w * 0.10, (36, 30, 27), "needle", -s * w * 0.12)
            for k in range(3):
                can.blade((x, y - w * 0.05 * k), (x + s * w * (0.7 - 0.15 * k), y + w * (0.20 - 0.1 * k)),
                          0.004, (62, 52, 44), "needle", -s * 0.008)
        can.blade((x - w * 0.3, y + w * 0.12), (x + w * 0.3, y + w * 0.12), w * 0.17, (44, 34, 28), "leaf", rib=0)
    broken = sstep(0.60, 0.68, fbm(8, 5, 631, 5))
    rough = fbm(30, 90, 632, 4)
    rgb = mix(can.c, mix((28, 24, 22), (96, 82, 68), rough), broken * sstep(0.3, 0.6, rough + broken * 0.3))
    png("birch", level(rgb * relief(can.h + broken * (rough - 0.4), 1.4, 0.6, 1.35)[..., None], 176))


def rocky(seed, base, dark, facets):
    """granular stone: relief, pits, veins of cracks, lichen rosettes, moss in the low parts"""
    big, mid, grain = fbm(4, 4, seed, 7), fbm(24, 24, seed + 1, 5), noise(384, 384, seed + 2)
    warp_u, warp_v = U + (fbm(5, 5, seed + 3) - 0.5) * 0.22, V + (fbm(5, 5, seed + 4) - 0.5) * 0.22
    d1, d2, tone = voronoi(facets, facets, seed + 5, warp_u, warp_v)
    crack = (1 - sstep(0.0, 0.045, d2 - d1)) * sstep(0.42, 0.6, fbm(6, 6, seed + 6))
    pit = sstep(0.70, 0.80, noise(150, 150, seed + 7))
    h = 0.75 * big + 0.28 * mid + 0.05 * grain + 0.10 * tone - 0.30 * crack - 0.08 * pit
    c = mix(dark, base, sstep(0.25, 0.75, 0.55 * big + 0.45 * mid + 0.25 * (tone - 0.5)))
    speck = noise(520, 520, seed + 8)
    c = c * (0.86 + 0.28 * grain + 0.45 * sstep(0.80, 0.95, speck) - 0.3 * sstep(0.80, 0.95, 1 - speck))[..., None]
    c = mix(c, (24, 22, 20), crack * 0.8)
    r1, _, rt = voronoi(9, 9, seed + 9, warp_u + (mid - 0.5) * 0.09, warp_v + (noise(40, 40, seed + 10) - 0.5) * 0.05)
    lichen = (1 - sstep(0.25, 0.42, r1 + (fbm(48, 48, seed + 11, 3) - 0.5) * 0.5)) * (rt > 0.74)
    c = mix(c, mix((128, 138, 104), (182, 186, 152), noise(180, 180, seed + 12)), lichen * 0.85)
    moss = sstep(0.55, 0.72, fbm(3, 3, seed + 13, 6)) * sstep(0.62, 0.40, big)
    fuzz = noise(240, 240, seed + 14)
    k = moss * sstep(0.2, 0.55, fuzz + moss * 0.3)
    c = mix(c, mix((34, 52, 24), (94, 116, 50), fuzz), k)
    return c, h + 0.12 * k * fuzz


def stone():
    c, h = rocky(61, (124, 122, 114), (62, 63, 60), 4)
    png("stone", level(c * relief(h, 2.2)[..., None], 90))


def rock():
    c, h = rocky(131, (100, 97, 92), (38, 38, 42), 5)
    png("rock", level(c * relief(h, 3.0)[..., None], 66))


def ruin():
    """irregular masonry: chipped blocks, recessed mortar, moss in the joints"""
    rnd = np.random.default_rng(72)
    c, h = rocky(71, (132, 126, 112), (72, 68, 62), 3)
    rows = 6
    u = U + (fbm(12, 12, 73, 4) - 0.5) * 0.03
    v = V + (fbm(12, 12, 74, 4) - 0.5) * 0.03
    row = np.floor(v * rows).astype(int) % rows
    fy = (v * rows) % 1
    edge, tone = np.zeros((N, N)), np.zeros((N, N))
    for r in range(rows):
        cuts = [rnd.uniform(0, 0.15)]
        while cuts[-1] < cuts[0] + 1 - 0.3:
            cuts.append(cuts[-1] + rnd.uniform(0.16, 0.31))
        cuts.append(cuts[0] + 1)
        where = row == r
        x = (u[where] - cuts[0]) % 1 + cuts[0]
        k = np.searchsorted(cuts, x, "right") - 1
        lo, hi = np.array(cuts)[k], np.array(cuts)[k + 1]
        edge[where] = np.minimum(np.minimum(x - lo, hi - x), np.minimum(fy[where], 1 - fy[where]) / rows)
        tone[where] = rnd.random(len(cuts))[k]
    block = sstep(0.004, 0.022, edge + (fbm(48, 48, 75, 3) - 0.5) * 0.016)
    h = 0.4 * h + 0.55 * block * (0.8 + 0.4 * tone)
    c = c * (0.75 + 0.5 * tone)[..., None]
    mortar = mix((30, 28, 24), (84, 78, 66), noise(300, 300, 76))
    c = mix(mortar, c, block)
    moss = (1 - sstep(0.0, 0.05, edge)) * sstep(0.45, 0.65, fbm(4, 4, 77, 6))
    fuzz = noise(240, 240, 78)
    c = mix(c, mix((34, 54, 22), (100, 122, 50), fuzz), moss * sstep(0.2, 0.6, fuzz + moss * 0.4))
    png("ruin", level(c * relief(h, 2.0)[..., None], 80))


def flagstone():
    """church floor: worn square slabs in staggered rows, dust and dirt in the joints, a few cracked"""
    rnd = np.random.default_rng(171)
    c, h = rocky(171, (138, 132, 122), (88, 84, 78), 3)
    grey = c.mean(axis=2, keepdims=True)
    c = grey * np.array((1.03, 1.0, 0.95)) * 0.85 + c * 0.15                        # indoors: no green
    n = 4
    row = np.floor(V * n).astype(int) % n
    x = (U * n + (row % 2) * 0.5) % n
    k, fx, fy = np.floor(x).astype(int) % n, x % 1, (V * n) % 1
    edge = np.minimum(np.minimum(fx, 1 - fx), np.minimum(fy, 1 - fy)) / n
    tone = rnd.random((n, n))[row, k]
    slab = sstep(0.002, 0.009, edge + (fbm(40, 40, 175, 3) - 0.5) * 0.007)
    c = c * (0.72 + 0.5 * tone)[..., None]
    c = mix(mix((22, 20, 18), (52, 47, 40), noise(300, 300, 176)), c, slab)
    c = mix(c, (74, 66, 54), sstep(0.5, 0.75, fbm(5, 5, 177, 6)) * 0.45)            # dust
    png("flagstone", level(c * relief(0.35 * h + 0.5 * slab * (0.85 + 0.3 * tone), 1.8)[..., None], 84))


# ------------------------------------------------------------- foliage ----
# Cut-outs: row 0 is where the sprig grows from, the last row its tip.

WOOD = (84, 62, 42)


def cutout(name, c, fill):
    """the transparent pixels keep the plant's own colour, or filtering would give it a black rim"""
    rgb = np.where(c.a[..., None] > 0.02, c.c / np.maximum(c.a, 0.02)[..., None], np.asarray(fill, float))
    png(name, rgb, np.clip(c.a * 1.25, 0, 1))


def needle_twig(c, rnd, p0, p1, length, spread, cols, aspect=1.0, width=0.0024, step=0.0062):
    """a twig combed with needles on both sides, pointing forwards; aspect: texture width / height in the world"""
    p0, p1 = np.array(p0), np.array(p1)
    d = (p1 - p0) * (aspect, 1)
    n, ang = max(2, int(math.hypot(*d) / step)), math.atan2(d[1], d[0])
    c.blade(p0, p1, 0.0042, WOOD, "twig", height=0.2)
    for i in range(n + 1):
        t = i / n
        at = p0 + (p1 - p0) * t
        for side in (-1, 1):
            q = ang + side * rnd.uniform(spread * 0.55, spread * 1.25)
            ln = length * rnd.uniform(0.7, 1.15) * (1 - 0.35 * t)
            end = at + (math.cos(q) * ln / aspect, math.sin(q) * ln)
            col = np.array(cols[rnd.integers(len(cols))]) * rnd.uniform(0.72, 1.12) * (0.82 + 0.3 * t)
            c.blade(at, end, width, col, "needle", rnd.uniform(-0.004, 0.004), rib=0.45)


def fir():
    """a flat fir bough seen from above"""
    rnd = np.random.default_rng(701)
    cols = [(62, 102, 76), (80, 124, 86), (50, 88, 70), (100, 140, 88)]
    c = Canvas(wrap=False)
    for i in range(17):
        t = i / 17
        y = 0.02 + t * 0.80
        reach = 0.44 * (1 - 0.72 * t)
        for side in (-1, 1):
            end = (0.5 + side * reach * rnd.uniform(0.8, 1.0), y + reach * 0.57 * rnd.uniform(0.45, 0.7))
            needle_twig(c, rnd, (0.5, y + rnd.uniform(-0.012, 0.012)), end, 0.048, 0.85, cols, 0.57)
    needle_twig(c, rnd, (0.5, 0.0), (0.5, 0.94), 0.052, 0.75, cols, 0.57)
    cutout("fir", c, (66, 104, 76))


def pine():
    """a pine shoot: bunches of long thin needles fanning towards the tip"""
    rnd = np.random.default_rng(711)
    cols = [(84, 120, 72), (108, 142, 78), (66, 100, 64), (132, 150, 82)]
    c = Canvas(wrap=False)
    for i in range(30):
        t = i / 29
        at = np.array((0.5 + rnd.uniform(-0.085, 0.085) * t, 0.02 + t * 0.58))
        for _ in range(24):
            q = math.pi / 2 + rnd.uniform(-1.35, 1.35)
            ln = rnd.uniform(0.18, 0.36)
            end = np.clip(at + (math.cos(q) * ln, math.sin(q) * ln), 0.012, 0.988)
            col = np.array(cols[rnd.integers(len(cols))]) * rnd.uniform(0.65, 1.15)
            c.blade(at, end, 0.0028, col, "needle", rnd.uniform(-0.012, 0.012), rib=0.4)
    c.blade((0.5, 0.0), (0.5, 0.66), 0.012, WOOD, "twig", rib=0.3)
    for i in range(60):                                         # scars of fallen needles
        y = rnd.uniform(0, 0.45)
        c.blade((0.49, y), (0.51, y + 0.006), 0.002, (150, 112, 70), "leaf", rib=0)
    cutout("pine", c, (88, 120, 72))


def willow():
    """withered hanging strands set with narrow leaves; the card is four times as long as it is wide"""
    rnd = np.random.default_rng(721)
    cols = [(132, 140, 78), (154, 144, 74), (104, 126, 70), (150, 118, 66)]
    c = Canvas(wrap=False)
    for x0, long in ((0.5, 1.0), (0.24, 0.74), (0.76, 0.86)):
        last = np.array((0.5, 0.0))
        for i in range(1, 25):
            t = i / 24
            x = 0.5 + (x0 - 0.5) * min(1, t * 4) + 0.055 * math.sin(t * 7 + x0 * 20)
            at = np.array((x, t * long * 0.93))
            c.blade(last, at, 0.0085, WOOD, "twig", height=0.2)
            for side in (-1, 1):
                q = math.pi / 2 + side * rnd.uniform(0.25, 0.75)
                ln = rnd.uniform(0.05, 0.085) * (1 - 0.3 * t)          # in heights of the card
                end = at + (math.cos(q) * ln * 3.6, math.sin(q) * ln)
                col = np.array(cols[rnd.integers(len(cols))]) * rnd.uniform(0.7, 1.1)
                c.blade(at, end, rnd.uniform(0.024, 0.036), col, "leaf", rnd.uniform(-0.015, 0.015), veins=9, rib=0.45)
            last = at
    cutout("willow", c, (126, 130, 74))


def leaf():
    """atlas of the grass and bushes, grey (the vertices carry the colour):
    u 0-0.25 a blade of grass, 0.25-0.75 a broad leaf, 0.75-1 plain white"""
    c = Canvas(wrap=False)
    # grass: parallel veins and a keel
    across = (U - 0.125) / 0.125
    lines = 0.5 + 0.5 * np.cos(across * math.pi * 11 + (noise(16, 24, 801) - 0.5) * 2)
    g = 196 + 34 * lines + 46 * np.exp(-(across / 0.07) ** 2) + 50 * (fbm(48, 12, 802) - 0.5)
    g *= 1 - 0.18 * sstep(0.66, 0.78, fbm(20, 20, 803))                       # blemishes
    # broad leaf: midrib, side veins, fine net, serrated outline
    s = (U - 0.5) / 0.25
    t = V
    half = 0.97 * np.sin(np.pi * np.clip(t, 0, 1) ** 0.8) ** 0.7
    half *= 1 - 0.09 * ((t * 22 + (s > 0) * 0.5) % 1)
    alpha = np.clip((half - np.abs(s)) * 0.25 * N + 0.5, 0, 1)
    side = np.abs((t * 8 - np.abs(s) * 2.2 + (s > 0) * 0.45) % 1 - 0.5) * 2
    d1, d2, _ = voronoi(60, 60, 804)
    lf = 188 + 30 * (fbm(8, 8, 805) - 0.5) * 2 + 24 * (1 - sstep(0.0, 0.14, d2 - d1))
    lf += 52 * sstep(0.84, 0.99, side) * (1 - 0.5 * np.abs(s)) + 66 * np.exp(-(s / 0.035) ** 2)
    lf *= 1.0 - 0.14 * np.abs(s) ** 3 + 0.06 * np.tanh(-s * 8)
    lf *= 1 - 0.30 * sstep(0.68, 0.80, fbm(14, 14, 806))                      # brown spots
    stalk = (np.abs(U - 0.5) < 0.006) & (V < 0.1)
    alpha = np.where(stalk, 1, alpha)
    grey = np.where(U < 0.25, g, np.where(U < 0.75, lf, 255.0))
    a = np.where(U < 0.25, 1.0, np.where(U < 0.75, alpha, 1.0))
    png("leaf", np.dstack((grey, grey, grey)), a)


# ------------------------------------------- details (128 = neutral grey) ----

def detail(name, rgb, mean):
    png(name, level(rgb, mean))


def grey(v, tint=(1.0, 1.0, 1.0)):
    return v[..., None] * np.asarray(tint, float) * 128


def scratches(c, rnd, n, length, w, cols, ang=None):
    for _ in range(n):
        p = rnd.random(2)
        a = rnd.uniform(0, math.pi) if ang is None else rnd.normal(*ang)
        ln = rnd.uniform(*length)
        c.blade(p, p + (math.cos(a) * ln, math.sin(a) * ln), w, cols[rnd.integers(len(cols))], "needle",
                rnd.uniform(-0.004, 0.004), 0.2, rib=0)


def dots(c, rnd, n, r, col, depth=-0.3, rim=None):
    for _ in range(n):
        p = rnd.random(2)
        s = rnd.uniform(*r)
        if rim is not None:
            c.blade(p + (0, s * 0.45), p + (s * 2, s * 0.45), s * 1.15, rim, "leaf", rib=0)
        c.blade(p, p + (s * 2, 0), s, col, "leaf", height=depth, rib=0)


def gun_rust():
    """blued steel gone to patchy rust with irregular edges, pitting, shiny scratches"""
    rnd = np.random.default_rng(304)
    fine, pat, rust = fbm(96, 96, 303, 4), fbm(3, 3, 301, 6), fbm(5, 5, 302, 8)
    r = sstep(0.60, 0.70, rust + 0.18 * (fine - 0.5))
    deep = sstep(0.69, 0.78, rust + 0.08 * (noise(300, 300, 305) - 0.5))
    c = grey(1.0 + 0.16 * (fine - 0.5) - 0.20 * sstep(0.45, 0.75, pat) + 0.05 * (noise(512, 64, 306) - 0.5), (1, 1, 1.02))
    flaky = fbm(160, 160, 307, 3)
    c = mix(c, mix((150, 82, 46), (204, 128, 74), flaky), r * 0.7)
    c = mix(c, mix((84, 42, 24), (130, 68, 38), flaky), deep * 0.85)
    can = Canvas(c, -0.05 * r - 0.10 * deep * flaky + 0.03 * fine)
    dots(can, rnd, 2400, (0.0007, 0.0028), (76, 48, 36), rim=(150, 148, 146))
    scratches(can, rnd, 220, (0.02, 0.13), 0.0009, [(176, 176, 180), (92, 88, 86)])
    detail("gun_rust", can.c * relief(can.h, 2.0, 0.7, 1.3)[..., None], 124)


def steel():
    """hammered gauntlet steel: satin finish, dents, dark grease, scratches, a hint of rust"""
    rnd = np.random.default_rng(365)
    brush = fbm(8, 256, 364, 3)
    d1, _, _ = voronoi(14, 14, 361, U + (fbm(6, 6, 366) - 0.5) * 0.05, V + (fbm(6, 6, 367) - 0.5) * 0.05)
    dent = 0.12 * d1 + 0.14 * fbm(6, 6, 368)
    soot = sstep(0.45, 0.72, fbm(3, 3, 362, 7))
    c = grey(1.0 + 0.20 * (brush - 0.5) - 0.45 * soot + 0.05 * (noise(512, 512, 369) - 0.5), (0.985, 0.993, 1.02))
    c = mix(c, mix((88, 58, 40), (148, 100, 68), noise(200, 200, 370)), 0.6 * sstep(0.62, 0.74, fbm(7, 7, 363, 7)))
    can = Canvas(c, dent)
    scratches(can, rnd, 520, (0.012, 0.15), 0.0007, [(182, 184, 190), (170, 170, 176), (86, 86, 90)], (0.5, 0.5))
    dots(can, rnd, 700, (0.0007, 0.0022), (70, 68, 68))
    detail("steel", can.c * relief(can.h, 3.0, 0.65, 1.4)[..., None], 114)


def old_wood():
    """old weapon wood: grain along v, growth rings, dark figure, pores, dirt and dents"""
    rnd = np.random.default_rng(355)
    warp = fbm(2, 3, 351, 5)
    fig = fbm(9, 3, 352, 6)
    u = U + 0.05 * (warp - 0.5) + 0.006 * (fbm(24, 6, 356) - 0.5)
    ring = u * 14 + 0.8 * fig
    fr = ring - np.floor(ring)
    late = sstep(0.55, 0.92, fr) * (1 - sstep(0.94, 1.0, fr))              # late wood darkens up to the ring
    tone = 0.6 + 0.4 * noise(14, 1, 357, (np.floor(ring) % 14) / 14, V * 0)
    pores = sstep(0.62, 0.78, noise(384, 48, 354, u, V)) * (0.4 + 0.6 * late)
    fiber = noise(512, 24, 358, u, V)
    v = 1.08 - 0.34 * late * tone - 0.22 * pores + 0.14 * (fiber - 0.5) - 0.24 * (fig - 0.5)
    v -= 0.24 * sstep(0.55, 0.85, fbm(4, 4, 353, 6))
    can = Canvas(grey(v, (1.03, 0.98, 0.93)), -0.06 * pores + 0.02 * fiber)
    scratches(can, rnd, 130, (0.01, 0.06), 0.0008, [(168, 158, 142), (70, 58, 48)])
    detail("old_wood", can.c * relief(can.h, 2.0, 0.75, 1.25)[..., None], 108)


def skin():
    """skin of the hands: a net of fine creases, pores, redness, dirt"""
    blot, dirt = fbm(3, 3, 331, 6), fbm(7, 7, 332, 6)
    u, v = U + (fbm(12, 12, 335) - 0.5) * 0.04, V + (fbm(12, 12, 336) - 0.5) * 0.04
    d1, d2, _ = voronoi(34, 34, 333, u, v)
    e1, e2, _ = voronoi(11, 16, 334, u + (fbm(30, 30, 337) - 0.5) * 0.02, v)
    net = 1 - sstep(0.0, 0.16, d2 - d1)
    crease = 1 - sstep(0.0, 0.06, e2 - e1)
    pore = sstep(0.68, 0.82, noise(300, 300, 338))
    h = 0.10 * d1 - 0.07 * net - 0.11 * crease - 0.07 * pore + 0.08 * fbm(48, 48, 339)
    c = grey(1.0 - 0.16 * (blot - 0.5) + 0.14 * (fbm(64, 64, 340) - 0.5) - 0.10 * crease - 0.05 * net, (1.02, 0.99, 0.97))
    c = mix(c, (150, 108, 100), sstep(0.56, 0.78, blot) * 0.45)
    c = mix(c, (84, 72, 58), sstep(0.55, 0.78, dirt) * (0.35 + 0.45 * np.maximum(net, crease)))
    detail("skin", c * relief(h, 3.0, 0.72, 1.28)[..., None], 119)


def flesh():
    """rotten skin in light tones: modulates the model colours"""
    rnd = np.random.default_rng(121)
    m = fbm(3, 3, 123, 7)
    u, v = U + (fbm(8, 8, 125) - 0.5) * 0.07, V + (fbm(8, 8, 126) - 0.5) * 0.07
    d1, d2, _ = voronoi(26, 26, 127, u, v)
    wrinkle = 1 - sstep(0.0, 0.12, d2 - d1)
    c = mix((198, 192, 180), (246, 242, 232), fbm(5, 5, 122, 7))
    c = mix(c, mix((88, 100, 62), (136, 140, 92), noise(90, 90, 128)), sstep(0.55, 0.72, m) * 0.8)
    c = mix(c, (138, 92, 108), sstep(0.58, 0.75, fbm(6, 6, 129, 6)) * 0.55)          # bruises
    can = Canvas(c, -0.08 * wrinkle + 0.14 * fbm(32, 32, 130, 4))
    for _ in range(34):                                                              # branching veins
        p, a = rnd.random(2), rnd.uniform(0, math.tau)
        w = rnd.uniform(0.0022, 0.0045)
        for k in range(int(rnd.integers(6, 14))):
            a += rnd.uniform(-0.6, 0.6)
            q = p + (math.cos(a) * 0.028, math.sin(a) * 0.028)
            can.blade(p, q, w * (1 - k / 18), (122, 76, 108), "twig", rnd.uniform(-0.004, 0.004), 0.12, rib=0)
            p = q
    ragged = fbm(40, 40, 131, 4) - 0.5                                               # sores: torn open, not round
    s1, _, st = voronoi(11, 11, 132, u + ragged * 0.09, v + (noise(60, 60, 133) - 0.5) * 0.04)
    sore = (1 - sstep(0.10, 0.34, s1 + ragged * 0.6)) * (st > 0.72)
    can.c = mix(can.c, (132, 70, 58), sstep(0.0, 0.5, sore))
    can.c = mix(can.c, mix((74, 24, 22), (150, 120, 70), noise(130, 130, 134)), sstep(0.55, 0.95, sore))
    can.h += 0.10 * sstep(0.0, 0.4, sore) - 0.16 * sstep(0.5, 0.95, sore)
    for _ in range(7):                                                               # stitched scars
        p = rnd.random(2)
        d = np.array((1, rnd.uniform(-0.5, 0.5))) * rnd.uniform(0.08, 0.18)
        can.blade(p, p + d, 0.0045, (96, 48, 48), "needle", 0.006, -0.2)
        for k in range(1, 9):
            q = p + d * (k / 9)
            can.blade(q - (0.004, 0.016), q + (0.004, 0.016), 0.0018, (44, 32, 30), "twig", height=0.4, shadow=0.4)
    detail("flesh", can.c * relief(can.h, 2.4, 0.65, 1.3)[..., None], 200)


def fur():
    """short hair in tufts combed backwards, dark roots"""
    rnd = np.random.default_rng(342)
    clump = fbm(6, 6, 341, 5)
    c = Canvas(grey(0.72 + 0.3 * (clump - 0.5), (1, 0.97, 0.95)))
    cols = [(86, 80, 78), (170, 160, 152), (112, 106, 100), (138, 128, 122), (60, 54, 52)]
    for _ in range(11000):
        p = rnd.random(2)
        a = math.pi / 2 + (clump[int(p[1] * N) % N, int(p[0] * N) % N] - 0.5) * 2.4 + rnd.uniform(-0.2, 0.2)
        ln = rnd.uniform(0.016, 0.038)
        c.blade(p, p + (math.cos(a) * ln, math.sin(a) * ln), 0.0015, np.array(cols[rnd.integers(len(cols))]), "needle",
                rnd.uniform(-0.005, 0.005), 0.3, rib=0.2)
    detail("fur", c.c, 116)


def feathers():
    """crow feathers: eight across, rachis, thin herringbone barbs, blue-violet sheen, frayed tufts"""
    n, tint = fbm(3, 3, 321, 5), fbm(2, 2, 322, 4)
    u = (U * 8) % 1.0
    side = np.where(u > 0.5, 1.0, -1.0)
    barb = np.sin((V * 90 + side * (u - 0.5) * 18 + n * 3 + 0.4 * noise(64, 64, 323)) * math.tau)
    hair = np.sin((V * 300 - side * (u - 0.5) * 60 + n * 8) * math.tau)
    v = 0.95 + 0.17 * barb + 0.06 * hair - 0.3 * sstep(0.40, 0.5, np.abs(u - 0.5))
    v += 0.42 * np.exp(-((u - 0.5) / 0.022) ** 2)
    v -= 0.3 * sstep(0.56, 0.70, n) * (0.5 + 0.5 * barb)
    v += 0.10 * (noise(400, 400, 324) - 0.5)
    c = np.dstack((v * (0.92 + 0.1 * tint), v * (0.95 + 0.05 * tint), v * (1.05 + 0.25 * tint))) * 128
    detail("feathers", c, 124)


# ---- the axe and the shotgun (shapes: gen_weapons_blend.py) ----
# One tile covers the whole head, or the whole handle, seen from the side: what is painted here lands exactly there.
# U is z, V is y of the weapon's own axes, both modulo the tile; src/player.c axe() has 1 / the size.

AXE_HEAD, AXE_HANDLE = 0.32, 0.64                    # metres per tile
AXE_EYE = 0.405                                      # height of the middle of the head on the handle


def handle_z(y):
    """axis of the axe handle, tilted, with the belly of bent wood (axeZ in src/player.c)"""
    return 0.02 - 0.14 * (y + 0.08) + 0.010 * np.sin(math.pi * (y + 0.08) / 0.56)


AXE_TILT = -math.atan2(handle_z(AXE_EYE + 0.01) - handle_z(AXE_EYE - 0.01), 0.02)


def axe_top(d):
    """upper outline of the head, d metres ahead of the eye (negative: the poll)"""
    return np.interp(d, [-0.045, 0.03, 0.075, 0.12, 0.165, 0.212], [0.040, 0.040, 0.0385, 0.042, 0.050, 0.064])


def axe_bottom(d):
    """lower outline: straight under the eye, a small step, then the long straight beard"""
    return np.interp(d, [-0.045, 0.040, 0.047, 0.196], [-0.042, -0.042, -0.049, -0.134])


def axe_edge(v):
    """how far ahead the honed edge is, v 0 at the beard .. 1 at the toe, with the bites of years of use"""
    v = np.asarray(v, float)
    d = 0.196 + 0.016 * v + 0.112 * v * (1 - v)
    for at, wide, deep in ((0.07, 0.012, 0.0022), (0.19, 0.016, 0.0042), (0.235, 0.009, 0.0020), (0.36, 0.010, 0.0016), (0.47, 0.020, 0.0052),
                           (0.52, 0.009, 0.0024), (0.66, 0.013, 0.0030), (0.78, 0.008, 0.0016), (0.87, 0.017, 0.0040), (0.955, 0.010, 0.0024)):
        d = d - deep * np.clip(1 - np.abs(v - at) / wide, 0, 1) ** 0.8
    return d


def axe_head():
    """worn carbon steel: brushed, scaled and rusty round the eye, bright at the edge, cut and scratched, dried blood"""
    rnd = np.random.default_rng(411)
    z, y = (U * AXE_HEAD + 0.29) % AXE_HEAD - 0.29, 0.20 + ((V * AXE_HEAD - 0.20) % AXE_HEAD)
    a, b = z - handle_z(AXE_EYE), y - AXE_EYE
    d, h = -(a * math.cos(AXE_TILT) + b * math.sin(AXE_TILT)), b * math.cos(AXE_TILT) - a * math.sin(AXE_TILT)
    lo, hi = axe_bottom(d), axe_top(d)
    v = np.clip((h - lo) / (hi - lo), 0, 1)
    edge = axe_edge(v) - d                                                   # metres to the edge
    rim = np.minimum(np.minimum(h - lo, hi - h), d + 0.045)
    n, fine = fbm(6, 6, 412, 6), fbm(90, 90, 413, 3)
    brush = noise(420, 14, 414) * 0.6 + noise(200, 7, 415) * 0.4             # the grinding marks run along the handle
    g = 0.34 + 0.12 * (brush - 0.5) + 0.12 * (n - 0.5)
    c = np.dstack((g, g * 0.985, g * 0.96)) * 255
    age = sstep(0.42, 0.66, n + 0.10 * (fine - 0.5) + 0.16 * sstep(0.10, 0.0, d))        # old grey-brown skin, thicker towards the eye
    c = mix(c, mix((50, 45, 41), (74, 65, 56), fine), 0.80 * age)
    r = fbm(8, 8, 416, 7) + 0.16 * sstep(0.012, 0.0, rim) + 0.12 * sstep(0.055, 0.0, d) - 0.25 * sstep(0.035, 0.012, edge)
    rust = sstep(0.53, 0.68, r)
    c = mix(c, mix((70, 40, 25), (122, 70, 39), fbm(150, 150, 417, 3)), 0.85 * rust)
    pit = sstep(0.68, 0.80, r + 0.10 * (noise(260, 260, 418) - 0.5))
    c = mix(c, (46, 27, 18), 0.8 * pit)
    can = Canvas(c, -0.10 * rust * fine - 0.12 * pit)
    dots(can, rnd, 900, (0.0005, 0.0014), (48, 38, 32))
    scratches(can, rnd, 260, (0.02, 0.16), 0.0007, [(124, 121, 116), (52, 48, 45)])
    scratches(can, rnd, 30, (0.05, 0.22), 0.0017, [(142, 139, 133), (38, 34, 31)])         # the deep cuts
    honed = sstep(0.0135, 0.0115, edge + 0.0015 * (noise(40, 40, 419) - 0.5))              # ground bright again and again
    g = 0.56 + 0.16 * (noise(60, 700, 420) - 0.5) - 0.20 * sstep(0.55, 0.75, fbm(20, 20, 421, 4))
    can.c = mix(can.c, np.dstack((g, g, g * 0.98)) * 255, 0.9 * honed)
    can.c = mix(can.c, (190, 190, 187), 0.8 * sstep(0.0022, 0.0008, edge))
    can.c = mix(can.c, (58, 48, 40), 0.55 * sstep(0.0028, 0.0, np.abs(edge - 0.0130)) * noise(50, 50, 422))
    smear = fbm(16, 6, 423, 7) + 0.10 * sstep(0.07, 0.02, edge) - 0.20 * sstep(0.05, 0.11, edge) - 0.08 * honed
    wet = sstep(0.62, 0.67, smear)
    can.c = mix(can.c, mix((34, 11, 8), (62, 15, 11), fbm(30, 12, 424, 4)), 0.90 * wet)
    dots(can, rnd, 90, (0.0008, 0.0030), (46, 13, 10), depth=0.02)
    png("axe_head", can.c * relief(can.h, 2.0, 0.65, 1.3)[..., None])


def axe_handle():
    """dark hickory, polished by the hands, dried out, split and hacked; black collar; 128 = the wood's own colour"""
    rnd = np.random.default_rng(431)
    y = np.where(V < 0.8, V, V - 1) * AXE_HANDLE
    u = U + 0.010 * (fbm(3, 3, 432, 4) - 0.5)
    fig, fiber = fbm(34, 3, 433, 5, u, V), noise(512, 18, 434, u, V)
    pores = sstep(0.60, 0.80, noise(400, 26, 435, u, V))
    g = 1.05 - 0.55 * sstep(0.45, 0.80, fig) + 0.22 * (fiber - 0.5) - 0.34 * pores
    c = grey(g, (1.0, 1.0, 1.0))
    dry = sstep(0.46, 0.70, fbm(9, 5, 436, 6)) * (1 - 0.7 * sstep(0.10, 0.04, np.abs(y - 0.02)))
    c = mix(c, grey(1.35 + 0.5 * (fiber - 0.5) - 0.5 * pores, (0.95, 1.12, 1.35)), 0.55 * dry)              # varnish gone: grey bare wood
    grip = sstep(0.12, 0.03, np.abs(y - 0.02))
    c *= (1 - 0.30 * grip * (0.6 + 0.8 * fbm(12, 12, 437, 4)))[..., None]                                     # sweat and dirt
    c *= (1 - 0.45 * sstep(0.26, 0.335, y) * (0.5 + fbm(10, 10, 438, 5)))[..., None]                          # grime under the head
    can = Canvas(c, -0.10 * pores + 0.03 * fiber)
    for _ in range(26):                                                      # drying cracks, along the grain
        p = rnd.random(2)
        can.blade(p, p + np.array([rnd.normal(0, 0.004), rnd.uniform(0.04, 0.16)]), 0.0011, (26, 24, 24), "needle", height=-0.4)
    scratches(can, rnd, 170, (0.008, 0.04), 0.0010, [(205, 200, 190), (44, 40, 38)])
    for _ in range(46):                                                      # cuts across it: pale wood, a dark bottom
        p, a = rnd.random(2), rnd.normal(0.25, 0.35)
        q = p + np.array([math.cos(a), math.sin(a)]) * rnd.uniform(0.015, 0.05)
        can.blade(p, q, 0.0034, (222, 214, 198), "needle", height=-0.2)
        can.blade(p, q, 0.0013, (38, 32, 30), "needle", height=-0.5)
    stain = sstep(0.60, 0.68, fbm(12, 6, 439, 6) + 0.22 * sstep(0.20, 0.34, y) - 0.10)
    can.c = mix(can.c, (62, 20, 22), 0.75 * stain)
    collar = sstep(0.3345, 0.3355, y) * sstep(0.3655, 0.3645, y)
    rub = 14 + 26 * sstep(0.55, 0.75, fbm(40, 40, 440, 4))
    can.c = mix(can.c, np.dstack((rub * 0.6, rub * 0.85, rub * 1.3)), collar)
    png("axe_handle", can.c * relief(can.h, 2.0, 0.65, 1.3)[..., None])


def gun_blue():
    """blued gun steel kept oiled but carried for years: silver where it rubs, plum patches, rust freckles; 128 = the blue"""
    rnd = np.random.default_rng(451)
    n, fine = fbm(4, 4, 452, 6), fbm(120, 120, 453, 3)
    c = grey(1.0 + 0.10 * (fine - 0.5) + 0.22 * (n - 0.5) + 0.05 * (noise(600, 40, 454) - 0.5))
    c = mix(c, grey(0.95 + 0.2 * (fine - 0.5), (1.30, 0.98, 0.86)), 0.45 * sstep(0.50, 0.66, fbm(5, 5, 455, 5)))       # plum brown
    worn = sstep(0.60, 0.74, fbm(7, 7, 456, 7) + 0.10 * (fine - 0.5))
    c = mix(c, grey(1.55 + 0.25 * (fine - 0.5), (1.10, 1.0, 0.84)), 0.35 * worn)
    r = fbm(11, 11, 457, 7)
    rust = sstep(0.60, 0.76, r + 0.12 * (fine - 0.5))
    c = mix(c, mix((150, 92, 48), (205, 130, 66), fine), 0.6 * rust)
    can = Canvas(c, -0.07 * rust * fine)
    dots(can, rnd, 500, (0.0004, 0.0011), (130, 84, 48))
    scratches(can, rnd, 170, (0.01, 0.12), 0.0007, [(235, 215, 180), (84, 84, 84)])
    detail("gun_blue", can.c * relief(can.h, 2.0, 0.75, 1.25)[..., None], 128)


def walnut():
    """oiled walnut: dark smoky figure flowing along v, short pores, dents and handling marks; 128 = the wood's own colour"""
    rnd = np.random.default_rng(471)
    warp = fbm(2, 2, 472, 5) - 0.5
    u = U + 0.11 * warp
    x = u * 9 + 1.6 * fbm(4, 2, 473, 5)
    band = 0.5 + 0.5 * np.sin(x * math.tau)
    smoke = sstep(0.42, 0.72, fbm(7, 2, 474, 6, u, V))
    fiber = noise(512, 16, 475, u, V)
    pores = sstep(0.66, 0.84, noise(420, 44, 476, u, V))
    g = 1.18 - 0.30 * band ** 2 - 0.50 * smoke + 0.16 * (fiber - 0.5) - 0.38 * pores
    c = grey(g) * np.dstack((np.ones((N, N)), 1 - 0.05 * smoke, 1 - 0.12 * smoke))
    c = mix(c, grey(0.55 + 0.2 * fiber), 0.45 * sstep(0.56, 0.74, fbm(5, 5, 477, 6)))                      # oil and grime
    can = Canvas(c, -0.07 * pores)
    scratches(can, rnd, 120, (0.008, 0.06), 0.0009, [(200, 186, 168), (56, 52, 50)])
    dots(can, rnd, 70, (0.0015, 0.0050), (64, 58, 54), depth=-0.3)
    detail("walnut", can.c * relief(can.h, 1.8, 0.75, 1.25)[..., None], 120)


ALL = [ground, bark, birch, stone, rock, ruin, flagstone, fir, pine, willow, leaf,
       gun_rust, steel, old_wood, skin, flesh, fur, feathers,
       axe_head, axe_handle, gun_blue, walnut]

if __name__ == "__main__":
    want = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    for make in ALL:
        if not want or make.__name__ in want:
            make()
