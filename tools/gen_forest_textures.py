#!/usr/bin/env python3
"""DARK FOREST textures in assets/textures/.

Ground, bark, birch bark, stone, ruins, rock, grass, fog, clouds, moon,
rotten monster skin, skull projectile, potion, ammo crate,
Colt rust and wood, gauntlet steel.
Pillow only, noise from gen_textures.
Usage:  python3 tools/gen_forest_textures.py
"""
import math
import random

from PIL import Image, ImageDraw, ImageFilter

from gen_textures import S, _hash, clamp, new_img, save


# ------------------------------------------------------- tileable noise ----

def field(freq, octaves=4, seed=0, sx=1.0, sy=1.0):
    """SxS grid of tileable fbm in [0,1]; sx/sy stretch (integers)"""
    out = [[0.0] * S for _ in range(S)]
    for o in range(octaves):
        f = freq * (2 ** o)
        px_, py_ = max(1, int(f * sx)), max(1, int(f * sy))
        amp = 0.5 ** o
        for y in range(S):
            ny = y / S * py_
            row = out[y]
            for x in range(S):
                row[x] += amp * tnoise_p(x / S * px_, ny, px_, py_, seed + o * 31)
    tot = sum(0.5 ** o for o in range(octaves))
    return [[v / tot for v in row] for row in out]


def tnoise_p(x, y, px_, py_, seed):
    xi, yi = math.floor(x), math.floor(y)
    fx, fy = x - xi, y - yi
    fx = fx * fx * (3 - 2 * fx)
    fy = fy * fy * (3 - 2 * fy)
    x0, x1 = xi % px_, (xi + 1) % px_
    y0, y1 = yi % py_, (yi + 1) % py_
    a, b = _hash(x0, y0, seed), _hash(x1, y0, seed)
    c, d = _hash(x0, y1, seed), _hash(x1, y1, seed)
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(len(a)))


def sstep(e0, e1, x):
    t = max(0.0, min(1.0, (x - e0) / (e1 - e0)))
    return t * t * (3 - 2 * t)


def wrap_draw(d, fn):
    """draws fn(dx,dy) with wrap-around for tileable textures"""
    for dx in (-S, 0, S):
        for dy in (-S, 0, S):
            fn(dx, dy)


# ---------------------------------------------------------- environment ----

def ground():
    rnd = random.Random(7)
    n = field(4, 5, 11)
    m = field(3, 3, 23)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            v = n[y][x]
            c = mix((38, 32, 26), (92, 80, 62), v)
            moss = sstep(0.55, 0.75, m[y][x])
            c = mix(c, (44, 62, 38), moss * 0.8)
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    # dead leaves
    for _ in range(260):
        cx, cy = rnd.uniform(0, S), rnd.uniform(0, S)
        a = rnd.uniform(0, math.pi)
        L, Wd = rnd.uniform(5, 11), rnd.uniform(2, 4)
        col = rnd.choice([(96, 58, 30), (70, 44, 26), (110, 76, 36), (58, 36, 30), (84, 74, 40)])
        k = rnd.uniform(0.6, 1.0)
        col = tuple(int(c * k) for c in col)
        ca, sa = math.cos(a), math.sin(a)
        pts = [(L, 0), (0, Wd), (-L, 0), (0, -Wd)]

        def leaf(dx, dy, pts=pts, cx=cx, cy=cy, ca=ca, sa=sa, col=col):
            q = [(cx + dx + u * ca - v * sa, cy + dy + u * sa + v * ca) for u, v in pts]
            d.polygon(q, fill=col)
            d.line([q[0], q[2]], fill=tuple(int(c * 0.7) for c in col), width=1)
        wrap_draw(d, leaf)
    # twigs
    for _ in range(40):
        x0, y0 = rnd.uniform(0, S), rnd.uniform(0, S)
        a = rnd.uniform(0, 2 * math.pi)
        L = rnd.uniform(10, 30)
        x1, y1 = x0 + math.cos(a) * L, y0 + math.sin(a) * L

        def twig(dx, dy, x0=x0, y0=y0, x1=x1, y1=y1):
            d.line([(x0 + dx, y0 + dy), (x1 + dx, y1 + dy)], fill=(40, 30, 22), width=2)
        wrap_draw(d, twig)
    return img


