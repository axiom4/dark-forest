"""The hero's body in hero.blend: a real human anatomy, dressed and textured, on the skeleton that is already there.

Body, clothes, hair and photographic textures are MakeHuman's (CC0, see assets/models/player/SOURCES.md).
Here they are shaped (jaw, muscles), fitted to the joints of gen_hero_rig.py, split into the parts src/player.c moves,
and their textures painted: torn shirt, grime, stubble, cuts. Skeleton, actions, grips and gauntlet are not touched.

Usage:  blender -b --factory-startup -P tools/gen_hero_human.py -- SOURCES [--mesh]     (about a minute; edits hero.blend;
                                                                                  --mesh: seconds, the textures stay)
        blender -b --factory-startup -P tools/gen_hero_blend.py                 (then hero.iqm)
SOURCES: a folder with mpfb2's src/mpfb/data as "data" and the unpacked system assets pack as "sys".
"""
import gzip, json, math, os, sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

DIR = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, DIR)
import gen_hero_rig as R  # noqa: E402

SRC = sys.argv[sys.argv.index("--") + 1]
ROOT = os.path.dirname(DIR)
BLEND = os.path.join(ROOT, "assets", "models", "player", "hero.blend")
TEX = os.path.join(ROOT, "assets", "textures")
SKULL = (0, 1.722, 0.026)                               # where the skull turns on the neck: the eyes at 1.77
CUT = 1.34                                              # as gen_hero_model.py: torso below, shoulders and chest above
MORPH = {"macrodetails/caucasian-male-young": 1.0, "macrodetails/universal-male-young-averagemuscle-averageweight": 0.35,
         "macrodetails/universal-male-young-maxmuscle-averageweight": 0.65,
         "chin/chin-width-incr": 0.45, "chin/chin-prominent-incr": 0.45, "chin/chin-cleft-incr": 0.55, "chin/chin-height-incr": 0.35,
         "chin/chin-bones-incr": 0.35, "head/head-rectangular": 0.45, "head/head-scale-vert-incr": 0.15, "forehead/forehead-trans-forward": 0.2,
         "eyebrows/eyebrows-trans-down": 0.35, "eyebrows/eyebrows-trans-forward": 0.4, "nose/nose-scale-vert-incr": 0.2,
         "mouth/mouth-scale-horiz-incr": 0.25, "mouth/mouth-upperlip-volume-decr": 0.4,
         **{f"cheek/{s}-cheek-bones-incr": 0.3 for s in "lr"}, **{f"cheek/{s}-cheek-volume-decr": 0.3 for s in "lr"},
         **{f"eyes/{s}-eye-height2-decr": 0.35 for s in "lr"}}
FINGER = {"index": "index", "middle": "middle", "ring": "ring", "little": "pinky", "thumb": "thumb"}


# ---- reading the sources ----------------------------------------------------

def obj(path):
    """vertices, uvs, faces as (vertex indices, uv indices, group)"""
    v, vt, f, g = [], [], [], ""
    with open(path) as fh:
        for line in fh:
            w = line.split()
            if not w:
                continue
            if w[0] == "v":
                v.append([float(x) for x in w[1:4]])
            elif w[0] == "vt":
                vt.append([float(x) for x in w[1:3]])
            elif w[0] == "g":
                g = w[1]
            elif w[0] == "f":
                c = [x.split("/") for x in w[1:]]
                f.append(([int(x[0]) - 1 for x in c], [int(x[1]) - 1 for x in c], g))
    return np.array(v), np.array(vt), f


def morphed():
    v, vt, f = obj(os.path.join(SRC, "data/3dobjs/base.obj"))
    for name, k in MORPH.items():
        with gzip.open(os.path.join(SRC, "data/targets", name + ".target.gz"), "rt") as fh:
            for line in fh:
                w = line.split()
                if len(w) == 4 and w[0] != "#":
                    v[int(w[0])] += k * np.array([float(x) for x in w[1:]])
    return v, vt, f


def fitted(name, base):
    """a piece of clothing on the body: vertices, uvs, faces, and the three body vertices (and weights) each hangs on"""
    path = os.path.join(SRC, "sys", name)
    ref, w, off, scale, rows = [], [], [], [1, 1, 1], False
    with open(path + ".mhclo") as fh:
        for line in fh:
            t = line.split()
            if not t or t[0] == "#":
                continue
            if t[0] in ("x_scale", "y_scale", "z_scale"):
                k = "xyz".index(t[0][0])
                scale[k] = abs(base[int(t[1])][k] - base[int(t[2])][k]) / float(t[3])
            elif t[0] == "verts":
                rows = not ref
            elif t[0] == "delete_verts":
                break
            elif rows and len(t) in (1, 9):
                n = [float(x) for x in t]
                ref.append([int(x) for x in n[:3]] if len(t) == 9 else [int(n[0])] * 3)
                w.append(n[3:6] if len(t) == 9 else [1, 0, 0])
                off.append(n[6:9] if len(t) == 9 else [0, 0, 0])
    ref, w = np.array(ref), np.array(w)
    v, vt, f = obj(path + ".obj")
    assert len(v) == len(ref), (name, len(v), len(ref))
    return (base[ref] * w[:, :, None]).sum(1) + np.array(off) * scale, vt, f, ref, w


# ---- from the source's pose to the rest pose of our skeleton -------------------

def bl(p):
    """decimetres, Y up, facing +Z -> metres in Blender (hero's left +X, ahead -Y)"""
    p = np.asarray(p)
    return np.stack([p[..., 0], -p[..., 2], p[..., 1]], -1) * 0.1


def unit(a):
    return a / np.linalg.norm(a)


