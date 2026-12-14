#!/usr/bin/env python3
"""DARK FOREST sky, fog and sprite textures in assets/textures/: clouds, moon, fog puff,
skull projectile, potion, ammo crate. The surfaces are in gen_hd_textures.py.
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


def main():
    print("generating forest textures...")
    save(mist(), "mist")
    save(clouds(), "clouds")
    save(moon(), "moon")
    save(proj_skull(), "proj_skull")
    save(pick_health(), "pick_health")
    save(pick_ammo(), "pick_ammo")
    print("done.")


if __name__ == "__main__":
    main()