def bark():
    n = field(2, 4, 41, sx=3, sy=1)
    g = field(2, 3, 53, sx=1, sy=2)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            u = x / S
            w = math.sin((u * 14 + n[y][x] * 2.5) * math.pi * 2)
            groove = sstep(0.55, 0.95, abs(w))
            c = mix((84, 76, 66), (34, 28, 24), groove)
            c = mix(c, (110, 104, 92), max(0, n[y][x] - 0.55) * 1.2)
            lich = sstep(0.68, 0.78, g[y][x])
            c = mix(c, (92, 108, 84), lich * 0.6)
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    return img


def stone(seed=61, base=(112, 112, 106), dark=(56, 58, 56)):
    rnd = random.Random(seed)
    n = field(4, 5, seed)
    m = field(3, 3, seed + 5)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            c = mix(dark, base, n[y][x])
            c = mix(c, (60, 76, 52), sstep(0.6, 0.78, m[y][x]) * 0.7)
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    for _ in range(14):                                   # cracks
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a = rnd.uniform(0, 2 * math.pi)
        pts = [(x, y)]
        for _ in range(rnd.randint(4, 9)):
            a += rnd.uniform(-0.8, 0.8)
            x += math.cos(a) * rnd.uniform(4, 10)
            y += math.sin(a) * rnd.uniform(4, 10)
            pts.append((x, y))

        def crack(dx, dy, pts=pts):
            d.line([(a + dx, b + dy) for a, b in pts], fill=(30, 30, 30), width=1)
        wrap_draw(d, crack)
    for _ in range(50):                                   # lichens
        x, y, r = rnd.uniform(0, S), rnd.uniform(0, S), rnd.uniform(1, 4)
        d.ellipse([x - r, y - r, x + r, y + r], fill=(150, 156, 120))
    return img


def ruin():
    """irregular stone masonry with dark mortar and moss"""
    img = stone(71, (118, 114, 104), (70, 68, 64))
    d = ImageDraw.Draw(img)
    rnd = random.Random(72)
    rows = 6
    rh = S / rows
    for r in range(rows):
        y = r * rh
        d.line([(0, y), (S, y)], fill=(26, 26, 24), width=3)
        x = rnd.uniform(0, 40)
        while x < S + 40:
            xx = x % S
            d.line([(xx, y), (xx, y + rh)], fill=(26, 26, 24), width=3)
            d.line([(xx + 3, y + 3), (xx + 3, y + rh - 3)], fill=(140, 136, 124), width=1)
            x += rnd.uniform(40, 80)
        d.line([(0, y + 3), (S, y + 3)], fill=(140, 136, 124), width=1)
    return img