def frame(d, side):
    """columns: along d, side made square to it, the third"""
    d = unit(d)
    s = unit(side - d * side.dot(d))
    return np.stack([d, s, np.cross(d, s)], 1)


def placing(joint):
    """per bone of the source: 3x4 matrix taking its flesh onto our bone; joint(name) -> position in the source"""
    B = lambda *p: np.array(R.B(*p))
    hip, sho = joint("l-upper-leg"), joint("l-shoulder")
    k = (R.SHY - 0.92) / (sho[2] - hip[2])                                 # height of the trunk: the scale of the whole body
    print("scale %.3f, shoulder half width %.3f -> %.3f" % (k, sho[0] * k, R.SHX))
    out = {}

    def put(name, a, lin, b):
        out[name] = np.hstack([lin, (b - lin @ a)[:, None]])
    spine = joint("spine-3")
    trunk_at = B(0, 0.92 + (spine[2] - hip[2]) * k, 0.045)
    for n in ("pelvis", "spine_01", "spine_02", "spine_03", "Root"):
        put(n, spine, np.eye(3) * k, trunk_at)
    skull = joint("head")
    put("head", skull, np.eye(3) * k, B(*SKULL))
    put("neck_01", (joint("neck") + skull) / 2, np.eye(3) * k, (B(*SKULL) + out["spine_03"] @ np.append(joint("neck"), 1)) / 2)
    lateral, ahead = np.array([1.0, 0, 0]), np.array([0, -1.0, 0])
    for m, s, n in (("l", -1, "L"), ("r", 1, "R")):
        J = lambda q: joint(f"{m}-{q}")

        def bone(name, a, b, c, d, side0, side1, wide=k):
            F, G = frame(b - a, side0), frame(d - c, side1)
            put(name, a, G @ np.diag([np.linalg.norm(d - c) / np.linalg.norm(b - a), wide, wide]) @ F.T, c)
        S = B(s * (R.SHX - 0.012), R.SHY - 0.024, R.SHZ)          # the flesh hangs a little below the joint
        E, W = B(s * R.SHX, R.ELBOW, R.SHZ), B(s * R.SHX, R.WRIST, R.SHZ)
        put("clavicle_" + m, J("shoulder"), np.eye(3) * k, S)
        bone("upperarm_" + m, J("shoulder"), J("elbow"), S, E, ahead, ahead)
        ch = R.chains(s)
        ch = {q: [np.array(p) for p in pts] for q, pts in ch.items()}
        src = {q: [J(f"finger-{i}-{j}") for j in (1, 2, 3, 4)] for i, q in enumerate(("thumb", "index", "middle", "ring", "little"), 1)}
        across0, across1 = src["little"][0] - src["index"][0], ch["little"][0] - ch["index"][0]
        bone("lowerarm_" + m, J("elbow"), J("hand"), E, W, ahead, ahead)
        bone("wrist_" + m, J("elbow"), J("hand"), E, W, -across0, -across1)
        mid0, mid1 = (src["middle"][0] + src["ring"][0]) / 2, (ch["middle"][0] + ch["ring"][0]) / 2
        bone("hand_" + m, J("hand"), mid0, W, mid1, across0, across1)
        for q, f in FINGER.items():
            for i in range(3):
                bone(f"{f}_0{i + 1}_{m}", src[q][i], src[q][i + 1], ch[q][i], ch[q][i + 1], across0, across1, k * 0.95)
        H, K, A = B(s * 0.098, 0.92, 0), B(s * 0.11, 0.44, 0), B(s * 0.11, 0.09, 0.01)
        bone("thigh_" + m, J("upper-leg"), J("knee"), H, K, ahead, ahead)
        bone("calf_" + m, J("knee"), J("ankle"), K, A, ahead, ahead)
        for n_ in ("foot_", "ball_"):
            put(n_ + m, J("ankle"), np.eye(3) * k, A)
    return out


def ours(n, z):
    """bone of the source -> our bones, with shares; z: height in the rest pose"""
    base, _, side = n.rpartition("_")
    side = {"l": ".L", "r": ".R"}.get(side)
    if not side:
        return {"pelvis": {"hips": 1}, "Root": {"hips": 1}, "spine_01": {"spine": 1}, "spine_02": {"spine": 0.4, "chest": 0.6},
                "spine_03": {"chest": 1}, "neck_01": {"neck": 1}, "head": {"head": 1}}[n]
    if base in ("lowerarm", "wrist"):
        t = float(R.ramp(z, 1.02, 0.08))
        return {"forearm" + side: t, "twist" + side: 1 - t}
    if base[:-3] in FINGER.values():
        q = next(a for a, b in FINGER.items() if b == base[:-3])
        return {f"{q}{base[-1]}{side}": 1}
    return {{"clavicle": "clavicle", "upperarm": "upperarm", "hand": "hand", "thigh": "thigh", "calf": "shin", "foot": "foot", "ball": "foot"}[base] + side: 1}


