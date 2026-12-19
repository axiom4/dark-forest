#!/usr/bin/env python3
"""App icon: night forest, moon, pines, two eyes. Draws it and writes the files the stores want.
   python3 tools/make_icon.py   (needs Pillow)
   iOS:     ios/Assets.xcassets/AppIcon.appiconset/icon.png  (1024, opaque)
   desktop: assets/icon/icon.png (window), icon.ico (Windows exe), icon.icns (macOS bundle)
   Android: android/app/src/main/res/mipmap-*/ic_launcher_{background,foreground}.png (adaptive icon layers)"""
import os, random
from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
S = 2048                                   # drawn at 2x, then reduced
K = S / 1024.0

def px(v): return int(round(v * K))

def pine(d, cx, base, h, w, col):
    """a pine: a trunk and four stacked triangles, tip at base-h"""
    d.rectangle([px(cx - w * 0.06), px(base - h * 0.10), px(cx + w * 0.06), px(base)], fill=col)
    tiers = 4
    for i in range(tiers):
        top = base - h + h * 0.80 * i / tiers
        bot = top + h * 0.34
        half = w * (0.30 + 0.70 * (i + 1) / tiers) / 2
        d.polygon([(px(cx), px(top)), (px(cx - half), px(bot)), (px(cx + half), px(bot))], fill=col)

def background():
    im = Image.new("RGB", (S, S))
    d = ImageDraw.Draw(im)
    for y in range(S):                      # sky: dark teal, a little lighter near the horizon
        t = y / (S - 1)
        d.line([(0, y), (S, y)], fill=(int(8 + 14 * t), int(22 + 30 * t), int(26 + 30 * t)))
    glow = Image.new("RGB", (S, S), (0, 0, 0))
    g = ImageDraw.Draw(glow)
    g.ellipse([px(680 - 300), px(300 - 300), px(680 + 300), px(300 + 300)], fill=(40, 90, 80))
    glow = glow.filter(ImageFilter.GaussianBlur(px(110)))
    im = ImageChops.add(im, glow)
    d = ImageDraw.Draw(im)
    d.ellipse([px(680 - 105), px(300 - 105), px(680 + 105), px(300 + 105)], fill=(214, 232, 218))
    far = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    f = ImageDraw.Draw(far)
    for cx, h, w in [(120, 430, 250), (300, 330, 200), (470, 380, 220), (610, 300, 180), (790, 360, 210), (940, 420, 240)]:
        pine(f, cx, 840, h, w, (20, 52, 52, 255))
    im.paste(far, (0, 0), far)
    fog = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(fog).rectangle([0, px(640), S, px(800)], fill=(70, 130, 120, 120))
    fog = fog.filter(ImageFilter.GaussianBlur(px(50)))
    im.paste(fog, (0, 0), fog)
    return im

def foreground():
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rectangle([0, px(860), S, S], fill=(4, 10, 10, 255))                      # ground
    for cx, h, w in [(150, 760, 360), (880, 820, 400), (500, 620, 260)]:
        pine(d, cx, 900, h, w, (4, 10, 10, 255))
    random.seed(7)
    for _ in range(90):                                                          # grass blades on the ground line
        x = random.uniform(0, 1024)
        hgt = random.uniform(20, 60)
        d.polygon([(px(x), px(870)), (px(x + 6), px(870)), (px(x + random.uniform(-14, 14)), px(870 - hgt))], fill=(4, 10, 10, 255))
    eyes = Image.new("RGBA", (S, S), (0, 0, 0, 0))                               # two eyes between the trees
    e = ImageDraw.Draw(eyes)
    for ex in (452, 548):
        e.ellipse([px(ex - 22), px(652 - 13), px(ex + 22), px(652 + 13)], fill=(230, 214, 120, 255))
    halo = eyes.filter(ImageFilter.GaussianBlur(px(16)))
    im.alpha_composite(halo)
    im.alpha_composite(eyes)
    return im

def save(img, path, size):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.resize((size, size), Image.LANCZOS).save(path)

bg, fg = background(), foreground()

full = bg.convert("RGBA")
full.alpha_composite(fg)
save(full.convert("RGB"), os.path.join(ROOT, "ios/Assets.xcassets/AppIcon.appiconset/icon.png"), 1024)

for name, px_ in [("mdpi", 108), ("hdpi", 162), ("xhdpi", 216), ("xxhdpi", 324), ("xxxhdpi", 432)]:
    d = os.path.join(ROOT, "android/app/src/main/res/mipmap-" + name)
    save(bg.convert("RGB"), os.path.join(d, "ic_launcher_background.png"), px_)
    save(fg, os.path.join(d, "ic_launcher_foreground.png"), px_)
# desktop: window icon (png), Windows .ico, macOS .icns (for a .app bundle: Info.plist CFBundleIconFile)
big = full.convert("RGBA")
save(big, os.path.join(ROOT, "assets/icon/icon.png"), 256)
big.resize((256, 256), Image.LANCZOS).save(os.path.join(ROOT, "assets/icon/icon.ico"), sizes=[(s, s) for s in (16, 32, 48, 64, 128, 256)])
big.resize((1024, 1024), Image.LANCZOS).save(os.path.join(ROOT, "assets/icon/icon.icns"))
print("icons written")