def grass():
    """tuft in three layers, drawn 4x larger and shrunk for smooth edges"""
    rnd = random.Random(81)
    k = 4
    big = Image.new("RGBA", (S * k, S * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)

    def rgb(c, v=1.0):
        return (clamp(c[0] * v), clamp(c[1] * v), clamp(c[2] * v), 255)

    def blade(x0, h, w, bend, base, tip, shade):
        """two halves folded on the midrib, one lit and one in shade"""
        segs = 12
        pts = []
        for i in range(segs + 1):
            t = i / segs
            x = x0 + bend * t * t
            y = S - h * (t - 0.18 * (abs(bend) / 60) * t ** 4)         # bent tips droop
            pts.append((x, y, w * (1 - t ** 1.6), t))
        for (xa, ya, wa, ta), (xb, yb, wb, tb) in zip(pts, pts[1:]):
            c = mix(base, tip, tb ** 1.5)
            v = shade * (0.55 + 0.45 * sstep(0.0, 0.45, tb))           # dark at the foot
            for side, lit in ((-1, 1.18), (1, 0.82)):
                d.polygon([(xa * k, ya * k), ((xa + side * wa) * k, ya * k),
                           ((xb + side * wb) * k, yb * k), (xb * k, yb * k)], fill=rgb(c, v * lit))
        d.line([(x * k, y * k) for x, y, _, t in pts if t < 0.7], fill=rgb(mix(base, tip, 0.6), shade * 1.05), width=k)

    greens = [(52, 74, 42), (66, 84, 44), (80, 88, 46), (44, 66, 46)]
    tips = [(122, 122, 62), (104, 124, 66), (140, 118, 64)]
    for layer, (count, lo, hi, shade) in enumerate(((46, 0.55, 0.96, 0.66), (40, 0.40, 0.84, 0.90), (34, 0.20, 0.56, 1.12))):
        for i in range(count):
            x0 = 14 + (S - 28) * (i + rnd.random()) / count            # spread evenly: no bald patches
            dry = rnd.random() < 0.12
            blade(x0, S * rnd.uniform(lo, hi), rnd.uniform(3.0, 6.0), rnd.uniform(-52, 52),
                  (100, 86, 50) if dry else rnd.choice(greens), (168, 144, 92) if dry else rnd.choice(tips), shade)
        if layer == 0:                                                 # a few seed heads behind the rest
            for _ in range(4):
                x0, h, bend = rnd.uniform(30, S - 30), S * rnd.uniform(0.74, 0.92), rnd.uniform(-26, 26)
                stem = [((x0 + bend * t * t) * k, (S - h * t) * k) for t in (i / 10 for i in range(11))]
                d.line(stem, fill=(88, 80, 50, 255), width=k + 2)
                for j in range(9):
                    t = 1 - j * 0.022
                    x, y = x0 + bend * t * t + (3 if j % 2 else -3), S - h * t
                    d.ellipse([(x - 1.6) * k, (y - 3.5) * k, (x + 1.6) * k, (y + 3.5) * k], fill=rgb((116, 100, 66)))

    img = big.resize((S, S), Image.LANCZOS)
    p = img.load()
    for y in range(S):
        for x in range(S):
            if p[x, y][3] == 0:
                p[x, y] = (72, 84, 46, 0)                              # no black fringe when filtered
    return img


def mist():
    n = field(3, 4, 91)
    img = Image.new("RGBA", (S, S))
    p = img.load()
    for y in range(S):
        for x in range(S):
            r = math.hypot(x - S / 2, y - S / 2) / (S / 2)
            a = max(0.0, 1 - r) ** 1.6 * (0.35 + 0.65 * n[y][x])
            p[x, y] = (220, 235, 235, clamp(a * 255))
    return img


def clouds():
    n = field(2, 6, 101)
    img = Image.new("RGBA", (S, S))
    p = img.load()
    for y in range(S):
        for x in range(S):
            v = n[y][x]
            a = sstep(0.42, 0.72, v)
            c = mix((40, 48, 58), (120, 130, 140), sstep(0.5, 0.85, v))
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), clamp(a * 235))
    return img


def moon():
    rnd = random.Random(111)
    n = field(4, 4, 112)
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    p = img.load()
    R = S * 0.46
    for y in range(S):
        for x in range(S):
            dx, dy = x - S / 2, y - S / 2
            r = math.hypot(dx, dy) / R
            if r > 1:
                continue
            limb = (1 - r * r) ** 0.25
            v = 0.75 + 0.25 * n[y][x]
            c = 230 * limb * v
            p[x, y] = (clamp(c * 0.95), clamp(c), clamp(c * 0.92), clamp(255 * min(1, (1 - r) * 30)))
    d = ImageDraw.Draw(img)
    for _ in range(18):                                  # craters / maria
        a, rr = rnd.uniform(0, 2 * math.pi), rnd.uniform(0, R * 0.75)
        x, y = S / 2 + math.cos(a) * rr, S / 2 + math.sin(a) * rr
        k = rnd.uniform(6, 26)
        d.ellipse([x - k, y - k, x + k, y + k], fill=(150, 156, 150, 255))
    return img.filter(ImageFilter.GaussianBlur(1.5))