class Body:
    def __init__(self):
        self.v, self.vt, self.f = morphed()
        groups = {}
        for c, _, g in self.f:
            if g.startswith("joint-"):
                groups.setdefault(g[6:], set()).update(c)
        at = {g: bl(self.v[sorted(c)]).mean(0) for g, c in groups.items()}
        self.M = placing(lambda n: at[n])
        with open(os.path.join(SRC, "data/rigs/standard/weights.game_engine.json")) as fh:
            w = json.load(fh)["weights"]
        self.names = [n for n in self.M]
        self.W = np.zeros((len(self.v), len(self.names)))
        for n, rows in w.items():
            for i, x in rows:
                self.W[i, self.names.index(n)] += x
        # towards the wrist the forearm turns with the hand
        p = bl(self.v)
        for m in "lr":
            a, b = at[f"{m}-elbow"], at[f"{m}-hand"]
            t = np.clip((p - a) @ (b - a) / ((b - a) @ (b - a)), 0, 1)
            i, j = self.names.index("lowerarm_" + m), self.names.index("wrist_" + m)
            self.W[:, j] = self.W[:, i] * t
            self.W[:, i] *= 1 - t
        self.W /= np.maximum(self.W.sum(1, keepdims=True), 1e-9)

    def rest(self, p, W):
        """points of the source moved onto our skeleton"""
        M = np.stack([self.M[n] for n in self.names])
        q = np.hstack([bl(p), np.ones((len(p), 1))])
        return np.einsum("vb,bij,vj->vi", W, M, q)

    def wear(self, name):
        v, vt, f, ref, w = fitted(name, self.v)
        W = (self.W[ref] * w[:, :, None]).sum(1)
        W = np.maximum(W, 0)
        W /= W.sum(1, keepdims=True)
        return self.rest(v, W), W, vt, f


# ---- meshes -----------------------------------------------------------------

def mesh(name, v, W, vt, faces, names, mat):
    """a Blender object with uvs and the weights of our bones"""
    used = sorted({i for c, _ in faces for i in c})
    new = {i: k for k, i in enumerate(used)}
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v[i]) for i in used], [], [[new[i] for i in c] for c, _ in faces])
    uv = me.uv_layers.new(name="uv")
    uv.data.foreach_set("uv", np.array([vt[i] for _, t in faces for i in t]).ravel())
    me.materials.append(mat)
    me.polygons.foreach_set("use_smooth", [True] * len(me.polygons))
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    if isinstance(W, dict):                                                 # one rule for all
        W = [W] * len(v)
    groups = {}
    for i in used:
        share = W[i]
        if not isinstance(share, dict):
            share = {}
            for j in np.nonzero(W[i] > 0.004)[0]:
                for n, k in ours(names[j], v[i][2]).items():
                    share[n] = share.get(n, 0) + k * W[i][j]
        for n, k in share.items():
            if k > 0.002:
                (groups.get(n) or groups.setdefault(n, ob.vertex_groups.new(name=n))).add([new[i]], float(k), "REPLACE")
    me.update()
    return ob


def material(name, tex, alpha=False, rough=0.8, tint=(1, 1, 1)):
    """the texture assets/textures/<tex>.png; tint multiplies it in the game"""
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    m["tex"] = tex
    m.diffuse_color = (*tint, 1)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Roughness"].default_value = rough
    t = nt.nodes.get("tex") or nt.nodes.new("ShaderNodeTexImage")
    t.name = "tex"
    t.image = bpy.data.images.load(os.path.join(TEX, tex + ".png"), check_existing=True)
    t.image.filepath = f"//../../textures/{tex}.png"
    nt.links.new(t.outputs["Color"], b.inputs["Base Color"])
    if alpha:
        nt.links.new(t.outputs["Alpha"], b.inputs["Alpha"])
    return m


# ---- painting ---------------------------------------------------------------

def noise(p, f, seed=0):
    """smooth value noise 0..1 at points p (n, 3), f cells per metre"""
    q = p * f + 100.0 + seed * 17.3
    i = np.floor(q).astype(np.int64)
    t = q - i
    t = t * t * (3 - 2 * t)
    out = 0
    for c in range(8):
        d = np.array([c & 1, c >> 1 & 1, c >> 2])
        n = i + d
        h = (n[:, 0] * 73856093 ^ n[:, 1] * 19349663 ^ n[:, 2] * 83492791 ^ seed * 2654435) & 0x7fffffff
        h = (h * 1103515245 + 12345 & 0x7fffffff) >> 8
        out = out + np.prod(np.where(d, t, 1 - t), 1) * (h % 4096 / 4095.0)
    return out


def fbm(p, f, seed=0):
    return (noise(p, f, seed) * 4 + noise(p, f * 2.1, seed + 1) * 2 + noise(p, f * 4.3, seed + 2)) / 7


