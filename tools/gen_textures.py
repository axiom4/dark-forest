#!/usr/bin/env python3
"""Common functions (noise, saving) for tools/gen_forest_textures.py.

The game textures are generated with:  python3 tools/gen_forest_textures.py
"""
import math
import os
from PIL import Image

S = 256
OUT = os.path.join(os.path.dirname(__file__), "..", "assets", "textures")


# ---------------------------------------------------------------- noise ----

def _hash(x, y, seed):
    h = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0x7fffffff
    h = ((h ^ (h >> 13)) * 1274126177) & 0x7fffffff
    return (h ^ (h >> 16)) / 0x7fffffff


def vnoise(x, y, seed=0):
    """2D value noise with smoothstep interpolation"""
    xi, yi = math.floor(x), math.floor(y)
    fx, fy = x - xi, y - yi
    fx = fx * fx * (3 - 2 * fx)
    fy = fy * fy * (3 - 2 * fy)
    a = _hash(xi, yi, seed)
    b = _hash(xi + 1, yi, seed)
    c = _hash(xi, yi + 1, seed)
    d = _hash(xi + 1, yi + 1, seed)
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy


def fbm(x, y, octaves=4, seed=0, freq=1.0):
    v, amp, tot = 0.0, 1.0, 0.0
    for o in range(octaves):
        v += amp * vnoise(x * freq, y * freq, seed + o * 17)
        tot += amp
        amp *= 0.5
        freq *= 2.0
    return v / tot


def clamp(v, lo=0, hi=255):
    return max(lo, min(hi, int(v)))


def new_img():
    return Image.new("RGBA", (S, S))


def save(img, name):
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".png")
    img.save(path)
    print("  wrote", path)