def flesh():
    """rotten skin in light tones: modulates the model colors"""
    rnd = random.Random(121)
    n = field(4, 5, 122)
    m = field(3, 3, 123)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            v = 0.78 + 0.22 * n[y][x]
            c = (240 * v, 236 * v, 226 * v)
            rot = sstep(0.62, 0.8, m[y][x])
            c = mix(c, (110, 120, 80), rot * 0.75)
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    for _ in range(16):                                   # veins
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a = rnd.uniform(0, 2 * math.pi)
        pts = [(x, y)]
        for _ in range(rnd.randint(6, 14)):
            a += rnd.uniform(-0.6, 0.6)
            x += math.cos(a) * 6
            y += math.sin(a) * 6
            pts.append((x, y))

        def vein(dx, dy, pts=pts):
            d.line([(a + dx, b + dy) for a, b in pts], fill=(120, 60, 90), width=2)
        wrap_draw(d, vein)
    for _ in range(26):                                   # sores
        x, y, r = rnd.uniform(0, S), rnd.uniform(0, S), rnd.uniform(3, 9)
        d.ellipse([x - r, y - r, x + r, y + r], fill=(90, 40, 36))
        d.ellipse([x - r * 0.5, y - r * 0.5, x + r * 0.5, y + r * 0.5], fill=(150, 150, 60))
    for _ in range(10):                                   # stitched scars
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        L = rnd.uniform(20, 50)
        d.line([(x, y), (x + L, y + L * 0.3)], fill=(70, 40, 40), width=2)
        for k in range(0, int(L), 6):
            d.line([(x + k, y + k * 0.3 - 4), (x + k, y + k * 0.3 + 4)], fill=(40, 30, 30), width=1)
    return img


def proj_skull():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    g.ellipse([20, 20, 236, 236], fill=(90, 255, 170, 150))
    glow = glow.filter(ImageFilter.GaussianBlur(28))
    img.alpha_composite(glow)
    d = ImageDraw.Draw(img)
    d.ellipse([64, 40, 192, 168], fill=(200, 255, 220, 255))           # skull
    d.rounded_rectangle([88, 140, 168, 200], radius=14, fill=(200, 255, 220, 255))
    d.ellipse([82, 92, 122, 136], fill=(10, 40, 24, 255))              # sockets
    d.ellipse([134, 92, 174, 136], fill=(10, 40, 24, 255))
    d.ellipse([94, 104, 108, 118], fill=(255, 80, 60, 255))            # pupils
    d.ellipse([146, 104, 160, 118], fill=(255, 80, 60, 255))
    d.polygon([(128, 140), (120, 158), (136, 158)], fill=(10, 40, 24, 255))
    for x in range(96, 164, 12):                                         # teeth
        d.line([(x, 176), (x, 198)], fill=(10, 40, 24, 255), width=3)
    return img


# -------------------------------------------------------------- sprites ----

def pick_health():
    """vial of blood with skull label, red glow"""
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse([50, 70, 206, 250], fill=(255, 40, 40, 120))
    img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(24)))
    d = ImageDraw.Draw(img)
    d.rectangle([110, 40, 146, 104], fill=(150, 170, 176, 230))         # neck
    d.ellipse([66, 92, 190, 236], fill=(150, 170, 176, 235))            # belly
    d.ellipse([74, 120, 182, 230], fill=(170, 16, 24, 255))             # blood
    d.ellipse([84, 124, 170, 150], fill=(220, 50, 50, 255))
    d.rounded_rectangle([104, 20, 152, 48], radius=6, fill=(92, 64, 40, 255))  # cork
    d.line([(100, 50), (156, 50)], fill=(60, 50, 40, 255), width=4)
    d.rounded_rectangle([96, 150, 160, 204], radius=8, fill=(214, 200, 160, 255))  # label
    d.ellipse([112, 156, 144, 186], fill=(40, 30, 26, 255))
    d.ellipse([117, 164, 126, 173], fill=(214, 200, 160, 255))
    d.ellipse([130, 164, 139, 173], fill=(214, 200, 160, 255))
    d.rectangle([118, 186, 138, 196], fill=(40, 30, 26, 255))
    d.ellipse([84, 104, 100, 200], fill=(240, 250, 255, 140))           # reflection
    return img