def soft(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def tear(p):
    """> 0 (metres) where the shirt is gone: the left sleeve, ripped off a hand below the shoulder, ragged. Whole on chest and
    shoulder: bare skin there, seen from the eyes, looked like a severed arm"""
    x, z = p[:, 0], p[:, 2]
    rag = 0.060 * (fbm(p, 22, 3) - 0.5) + 0.030 * (noise(p, 95, 5) - 0.5)
    return np.where((x > 0.160) & (z > 1.26), 1.355 - z + rag, -0.10)


def image(path):
    im = bpy.data.images.load(path)
    w, h = im.size
    a = np.empty(w * h * 4, np.float32)
    im.pixels.foreach_get(a)
    bpy.data.images.remove(im)
    return a.reshape(h, w, 4)


def save(name, a):
    h, w = a.shape[:2]
    im = bpy.data.images.new(name, w, h, alpha=True)
    im.alpha_mode = "CHANNEL_PACKED"
    im.pixels.foreach_set(np.clip(a, 0, 1).astype(np.float32).ravel())
    im.filepath_raw = os.path.join(TEX, name + ".png")
    im.file_format = "PNG"
    im.save()
    bpy.data.images.remove(im)


def bake(ob, size, normal=None, mask=None):
    """maps in the uvs of ob: position, normal, normal with the detail map, occlusion"""
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    m = bpy.data.materials.new("bake")
    m.use_nodes = True
    nt = m.node_tree
    out, em = nt.nodes["Material Output"], nt.nodes.new("ShaderNodeEmission")
    geo, tgt = nt.nodes.new("ShaderNodeNewGeometry"), nt.nodes.new("ShaderNodeTexImage")
    ao = nt.nodes.new("ShaderNodeAmbientOcclusion")
    ao.inputs["Distance"].default_value, ao.samples = 0.04, 8
    nt.links.new(em.outputs[0], out.inputs["Surface"])
    nt.nodes.active = tgt
    todo = [("pos", geo.outputs["Position"], 1), ("nrm", geo.outputs["Normal"], 1), ("ao", ao.outputs["AO"], 8)]
    if normal:
        t, n = nt.nodes.new("ShaderNodeTexImage"), nt.nodes.new("ShaderNodeNormalMap")
        t.image = bpy.data.images.load(normal)
        t.image.colorspace_settings.name = "Non-Color"
        nt.links.new(t.outputs["Color"], n.inputs["Color"])
        todo.append(("fine", n.outputs["Normal"], 1))
    if mask is not None:
        ob.data.attributes.new("mask", "FLOAT", "FACE").data.foreach_set("value", mask)
        a = nt.nodes.new("ShaderNodeAttribute")
        a.attribute_name = "mask"
        todo.append(("mask", a.outputs["Fac"], 1))
    old = ob.data.materials[0]
    ob.data.materials[0] = m
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    maps = {}
    for name, sock, spp in todo:
        im = bpy.data.images.new(name, size, size, float_buffer=True)
        im.colorspace_settings.name = "Non-Color"
        tgt.image = im
        sc.cycles.samples = spp
        nt.links.new(sock, em.inputs["Color"])
        bpy.ops.object.bake(type="EMIT", margin=12)
        a = np.empty(size * size * 4, np.float32)
        im.pixels.foreach_get(a)
        maps[name] = a.reshape(-1, 4)[:, :3].astype(np.float64)
        bpy.data.images.remove(im)
    ob.data.materials[0] = old
    bpy.data.materials.remove(m)
    return maps


def shade(m):
    """what the maps say of folds and pores, as light from above: the game has no normal maps"""
    k = 0.45 + 0.55 * m["ao"][:, 0]
    if "fine" in m:
        d = m["fine"] - m["nrm"]
        k = k * np.clip(1 + 0.9 * d[:, 2] - 0.35 * d[:, 1] + 0.25 * d[:, 0], 0.45, 1.5)
    return k[:, None]


def scratch(p, a, b, w, seed=0):
    """0..1: a cut from a to b (x, z seen from the front), w wide"""
    a, b = np.array(a), np.array(b)
    q = p[:, [0, 2]] + 0.004 * (np.stack([noise(p, 60, seed), noise(p, 60, seed + 1)], 1) - 0.5)
    t = np.clip((q - a) @ (b - a) / ((b - a) @ (b - a)), 0, 1)
    d = np.linalg.norm(q - a - t[:, None] * (b - a), axis=1)
    return soft(-d, -w * np.sqrt(np.maximum(0.05, np.sin(math.pi * np.clip(t, 0.02, 0.98)))), 0) * (p[:, 1] < 0.02)


def over(c, colour, k):
    return c * (1 - k[:, None]) + np.array(colour) * k[:, None]


BLOOD = (0.27, 0.030, 0.020)


def paint_skin(src, m, eye):
    c = src[..., :3].reshape(-1, 3).astype(np.float64)
    p = m["pos"]
    x, z = np.abs(p[:, 0]), p[:, 2] - eye
    lips = soft(c[:, 0] - c[:, 1], 0.28, 0.36) * (x < 0.035) * (np.abs(z + 0.075) < 0.025)
    grey = c.mean(1, keepdims=True)
    c = (grey + (c - grey) * 0.92) * np.array([0.80, 0.74, 0.70])            # weathered, not pink
    head = soft(z, -0.17, -0.13)
    jaw = np.interp(x, [0, 0.022, 0.045, 0.075], [-0.047, -0.050, -0.066, -0.030])
    beard = soft(jaw - z, -0.006, 0.014) * head * (p[:, 1] < 0.035) * (1 - lips) * soft(z, -0.150, -0.120)
    speck = noise(p, 1500, 11) * 0.5 + noise(p, 2600, 12) * 0.5
    c *= 1 - (beard * (0.30 + 0.32 * soft(speck, 0.40, 0.75)) * (0.7 + 0.5 * fbm(p, 55, 13)))[:, None] * np.array([0.95, 0.90, 0.82])
    c *= 1 - 0.22 * (soft(-np.abs(z + 0.016), -0.012, 0) * (x > 0.012) * (x < 0.05) * (p[:, 1] < -0.02))[:, None]   # tired eyes
    dirt = soft(fbm(p, 14, 21), 0.50, 0.78) * 0.45 + soft(fbm(p, 70, 24), 0.60, 0.80) * 0.25
    c *= 1 - dirt[:, None] * np.array([0.55, 0.62, 0.70])
    c *= shade(m) * (0.94 + 0.12 * noise(p, 420, 31))[:, None]
    e = eye
    cuts = [((-0.062, e - 0.018), (-0.030, e - 0.052), 0.0022), ((-0.066, e - 0.030), (-0.040, e - 0.060), 0.0018),
            ((-0.050, e - 0.012), (-0.034, e - 0.028), 0.0010), ((0.020, e + 0.056), (0.046, e + 0.036), 0.0015), ((0.030, e - 0.088), (0.040, e - 0.070), 0.0012),
            ((0.075, 1.425), (0.165, 1.375), 0.0030), ((0.080, 1.400), (0.170, 1.345), 0.0034), ((0.090, 1.372), (0.165, 1.320), 0.0028),
            ((0.120, 1.27), (0.160, 1.21), 0.0026), ((0.215, 1.36), (0.250, 1.31), 0.0030), ((0.210, 1.34), (0.246, 1.285), 0.0026)]
    for i, (a, b, w) in enumerate(cuts):
        c = over(c, (0.36, 0.13, 0.10), scratch(p, a, b, w * 3.2, i) * 0.55)       # sore edges
        c = over(c, BLOOD, scratch(p, a, b, w, i) * 0.95)
        run = np.array([b[0], b[1]])                                              # the blood runs down
        q = p[:, 0] - run[0] + 0.010 * (noise(p, 60, i) - 0.5)
        c = over(c, BLOOD, soft(-np.abs(q), -w * 0.6, 0) * (p[:, 2] < run[1]) * soft(p[:, 2] - run[1], -w * 9, -w * 2) * (i in (1, 6, 9)) * (p[:, 1] < 0.02) * 0.85)
    c = over(c, BLOOD, soft(fbm(p, 60, 41), 0.70, 0.76) * soft(p[:, 0], 0.03, 0.10) * soft(p[:, 2], 1.15, 1.30) * (p[:, 2] < 1.5) * 0.8)
    return np.hstack([c, np.ones((len(c), 1))])


def paint_cloth(src, m):
    c = src[..., :3].reshape(-1, 3).astype(np.float64)
    p = m["pos"]
    grey = c.mean(1, keepdims=True)
    shirt = (m["mask"][:, :1] > 0.5).astype(float)
    blue = (grey + (c - grey) * 1.10) * np.array([1.20, 1.22, 1.18])
    brown = grey * np.array([1.02, 0.90, 0.76])                               # trousers and belt
    c = blue * shirt + brown * (1 - shirt)
    worn = soft(fbm(p, 9, 51), 0.45, 0.75)
    c = c * (1 - 0.30 * worn[:, None] * np.array([0.7, 0.8, 1.0]))
    mud = soft(fbm(p, 18, 54), 0.42, 0.70) * (0.35 + 0.65 * soft(-p[:, 2], -0.55, -0.12)) * 0.6
    c = over(c, (0.155, 0.115, 0.080), mud)
    c *= shade(m) * (0.92 + 0.16 * noise(p, 700, 57))[:, None]
    t = tear(p)
    c *= 1 - 0.35 * soft(t, -0.012, 0)[:, None]
    thread = noise(p * np.array([1, 1, 0.12]), 520, 61)
    keep = np.where(t < -0.006, 1.0, (t < 0.010 * (thread - 0.35)).astype(float))    # a fringe of threads
    front = p[:, 1] < 0.05
    c = over(c, BLOOD, soft(fbm(p, 26, 71) + 0.9 * t + 0.10 * (noise(p, 160, 72) - 0.5), 0.56, 0.72) * front * (p[:, 2] > 1.0) * 0.80)
    c = over(c, BLOOD, soft(fbm(p, 75, 74), 0.73, 0.78) * front * 0.8)            # spatter
    for i, (a, b, w) in enumerate([((-0.150, 0.70), (-0.095, 0.66), 0.006), ((-0.155, 0.67), (-0.10, 0.625), 0.005), ((0.085, 0.47), (0.145, 0.445), 0.007),
                                   ((-0.10, 1.20), (-0.045, 1.15), 0.005), ((-0.235, 1.30), (-0.20, 1.25), 0.005)]):
        c = over(c, BLOOD, scratch(p, a, b, w * 3.5, 80 + i) * 0.45)
        c = over(c, (0.035, 0.016, 0.014), scratch(p, a, b, w, 80 + i))           # rips
    return np.hstack([c, keep[:, None]])


def paint_gear():
    """one image: boots, eye, eyebrow, eyelash, leather, steel; SLOT says where"""
    a = np.zeros((1024, 1024, 4), np.float32)
    def put(slot, im):
        x, y, w = (int(round(q * 1024)) for q in SLOT[slot])
        k = im.shape[0] // w
        im = im[:w * k, :w * k].reshape(w, k, w, k, 4).mean((1, 3)) if k > 1 else im
        a[y:y + w, x:x + w] = im
    boot = image(os.path.join(SRC, "sys/clothes/shoes01/shoes01_diffuse.png"))
    g = boot[..., :3].mean(2, keepdims=True)
    boot[..., :3] = g * (0.62, 0.42, 0.27)
    boot[..., 3] = 1
    put("boot", boot)
    eye = image(os.path.join(SRC, "sys/eyes/materials/brown_eye.png"))
    eye[..., :3] *= 0.86
    eye[..., 3] = 1
    put("eye", eye)
    brow = image(os.path.join(SRC, "sys/eyebrows/eyebrow010/eyebrow010.png"))
    brow[..., :3] = brow[..., :3] * 0.35 + 0.02
    brow[..., 3] = np.clip(brow[..., 3] * 1.7, 0, 1)
    put("brow", brow)
    lash = image(os.path.join(SRC, "sys/eyelashes/eyelashes01/eyelashes01.png"))
    lash[..., :3] = 0.03
    put("lash", lash)
    yy, xx = np.mgrid[0:512, 0:512] / 512.0
    q = np.stack([xx.ravel(), yy.ravel(), np.zeros(512 * 512)], 1)
    n, fine = fbm(q, 9, 91).reshape(512, 512, 1), noise(q, 130, 94).reshape(512, 512, 1)
    crack = soft(fbm(q * np.array([1, 0.35, 1]), 45, 96), 0.60, 0.72).reshape(512, 512, 1)
    edge = soft(np.abs(xx - 0.5), 0.36, 0.46)[..., None]                       # stitched, darker borders
    stitch = ((np.abs(np.abs(xx - 0.5) - 0.38) < 0.018) & (yy * 24 % 1 < 0.6))[..., None]
    leather = np.array([0.30, 0.175, 0.095]) * (0.55 + 0.6 * n + 0.25 * fine) * (1 - 0.45 * crack) * (1 - 0.45 * edge)
    leather = np.where(stitch, np.array([0.42, 0.33, 0.22]), leather)
    put("leather", np.concatenate([leather, np.ones((512, 512, 1))], 2))
    steel = np.array([0.52, 0.51, 0.48]) * (0.55 + 0.7 * n + 0.2 * fine)
    steel = steel * (1 - 0.5 * crack) + np.array([0.22, 0.12, 0.06]) * 0.5 * crack
    put("steel", np.concatenate([steel, np.ones((512, 512, 1))], 2))
    return a


SLOT = {"boot": (0, 0, 0.5), "eye": (0.5, 0, 0.25), "lash": (0.75, 0, 0.25), "brow": (0.5, 0.25, 0.25), "leather": (0, 0.5, 0.5), "steel": (0.5, 0.5, 0.5)}


def slot(vt, name):
    x, y, w = SLOT[name]
    return np.array([x, y]) + np.clip(vt, 0.004, 0.996) * w


# ---- straps -------------------------------------------------------------------

def strap_runs():
    """the back holster's straps, points in the game's x, y, z; the paths of gen_hero_model.py"""
    hub = (0.012, 1.295, -0.12)
    return hub, [([(0.100, 0.985, -0.12), (0.098, 1.18, -0.12), (0.098, 1.34, -0.12), (0.100, 1.45, -0.08), (0.100, 1.56, 0.03), (0.07, 1.46, 0.16), (0.02, 1.34, 0.18), (-0.05, 1.18, 0.17), (-0.10, 0.99, 0.16)], 0.017),
                 ([hub, (0.052, 1.36, -0.12), (0.078, 1.45, -0.08), (0.100, 1.56, 0.03)], 0.014),
                 ([hub, (-0.075, 1.21, -0.11), (-0.150, 1.135, -0.04), (-0.165, 1.14, 0.04), (-0.10, 1.20, 0.16), (0.10, 1.27, 0.16), (0.175, 1.275, 0.03), (0.105, 1.285, -0.10), hub], 0.015)]


def straps(tree):
    """leather ribbons, a ring and buckles lying on what tree holds: vertices, uvs, faces"""
    V, T, F = [], [], []

    def lay(q):
        k = min(1.0, max(0.0, (q.z - 1.36) / 0.16))
        axis = Vector((q.x * k, 0.03, q.z + (1.38 - q.z) * k))
        d = (q - axis).normalized()
        hit, n, _, _ = tree.ray_cast(axis + d * 0.5, -d)
        assert hit, q
        return hit, (n if n.dot(d) > 0 else -n)

    def quads(rows, uv, where):
        a, w = len(V), len(rows[0])
        V.extend(p for r in rows for p in r)
        T.extend(slot(np.array(uv), where).tolist())
        F.extend([a + j * w + i, a + j * w + i + 1, a + (j + 1) * w + i + 1, a + (j + 1) * w + i] for j in range(len(rows) - 1) for i in range(w - 1))

    hub, runs = strap_runs()
    for keys, half in runs:
        k = [R.B(*p) for p in keys]
        pts = []
        for a, b in zip(k, k[1:]):
            n = max(2, int((b - a).length / 0.014))
            pts += [a.lerp(b, i / n) for i in range(n)]
        pts.append(k[-1])
        for _ in range(30):                                                  # rounds the corners
            pts = [pts[0]] + [(a + b * 2 + c) / 4 for a, b, c in zip(pts, pts[1:], pts[2:])] + [pts[-1]]
        on = [lay(q) for q in pts]
        for _ in range(4):                                                   # taut: does not follow every fold
            on = [on[0]] + [((a[0] + b[0] * 2 + c[0]) / 4 if ((a[0] + c[0]) / 2 - b[0]).dot(b[1]) > 0 else b[0], (a[1] + b[1] * 2 + c[1]).normalized())
                            for a, b, c in zip(on, on[1:], on[2:])] + [on[-1]]
        rows, uv, run = [], [], 0.0
        for i, (p, n) in enumerate(on):
            t = (on[min(i + 1, len(on) - 1)][0] - on[max(i - 1, 0)][0]).normalized()
            s = t.cross(n).normalized()
            run += (p - on[i - 1][0]).length if i else 0
            v = abs(run / 0.10 % 2 - 1)                                       # mirrored repeats inside its corner of the image
            rows.append([p + s * u * half + n * h for u, h in ((-1, -0.004), (-1, 0.0065), (0, 0.0085), (1, 0.0065), (1, -0.004))])
            uv += [(u, v) for u in (0.02, 0.08, 0.5, 0.92, 0.98)]
        quads(rows, uv, "leather")

    def ring(q, r, sides, thick):
        p, n = lay(R.B(*q))
        u = Vector((0, 0, 1)).cross(n).normalized()
        w = n.cross(u)
        rows, uv = [], []
        for i in range(sides + 1):
            a = math.tau * (i + 0.5) / sides
            e = u * math.cos(a) + w * math.sin(a)
            rows.append([p + n * 0.010 + e * r + (e * math.cos(b) + n * math.sin(b)) * thick for b in np.linspace(0, math.tau, 7)])
            uv += [(0.3 + 0.4 * i / sides, j / 6) for j in range(7)]
        quads(rows, uv, "steel")
    ring(hub, 0.022, 20, 0.0034)
    for q in ((0.099, 1.10, -0.12), (0.099, 1.225, -0.12), (-0.075, 1.21, -0.11), (0.100, 1.42, -0.09)):
        ring(q, 0.0215, 4, 0.0026)
    return V, T, F


# ---- putting it together --------------------------------------------------------

def paint(b, skin, body, cv, cvt, cf, eye, plain):
    """the four images of the hero"""
    all_skin = mesh("bake_skin", skin, {"hips": 1}, b.vt, body, b.names, plain)
    all_cloth = mesh("bake_cloth", cv, {"hips": 1}, cvt, cf, b.names, plain)
    save("hero_cloth", paint_cloth(image(os.path.join(SRC, "sys/clothes/male_casualsuit01/male_casualsuit01_diffuse.png")),
                                   bake(all_cloth, 2048, os.path.join(SRC, "sys/clothes/male_casualsuit01/male_casualsuit01_normal.png"), shirt_of(cv, cf))).reshape(2048, 2048, 4))
    all_cloth.hide_render = True                                             # the skin is bare where it shows
    save("hero_skin", paint_skin(image(os.path.join(SRC, "sys/skins/young_caucasian_male2/young_lightskinned_male_diffuse2.png")), bake(all_skin, 2048), eye).reshape(2048, 2048, 4))
    hair = image(os.path.join(SRC, "sys", HAIR + "_diffuse.png"))
    g = hair[..., :3].mean(2, keepdims=True)
    mean = (g * hair[..., 3:]).sum() / hair[..., 3].sum()
    hair[..., :3] = np.clip(0.30 + (g - mean) * 1.7, 0.05, 1) * HAIR_TINT
    save("hero_hair", hair.reshape(1024, 2, 1024, 2, 4).mean((1, 3)))
    save("hero_gear", paint_gear())
    for o in (all_skin, all_cloth):
        bpy.data.objects.remove(o)


def main():
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    rig = bpy.data.objects["hero_rig"]
    rig.data.pose_position = "REST"
    old = [o for o in bpy.data.objects if o.type == "MESH" and o.name != "handR" and not o.name.startswith("ref_")]
    for o in old:
        me = o.data
        bpy.data.objects.remove(o)
        bpy.data.meshes.remove(me)
    hidden = {o.name: o.hide_render for o in bpy.data.objects}
    for o in bpy.data.objects:                                               # neither gauntlet nor weapons in the occlusion
        o.hide_render = True

    b = Body()
    plain = bpy.data.materials.new("plain")
    skin = b.rest(b.v, b.W)
    body = [(c, t) for c, t, g in b.f if g == "body"]
    cv, cW, cvt, cf = b.wear("clothes/male_casualsuit01/male_casualsuit01")
    cf = [(c, t) for c, t, _ in cf]
    boots = b.wear("clothes/shoes01/shoes01")
    eyes = b.wear("eyes/high-poly/high-poly")
    eye = float(eyes[0][:, 2].mean())
    clear = image(os.path.join(SRC, "sys/eyes/materials/brown_eye.png"))[..., 3]
    n = clear.shape[0]
    eyes = (*eyes[:3], [f for f in eyes[3] if clear[tuple((eyes[2][f[1]].mean(0)[::-1] * n).astype(int) % n)] > 0.5])   # not the cornea
    side = [n[-2:] if n[-2] == "_" else "" for n in b.names]

    # the skin that can be seen; under what is left of the shirt it is pushed in
    t = tear(skin)
    N = normals(skin, body)
    trunk = b.W[:, [i for i, n in enumerate(b.names) if n.startswith(("spine", "pelvis", "clavicle"))]].sum(1)
    skin = skin - N * (0.018 * soft(-t, 0.004, 0.030) * soft(-skin[:, 2], -1.50, -1.44) * np.clip(trunk * 1.5, 0, 1))[:, None]
    right = b.W[:, [i for i, s in enumerate(side) if s == "_r"]].sum(1)

    arm = b.W[:, [i for i, n in enumerate(b.names) if n.endswith("_l") and n.split("_")[0] in ("upperarm", "lowerarm", "wrist", "hand", *FINGER.values())]].sum(1)

    def seen(c):
        x, y, z = skin[c].mean(0)
        if arm[c].max() > 0.5:
            return True
        if z < 1.05 or (x < 0.15 and right[c].max() > 0.5):
            return False
        return z > 1.50 and right[c].max() < 0.3 or t[c].max() > -0.035 or (abs(x) < 0.09 and y < 0 and z > 1.36)
    body = [(c, q) for c, q in body if seen(c)]

    if "--mesh" not in sys.argv:
        paint(b, skin, body, cv, cvt, cf, eye, plain)

    M = {"skin": material("hero_skin", "hero_skin", rough=0.55, tint=(0.80, 0.67, 0.60)), "cloth": material("hero_cloth", "hero_cloth", True, 0.9, (0.74, 0.70, 0.66)),
         "hair": material("hero_hair", "hero_hair", True, 0.6), "gear": material("hero_gear", "hero_gear", True, 0.6)}
    pieces = {}

    def split(v, W, vt, faces, which, mat):
        N = normals(v, faces)
        label = [which(f) for f in faces]
        for part in sorted({p for p in label if p}):
            own = [f for f, p in zip(faces, label) if p == part]
            ob = mesh(f"{part}~{len(pieces)}", v, W, vt, own, b.names, M[mat])
            used = sorted({i for c, _ in own for i in c})
            ob.data.normals_split_custom_set_from_vertices([tuple(N[i]) for i in used])
            pieces.setdefault(part, []).append(ob)

    def bone(W, c):
        return b.names[int(W[c].sum(0).argmax())]

    def flesh(f):
        n, z = bone(b.W, f[0]), skin[f[0]].mean(0)[2]
        base = n.split("_")[0]
        if base in ("upperarm", "lowerarm", "wrist", "hand", "thumb", "index", "middle", "ring", "pinky"):
            return {"upperarm": "uparmL", "lowerarm": "forearmL", "wrist": "forearmL"}.get(base, "handL")
        if b.W[f[0], b.names.index("upperarm_l")].max() > 0.002:             # all that moves with the arm is drawn, and posed, with it
            return "uparmL"
        return "head" if z > 1.60 else "chest" if z > CUT else "belly"

    def cloth(f):
        n, z = bone(cW, f[0]), cv[f[0]].mean(0)[2]
        base, s = n.split("_")[0], n[-1].upper()
        if base in ("upperarm", "lowerarm", "wrist", "hand"):
            if s == "L":                                                     # a stump of the left sleeve, round the arm that comes out of it
                return "uparmL" if z > 1.27 else None
            if z < R.WRIST + 0.055:                                          # the right one ends in the gauntlet
                return None
            return "uparmR" if base == "upperarm" else "sleeveR"
        if tear(cv[f[0]]).min() > 0.03:
            return None
        for s_ in "rl":
            if cW[f[0], b.names.index("upperarm_" + s_)].max() > 0.002:
                return "uparm" + s_.upper()
        if base in ("thigh", "calf", "foot"):
            return ("thigh" if base == "thigh" else "shin") + s
        return "hips" if z < 0.97 else "torso" if z < CUT else "shoulders"

    low = np.clip((1.05 - cv[:, 2]) / 0.08, 0, 1) * (cv[:, 0] < -0.15) * (cv[:, 2] > R.WRIST)   # the cuff goes into the gauntlet
    axis = np.array([-R.SHX, R.SHZ])
    off = cv[:, :2] - axis
    far = np.linalg.norm(off, axis=1)
    sleeve = cW[:, [i for i, n in enumerate(b.names) if n in ("lowerarm_r", "wrist_r")]].sum(1) > 0.5
    k = np.where(sleeve & (low > 0), 1 - low * (1 - np.minimum(1, 0.030 / np.maximum(far, 1e-6))), 1)
    cv[:, :2] = axis + off * k[:, None]
    split(skin, b.W, b.vt, body, flesh, "skin")
    split(cv, cW, cvt, cf, cloth, "cloth")
    v, W, vt, f = boots
    split(v, W, slot(vt, "boot"), [(c, q) for c, q, _ in f if v[c].mean(0)[2] < 0.135], lambda f: "shinL" if v[f[0]].mean(0)[0] > 0 else "shinR", "gear")
    for name, where, mat in ((None, "eye", "gear"), ("eyebrows/eyebrow010/eyebrow010", "brow", "gear"),
                             ("eyelashes/eyelashes01/eyelashes01", "lash", "gear"), (HAIR, None, "hair")):
        v, W, vt, f = b.wear(name) if name else eyes
        split(v, W, slot(vt, where) if where else vt, [(c, q) for c, q, _ in f], lambda f: "face", mat)

    solid = [(c, 0) for c, _ in cf if tear(cv[c]).max() < 0 and not bone(cW, c).startswith(("upper", "lower", "wrist", "hand"))]
    flat = [(c, 0) for c, _ in body if flesh((c, 0)) in ("chest", "belly")]
    tree = BVHTree.FromPolygons([tuple(p) for p in np.vstack([cv, skin])], [c for c, _ in solid] + [[i + len(cv) for i in c] for c, _ in flat])
    V, T, F = straps(tree)
    on = np.unique([i for c, _ in solid for i in c])
    V = np.array([tuple(p) for p in V])
    near = on[np.concatenate([((cv[on][None] - q[:, None]) ** 2).sum(2).argmin(1) for q in np.array_split(V, 20)])]
    trunk = cW[near] * [not n.startswith(("upperarm", "clavicle")) for n in b.names]    # taut on the trunk: not dragged by the arm
    split(V, trunk / trunk.sum(1, keepdims=True), np.array(T), [(c, c) for c in F], lambda f: "torso", "gear")

    for part, obs in pieces.items():
        bpy.ops.object.select_all(action="DESELECT")
        for o in obs:
            o.select_set(True)
        bpy.context.view_layer.objects.active = obs[0]
        if len(obs) > 1:
            bpy.ops.object.join()
        obs[0].name = part
        obs[0].parent = rig
        obs[0].modifiers.new("rig", "ARMATURE").object = rig
        print("%-10s %6d faces" % (part, len(obs[0].data.polygons)))
    for n, h in hidden.items():
        bpy.data.objects[n].hide_render = h
    R.blood(rig)
    bpy.data.materials.remove(plain)
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)


def shirt_of(v, faces):
    """per face 1 if its piece of the texture is of the shirt (reaches the chest, or is a cuff), 0 trousers and belt"""
    up = {}

    def root(i):
        while up.setdefault(i, i) != i:
            i = up[i]
        return i
    for _, t in faces:
        for i in t[1:]:
            up[root(i)] = root(t[0])
    pts = {}
    for c, t in faces:
        pts.setdefault(root(t[0]), []).append(v[c].mean(0))
    shirt = {k: float(np.max(p, 0)[2] > 1.10 or (abs(np.mean(p, 0)[0]) > 0.19 and np.mean(p, 0)[2] > 0.85)) for k, p in pts.items()}
    return [shirt[root(t[0])] for _, t in faces]


def normals(v, faces):
    N = np.zeros_like(v)
    for c, _ in faces:
        n = np.cross(v[c[2]] - v[c[0]], v[c[-1]] - v[c[1]])
        for i in c:
            N[i] += n
    return N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)


HAIR = "hair/short02/short02"
HAIR_TINT = np.array([0.62, 0.47, 0.36])

if __name__ == "__main__":
    main()