def pick_ammo():
    """rotten wooden crate with silver cross and cartridges"""
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse([30, 60, 226, 250], fill=(200, 220, 255, 90))
    img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(24)))
    d = ImageDraw.Draw(img)
    for i, x in enumerate((66, 98, 130, 162)):                          # cartridges
        d.rectangle([x, 52, x + 26, 110], fill=(120, 30, 30, 255))
        d.rectangle([x, 52, x + 26, 66], fill=(180, 160, 90, 255))
        d.rectangle([x + 4, 68, x + 8, 108], fill=(160, 60, 50, 255))
    d.polygon([(40, 104), (216, 104), (206, 236), (50, 236)], fill=(70, 50, 34, 255))
    for i in range(7):
        y = 112 + i * 18
        d.line([(44, y), (212, y + 2)], fill=(46, 32, 22, 255), width=2)
    d.rectangle([118, 120, 138, 220], fill=(196, 204, 214, 255))        # cross
    d.rectangle([86, 146, 170, 164], fill=(196, 204, 214, 255))
    d.rectangle([118, 120, 124, 220], fill=(240, 244, 250, 255))
    for x, y in ((48, 112), (200, 112), (54, 224), (196, 224)):
        d.ellipse([x - 5, y - 5, x + 5, y + 5], fill=(40, 40, 44, 255))
    return img


def gun_rust():
    """detail for the Colt steel, 128 = neutral (the shader multiplies by 2):
    patina, patchy rust with irregular edges, pitting, shiny scratches"""
    pat = field(3, 4, 301)
    rust = field(5, 5, 302)
    fine = field(24, 2, 303)
    img = new_img()
    p = img.load()
    rnd = random.Random(304)
    for y in range(S):
        for x in range(S):
            g = 0.92 + 0.16 * (fine[y][x] - 0.5) - 0.22 * sstep(0.45, 0.75, pat[y][x])
            c = (128 * g, 128 * g, 130 * g)
            r = sstep(0.55, 0.66, rust[y][x] + 0.15 * (fine[y][x] - 0.5))
            deep = sstep(0.68, 0.80, rust[y][x])
            c = mix(c, (176, 104, 62), r * 0.85)                 # rust
            c = mix(c, (110, 58, 34), deep * 0.8)                # deep rust
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    for _ in range(900):                                        # pitting
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        rr = rnd.uniform(0.4, 1.3)
        wrap_draw(d, lambda dx, dy: d.ellipse([x + dx - rr, y + dy - rr, x + dx + rr, y + dy + rr], fill=(78, 48, 34, 255)))
    for _ in range(70):                                         # scratches
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a, l = rnd.uniform(0, math.pi), rnd.uniform(6, 30)
        x2, y2 = x + math.cos(a) * l, y + math.sin(a) * l
        wrap_draw(d, lambda dx, dy: d.line([x + dx, y + dy, x2 + dx, y2 + dy], fill=(158, 158, 160, 255), width=1))
    return img


def feathers():
    """feather detail for the crow, 128 = neutral: thin herringbone barbs,
    light rachises, blue-violet sheen and frayed tufts"""
    n = field(3, 3, 321)
    tint = field(2, 3, 322)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            u = (x % 32) / 32.0                              # one "feather" every 32 px
            side = 1 if u > 0.5 else -1
            barb = math.sin(((y / S) * 90 + side * (u - 0.5) * 18 + n[y][x] * 3) * math.pi * 2)
            v = 0.95 + 0.18 * barb - 0.25 * sstep(0.42, 0.5, abs(u - 0.5) * 2 - 0.5)   # groove between feathers
            v += 0.35 * sstep(0.47, 0.5, 0.5 - abs(u - 0.5))                          # rachis
            fray = sstep(0.62, 0.75, n[y][x])
            v -= 0.3 * fray * (0.5 + 0.5 * barb)
            t = tint[y][x]
            c = (128 * v * (0.92 + 0.1 * t), 128 * v * (0.95 + 0.05 * t), 128 * v * (1.05 + 0.25 * t))
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    return img


def skin():
    """detail of hand skin, 128 = neutral: patches and redness,
    dirt in the creases, pores, fine crossed wrinkles"""
    blot = field(3, 4, 331)
    dirt = field(7, 4, 332)
    fine = field(40, 2, 333)
    img = new_img()
    p = img.load()
    rnd = random.Random(334)
    for y in range(S):
        for x in range(S):
            v = 1.0 + 0.10 * (fine[y][x] - 0.5) - 0.12 * (blot[y][x] - 0.5)
            c = (130 * v, 127 * v, 125 * v)
            c = mix(c, (146, 112, 106), sstep(0.58, 0.8, blot[y][x]) * 0.45)    # redness, bruises
            c = mix(c, (88, 78, 64), sstep(0.55, 0.78, dirt[y][x]) * 0.65)      # dirt
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    for _ in range(1800):                                       # pores
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        rr = rnd.uniform(0.4, 0.8)
        wrap_draw(d, lambda dx, dy: d.ellipse([x + dx - rr, y + dy - rr, x + dx + rr, y + dy + rr], fill=(104, 96, 92, 255)))
    for _ in range(260):                                        # net of wrinkles
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a = rnd.choice((0.6, 2.5)) + rnd.uniform(-0.3, 0.3)
        l = rnd.uniform(4, 14)
        x2, y2 = x + math.cos(a) * l, y + math.sin(a) * l
        wrap_draw(d, lambda dx, dy: d.line([x + dx, y + dy, x2 + dx, y2 + dy], fill=(106, 98, 94, 255), width=1))
    return img


def fur():
    """detail for the bat, 128 = neutral: short hair in tufts
    combed backwards, dark roots; on the membranes it reads as wrinkled skin"""
    clump = field(6, 3, 341)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            v = 0.95 + 0.12 * (clump[y][x] - 0.5)
            p[x, y] = (clamp(128 * v), clamp(124 * v), clamp(122 * v), 255)
    d = ImageDraw.Draw(img)
    rnd = random.Random(342)
    for _ in range(5200):                                       # hairs
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a = math.pi / 2 + 0.5 * (clump[int(y) % S][int(x) % S] - 0.5) * 2
        l = rnd.uniform(3, 8)
        x2, y2 = x + math.cos(a) * l, y + math.sin(a) * l
        c = rnd.choice(((86, 80, 78, 255), (160, 150, 144, 255), (110, 104, 100, 255)))
        wrap_draw(d, lambda dx, dy: d.line([x + dx, y + dy, x2 + dx, y2 + dy], fill=c, width=1))
    return img


def old_wood():
    """old wood for axe and shotgun, 128 = neutral: fine almost straight grain
    along v, stronger rings, elongated dark flames, dirt and light scratches"""
    warp = field(1, 3, 351, sx=1, sy=2)
    fig = field(3, 3, 352, sx=3, sy=1)
    grime = field(4, 4, 353)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            u = x / S + 0.035 * (warp[y][x] - 0.5)
            ring = u * 14 + 0.6 * fig[y][x]
            fr = ring - math.floor(ring)
            line = 1 - sstep(0.0, 0.10, min(fr, 1 - fr))             # ring: thin dark line
            dark = 0.5 + 0.5 * _hash(int(math.floor(ring)) % 14, 3, 354)
            fib = u * 90 - math.floor(u * 90)
            fiber = 1 - sstep(0.0, 0.25, min(fib, 1 - fib))
            v = 1.04 - 0.20 * line * dark - 0.05 * fiber - 0.16 * (fig[y][x] - 0.5)
            v -= 0.22 * sstep(0.55, 0.85, grime[y][x])                # dirt
            c = (130 * v, 126 * v, 122 * v)
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    rnd = random.Random(355)
    for _ in range(40):                                         # scratches and light dents
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a, l = rnd.uniform(0, math.pi), rnd.uniform(3, 14)
        x2, y2 = x + math.cos(a) * l, y + math.sin(a) * l
        wrap_draw(d, lambda dx, dy: d.line([x + dx, y + dy, x2 + dx, y2 + dy], fill=(150, 144, 136, 255), width=1))
    return img


def steel():
    """hammered gauntlet steel, 128 = neutral: satin finish, dents,
    dark grease, light scratches and only a hint of rust"""
    dent = field(6, 3, 361)
    soot = field(3, 5, 362)
    rust = field(5, 5, 363)
    brush = field(8, 3, 364, sx=8, sy=1)
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            v = 1.0 + 0.16 * (brush[y][x] - 0.5) + 0.30 * (dent[y][x] - 0.5) - 0.50 * sstep(0.42, 0.72, soot[y][x])
            c = mix((126 * v, 127 * v, 131 * v), (112, 76, 52), 0.55 * sstep(0.64, 0.80, rust[y][x]))
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    rnd = random.Random(365)
    for _ in range(150):                                        # scratches: light and dark
        x, y = rnd.uniform(0, S), rnd.uniform(0, S)
        a, l = rnd.gauss(0.5, 0.5), rnd.uniform(4, 34)
        x2, y2 = x + math.cos(a) * l, y + math.sin(a) * l
        k = rnd.choice((160, 152, 92, 84))
        wrap_draw(d, lambda dx, dy: d.line([x + dx, y + dy, x2 + dx, y2 + dy], fill=(k, k, k + 3, 255), width=1))
    return img


def birch():
    """grey-white paper bark: horizontal lenticels, dark eyes where boughs were, peeling strips.
    Around the trunk across, two meters up"""
    n = field(3, 4, 601)
    peel = field(2, 4, 613, sx=1, sy=8)                     # stretched flat
    img = new_img()
    p = img.load()
    for y in range(S):
        for x in range(S):
            c = mix((196, 192, 180), (226, 222, 210), n[y][x])
            c = mix(c, (172, 150, 128), sstep(0.58, 0.74, peel[y][x]) * 0.8)       # tan where it peels
            c = mix(c, (128, 126, 120), sstep(0.60, 0.80, n[y][x]) * 0.5)          # grey weathering
            p[x, y] = (clamp(c[0]), clamp(c[1]), clamp(c[2]), 255)
    d = ImageDraw.Draw(img)
    r = random.Random(607)
    for _ in range(170):                                    # lenticels: thin dark dashes
        x, y, w, h = r.randrange(S), r.randrange(S), r.choice((5, 8, 11, 18, 30)), r.choice((1, 2, 2, 3))
        col = r.choice(((58, 50, 44), (92, 82, 72), (40, 36, 34))) + (255,)
        wrap_draw(d, lambda dx, dy: d.ellipse((x + dx, y + dy, x + dx + w, y + dy + h), fill=col))
    for _ in range(6):                                      # eyes: a dark knot under two drooping brows
        x, y, w = r.randrange(S), r.randrange(S), r.randrange(18, 40)
        def eye(dx, dy):
            cx, cy = x + dx, y + dy
            d.polygon([(cx - w, cy + w * 0.35), (cx, cy - w * 0.38), (cx + w, cy + w * 0.35),
                       (cx, cy + w * 0.02)], fill=(34, 30, 28, 255))
            d.ellipse((cx - w * 0.28, cy - w * 0.05, cx + w * 0.28, cy + w * 0.3), fill=(52, 42, 34, 255))
        wrap_draw(d, eye)
    return img.filter(ImageFilter.GaussianBlur(0.6))


def main():
    print("generating forest textures...")
    save(ground(), "ground")
    save(bark(), "bark")
    save(birch(), "birch")
    save(stone(), "stone")
    save(ruin(), "ruin")
    save(stone(131, (86, 84, 80), (36, 36, 38)), "rock")
    save(grass(), "grass")
    save(mist(), "mist")
    save(clouds(), "clouds")
    save(moon(), "moon")
    save(flesh(), "flesh")
    save(proj_skull(), "proj_skull")
    save(pick_health(), "pick_health")
    save(pick_ammo(), "pick_ammo")
    save(gun_rust(), "gun_rust")
    save(feathers(), "feathers")
    save(skin(), "skin")
    save(fur(), "fur")
    save(old_wood(), "old_wood")
    save(steel(), "steel")
    print("done.")


if __name__ == "__main__":
    main()
