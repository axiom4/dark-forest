"""Skeleton, skin weights and actions of the hero in hero.blend (called by gen_hero_blend.py).

Joints are those gen_hero_model.py sculpts around. Poses are written as turns about the axes of the
standing figure: X to the hero's left, -Y ahead, Z up. The actions play at 30 fps; "demo" chains them.
"""
import math

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

X, Y, Z = Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))
SHX, SHY, SHZ, ELBOW, WRIST = 0.22, 1.50, 0.04, 1.16, 0.89
FINGERS = ("index", "middle", "ring", "little")


def B(x, y, z):
    """game coordinates (+Y up, looking -Z, left = -X) to the blend's"""
    return Vector((-x, z, y))


def chains(s):
    """finger joints of hand s (-1 left, 1 right), the same sums as gen_hero_model.py"""
    x = s * SHX
    out = {}
    if s < 0:
        H = lambda dx, dy, dz: (x - s * dx, WRIST + dy, SHZ + dz)
        for k, (z, ln) in enumerate(((-0.034, 0.072), (-0.013, 0.082), (0.008, 0.076), (0.027, 0.060))):
            c = 0.10 + 0.05 * k
            p, a, pts = H(0.004, -0.088, z), 0.10 + c, []
            for q in (0.0, 0.45, 0.30, 0.22):
                p = (p[0] - s * math.sin(a) * ln * q, p[1] - math.cos(a) * ln * q, p[2])
                a += c * 2 * (q > 0)
                pts.append(B(*p))
            out[FINGERS[k]] = pts
        out["thumb"] = [B(*H(*d)) for d in ((0.004, -0.022, -0.022), (0.012, -0.050, -0.044),
                                            (0.017, -0.078, -0.052), (0.022, -0.104, -0.053))]
    else:
        H = lambda dx, dy, dz: (x - dx, WRIST + dy, SHZ + dz)

        def joints(p, a, side, ln, bend):
            pts = [B(*p)]
            for q in (0.46, 0.31, 0.25):
                d = (-math.sin(a) * math.cos(side), -math.cos(a), -math.sin(side))
                p = tuple(p[i] + d[i] * ln * q for i in range(3))
                a += bend
                pts.append(B(*p))
            return pts

        for k, (z, ln) in enumerate(((-0.034, 0.072), (-0.0125, 0.082), (0.009, 0.077), (0.0285, 0.062))):
            out[FINGERS[k]] = joints(H(0.004, -0.090, z), 0.14 + 0.04 * k, 0, ln, 0.16 + 0.07 * k)
        out["thumb"] = joints(H(0.006, -0.024, -0.026), 0.20, 0.42, 0.085, 0.05)
    return out


# ---- skeleton -----------------------------------------------------------

def skeleton():
    arm = bpy.data.armatures.new("hero_rig")
    rig = bpy.data.objects.new("hero_rig", arm)
    bpy.context.scene.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")

    def bone(name, head, tail, parent=None):
        b = arm.edit_bones.new(name)
        b.head, b.tail = head, tail
        b.parent = arm.edit_bones[parent] if parent else None

    bone("hips", B(0, 0.93, 0.02), B(0, 1.06, 0.02))
    bone("spine", B(0, 1.06, 0.02), B(0, 1.28, 0.02), "hips")
    bone("chest", B(0, 1.28, 0.02), B(0, 1.52, 0.03), "spine")
    bone("neck", B(0, 1.52, 0.03), B(0, 1.62, 0.02), "chest")
    bone("head", B(0, 1.62, 0.02), B(0, 1.90, 0.02), "neck")
    for s, n in ((-1, "L"), (1, "R")):
        bone("thigh." + n, B(s * 0.098, 0.92, 0), B(s * 0.11, 0.44, 0), "hips")
        bone("shin." + n, B(s * 0.11, 0.44, 0), B(s * 0.11, 0.09, 0.01), "thigh." + n)
        bone("foot." + n, B(s * 0.11, 0.09, 0.01), B(s * 0.11, 0.03, -0.20), "shin." + n)
        bone("clavicle." + n, B(s * 0.05, 1.46, SHZ), B(s * SHX, SHY, SHZ), "chest")
        bone("upperarm." + n, B(s * SHX, SHY, SHZ), B(s * SHX, ELBOW, SHZ), "clavicle." + n)
        bone("forearm." + n, B(s * SHX, ELBOW, SHZ), B(s * SHX, 1.02, SHZ), "upperarm." + n)
        bone("twist." + n, B(s * SHX, 1.02, SHZ), B(s * SHX, WRIST, SHZ), "forearm." + n)      # turns with the wrist
        bone("hand." + n, B(s * SHX, WRIST, SHZ), B(s * SHX, WRIST - 0.085, SHZ), "twist." + n)
        for f, pts in chains(s).items():
            for i in range(3):
                bone(f"{f}{i + 1}.{n}", pts[i], pts[i + 1], f"{f}{i}.{n}" if i else "hand." + n)
    bpy.ops.object.mode_set(mode="OBJECT")
    return rig


# ---- weights ------------------------------------------------------------

def ramp(t, at, half):
    """0 below at-half, 1 above at+half"""
    k = min(1.0, max(0.0, (t - at + half) / (2 * half)))
    return k * k * (3 - 2 * k)


def mix(a, b, k):
    out = {n: w * (1 - k) for n, w in a.items()}
    for n, w in b.items():
        out[n] = out.get(n, 0) + w * k
    return out


def seg_dist(p, a, b):
    ab = b - a
    t = max(0.0, min(1.0, (p - a).dot(ab) / ab.length_squared))
    return (p - a - ab * t).length


def hand_weights(p, n, s):
    ch = chains(s)
    wrist = B(s * SHX, WRIST, SHZ)
    best = (min(seg_dist(p, wrist, pts[0]) for pts in ch.values()), None, 0)
    for f, pts in ch.items():
        for i in range(3):
            d = seg_dist(p, pts[i], pts[i + 1])
            if d < best[0]:
                best = (d, f, i)
    _, f, i = best
    if f is None:
        return {"hand." + n: 1.0}
    pts, me = chains(s)[f], f"{f}{i + 1}.{n}"
    along = (p - pts[i]).dot((pts[i + 1] - pts[i]).normalized())
    before = f"{f}{i}.{n}" if i else "hand." + n
    # the palm reaches past the knuckles: it must not leave with the fingers
    return mix({before: 1.0}, {me: 1.0}, ramp(along, *((0.012, 0.01) if i == 0 and f != "thumb" else (0, 0.008))))


def weights(part, p):
    x, z, y = -p.x, p.y, p.z                                            # back to game coordinates
    n, s = ("L", -1) if x < 0 else ("R", 1)
    if part in ("face",):
        return {"head": 1.0}
    if part == "head":
        return mix(mix({"chest": 1.0}, {"neck": 1.0}, ramp(y, 1.52, 0.03)), {"head": 1.0}, ramp(y, 1.61, 0.04))
    if part in ("torso", "belly", "shoulders", "chest"):
        w = mix({"hips": 1.0}, {"spine": 1.0}, ramp(y, 1.06, 0.09))
        w = mix(w, {"chest": 1.0}, ramp(y, 1.28, 0.09))
        w = mix(w, {"clavicle." + n: 1.0}, 0.7 * ramp(abs(x), 0.15, 0.06) * ramp(y, 1.40, 0.06))
        return mix(w, {"neck": 1.0}, ramp(y, 1.56, 0.04) * (1 - ramp(abs(x), 0.10, 0.04)))
    if part == "hips":
        k = (1 - ramp(y, 0.90, 0.06)) * ramp(abs(x), 0.06, 0.04)
        return mix(mix({"hips": 1.0}, {"spine": 1.0}, ramp(y, 1.06, 0.09)), {"thigh." + n: 1.0}, k)
    part_side = part[-1]
    s = -1 if part_side == "L" else 1
    n = part_side
    if part.startswith("thigh"):
        w = mix({"shin." + n: 1.0}, {"thigh." + n: 1.0}, ramp(y, 0.44, 0.06))
        return mix(w, {"hips": 1.0}, ramp(y, 0.91, 0.05))
    if part.startswith("shin"):
        w = mix({"shin." + n: 1.0}, {"thigh." + n: 1.0}, ramp(y, 0.44, 0.06))
        return mix({"foot." + n: 1.0}, w, ramp(y, 0.11, 0.04))
    if part.startswith("uparm"):
        w = mix({"forearm." + n: 1.0}, {"upperarm." + n: 1.0}, ramp(y, ELBOW, 0.045))
        return mix(w, {"clavicle." + n: 1.0}, ramp(y, 1.50, 0.05))
    if part.startswith(("forearm", "sleeve")):
        w = mix({"twist." + n: 1.0}, {"forearm." + n: 1.0}, ramp(y, 1.02, 0.08))
        w = mix(w, {"upperarm." + n: 1.0}, ramp(y, ELBOW, 0.045))
        return mix({"hand." + n: 1.0}, w, ramp(y, WRIST, 0.025))
    if part.startswith("hand"):
        if y > WRIST + 0.012:                                           # the cuff of the gauntlet
            return {"twist." + n: 1.0}
        return hand_weights(p, n, s)
    raise ValueError(part)


def skin(rig):
    for ob in bpy.data.objects:
        if ob.type != "MESH":
            continue
        ob.vertex_groups.clear()
        groups = {}
        for v in ob.data.vertices:
            for name, w in weights(ob.name, ob.matrix_world @ v.co).items():
                if w > 0.001:
                    g = groups.get(name) or groups.setdefault(name, ob.vertex_groups.new(name=name))
                    g.add([v.index], w, "REPLACE")
        ob.parent = rig
        ob.modifiers.new("rig", "ARMATURE").object = rig


# ---- blood --------------------------------------------------------------
# wounds: (part the blood is on, game x, y, half width, half height); all seen from the front
WOUNDS = [("torso", -0.075, 1.29, 0.030, 0.022), ("torso", -0.070, 1.22, 0.010, 0.070), ("thighR", 0.105, 0.72, 0.038, 0.028),
          ("thighR", 0.112, 0.62, 0.012, 0.095), ("shinR", 0.108, 0.40, 0.008, 0.050), ("head", 0.045, 1.83, 0.014, 0.010)]
DRIPS = [0, 2]                      # the wounds that drip


def blood(rig):
    """stains lying on the skin and falling drops: "grow" opens them, "fall" moves the drops; rig["blood"], rig["drip"]"""
    flat, full, fall, faces, bind = [], [], [], [], []

    def add(pts, centre, part, drop=0.0):
        first = len(flat)
        for q in pts:
            flat.append(centre)
            full.append(q)
            fall.append(Vector((0, 0, -drop)))
            bind.append(weights(part, centre))
        return first

    for k, (part, gx, gy, rx, rz) in enumerate(WOUNDS):
        ob = bpy.data.objects[part]
        tree = BVHTree.FromPolygons([ob.matrix_world @ v.co for v in ob.data.vertices], [tuple(f.vertices) for f in ob.data.polygons])

        def on_skin(dx, dz):
            hit, normal, _, _ = tree.ray_cast(B(gx, gy, 0) + Vector((dx, -1, dz)), Y)
            return hit - Y * 0.004 if hit else None

        centre = on_skin(0, 0)
        assert centre, f"wound {k} misses {part}"
        rings, n = 4, 28
        grid = [[centre]]
        for r in range(1, rings + 1):
            row = []
            for i in range(n):
                a = i * math.tau / n
                ragged = 1 + (0.20 * math.sin(2 * a + k) + 0.12 * math.sin(5 * a + 2 * k) + 0.07 * math.sin(8 * a + 3 * k)) * r / rings
                row.append(on_skin(math.cos(a) * rx * ragged * r / rings, math.sin(a) * rz * ragged * r / rings) or grid[-1][i % len(grid[-1])])
            grid.append(row)
        ids = [add(row, centre, part) for row in grid]
        for i in range(n):
            j = (i + 1) % n
            faces.append((ids[0], ids[1] + i, ids[1] + j))
            for r in range(1, rings):
                faces.append((ids[r] + i, ids[r + 1] + i, ids[r + 1] + j, ids[r] + j))
        if k in DRIPS:
            for d in range(3):                                          # drops one under the other
                o = centre + Vector(((d - 1) * 0.012, -0.012, -0.02 - 0.05 * d))
                shape = [o + Vector(v) for v in ((0, 0, 0.020), (0.007, 0, 0), (0, -0.007, 0), (-0.007, 0, 0), (0, 0.007, 0), (0, 0, -0.007))]
                a = add(shape, o, part, 0.45)
                faces += [(a, a + 1 + i, a + 1 + (i + 1) % 4) for i in range(4)]
                faces += [(a + 5, a + 1 + (i + 1) % 4, a + 1 + i) for i in range(4)]

    me = bpy.data.meshes.new("blood")
    me.from_pydata(flat, [], faces)
    mat = bpy.data.materials.new("wet_blood")
    mat.diffuse_color = (0.22, 0.004, 0.004, 1)
    mat.use_nodes = True
    mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = mat.diffuse_color
    mat.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.15
    me.materials.append(mat)
    ob = bpy.data.objects.new("blood", me)
    bpy.context.scene.collection.objects.link(ob)
    groups = {}
    for i, w in enumerate(bind):
        for name, v in w.items():
            if v > 0.001:
                (groups.get(name) or groups.setdefault(name, ob.vertex_groups.new(name=name))).add([i], v, "REPLACE")
    ob.shape_key_add(name="Basis")
    for name, prop, delta in (("grow", "blood", [f - c for f, c in zip(full, flat)]), ("fall", "drip", fall)):
        rig[prop] = 0.0
        key = ob.shape_key_add(name=name, from_mix=False)
        for point, c, d in zip(key.data, flat, delta):
            point.co = c + d
        drv = key.driver_add("value").driver
        drv.type = "AVERAGE"
        var = drv.variables.new()
        var.targets[0].id, var.targets[0].data_path = rig, f'["{prop}"]'
    ob.parent = rig
    ob.modifiers.new("rig", "ARMATURE").object = rig


# ---- actions ------------------------------------------------------------

def turn(*steps):
    """rotation from (axis, angle) pairs, applied in order"""
    m = Matrix.Identity(3)
    for axis, a in steps:
        m = Matrix.Rotation(a, 3, axis) @ m
    return m


def hand(n, curl, thumb=None):
    """curl 0 as sculpted, 1 a fist, -1 spread open"""
    s = -1 if n == "L" else 1
    into = 1 if n == "L" else -1                        # the sign that bends a finger into the palm
    thumb = curl if thumb is None else thumb
    out = {}
    for k, f in enumerate(FINGERS):
        rest = 2 * (0.10 + 0.05 * k) if n == "L" else 0.16 + 0.07 * k
        for i, full in enumerate((1.45, 1.65, 1.15)):
            a = full * curl if curl >= 0 else curl * (0.10 if i == 0 else rest)
            out[f"{f}{i + 1}.{n}"] = turn((Y, into * a))
        if curl < 0:
            out[f"{f}1.{n}"] = turn((Y, into * 0.10 * curl), (X, curl * (k - 1.5) * 0.12))     # fanned
    t = max(0.0, thumb)
    out["thumb1." + n] = turn((X, 0.55 * t), (Y, into * 0.25 * t), (X, 0.3 * min(0.0, thumb)))
    out["thumb2." + n] = turn((Y, into * 0.55 * t), (X, 0.25 * t))
    out["thumb3." + n] = turn((Y, into * 0.8 * t))
    return out


def arm_pose(n, raise_=0.0, out=0.0, elbow=0.0, twist=0.0, flex=0.0):
    """raise forward, out to the side, bend the elbow, turn and bend the wrist"""
    s = -1 if n == "L" else 1
    return {"upperarm." + n: turn((Y, s * out), (X, -raise_)), "forearm." + n: turn((X, -elbow)),
            "twist." + n: turn((Z, s * twist * 0.5)), "hand." + n: turn((Z, s * twist * 0.5), (Y, -s * flex))}


def both(fn, *a, **k):
    return {**fn("L", *a, **k), **fn("R", *a, **k)}


def crouch(t):
    """knees bent with the feet where they were"""
    hip, knee = 1.45 * t, 1.15 * t                      # thigh forward, shin back, from the vertical
    drop = 0.48 * (1 - math.cos(hip)) + 0.35 * (1 - math.cos(knee))
    back = 0.48 * math.sin(hip) - 0.35 * math.sin(knee)
    p = {"@hips": Vector((0, back, -drop)), "spine": turn((X, 0.35 * t)), "chest": turn((X, 0.2 * t)),
         "neck": turn((X, -0.2 * t)), "head": turn((X, -0.25 * t))}
    for n in "LR":
        p["thigh." + n], p["shin." + n], p["foot." + n] = turn((X, -hip)), turn((X, hip + knee)), turn((X, -knee))
    return p


def legs(left, right, lift=0.0, hips_y=0.0):
    """each leg (thigh forward, knee bent); the hips ride at the height that keeps the lower foot down"""
    reach = max(0.48 * math.cos(a) + 0.35 * math.cos(a - k) for a, k in (left, right))
    p = {"@hips": Vector((0, hips_y, reach - 0.83 + lift))}
    for n, (a, k) in (("L", left), ("R", right)):
        p["thigh." + n], p["shin." + n], p["foot." + n] = turn((X, -a)), turn((X, k)), turn((X, a - k))
    return p


def walk(t):
    w = math.tau * t
    leg = lambda ph: (0.42 * math.sin(ph), 0.08 + 0.95 * max(0.0, math.cos(ph)) ** 2)       # knee folds while it swings
    return {**legs(leg(w), leg(w + math.pi)), **torso(yaw=0.12 * math.sin(w), lean=0.05), **look(yaw=-0.08 * math.sin(w)),
            **arm_pose("L", raise_=-0.35 * math.sin(w), out=0.04, elbow=0.25),
            **arm_pose("R", raise_=0.35 * math.sin(w), out=0.04, elbow=0.25)}


def run(t):
    w = math.tau * t
    leg = lambda ph: (0.25 + 0.75 * math.sin(ph), 0.35 + 1.5 * max(0.0, math.cos(ph)) ** 2 + 0.2 * max(0.0, -math.sin(ph)))
    return {**legs(leg(w), leg(w + math.pi), 0.09 * math.sin(w) ** 2), **torso(yaw=0.22 * math.sin(w), lean=0.3),
            **look(pitch=-0.18), **both(hand, 0.8),
            **arm_pose("L", raise_=-0.85 * math.sin(w), out=0.08, elbow=1.6),
            **arm_pose("R", raise_=0.85 * math.sin(w), out=0.08, elbow=1.6)}


def limp(t):
    """the right leg is hurt: short stiff step, the body falls on the good one; a hand on the wound"""
    w = math.tau * t
    good = (0.36 * math.sin(w), 0.08 + 0.9 * max(0.0, math.cos(w)) ** 2)
    bad = (0.06 + 0.17 * math.sin(w + math.pi), 0.22 + 0.25 * max(0.0, math.cos(w + math.pi)))
    heavy = max(0.0, math.cos(w)) ** 2                                  # weight on the hurt leg: the good one swings
    return {**legs(good, bad, -0.07 * heavy), **torso(lean=0.22 + 0.12 * heavy, side=0.16 * heavy - 0.06),
            **look(pitch=0.2 + 0.15 * heavy, tilt=-0.1),
            **arm_pose("L", raise_=-0.2 * math.sin(w), out=0.2, elbow=0.5),
            **arm_pose("R", raise_=0.35, out=-0.02, elbow=0.45), **both(hand, 0.4),
            "@blood": 1.0, "@drip": (t * 2) % 1.0}


def cycle(fn, frames, times):
    """a looping gait sampled every two frames"""
    return [(f, fn((f % frames) / frames)) for f in range(0, frames * times + 1, 2)]


def jump():
    squat = lambda t: {**crouch(t), **both(arm_pose, raise_=-0.6 * t, elbow=0.3)}
    air = lambda lift, a, k: {**legs((a, k), (a, k), lift), **both(arm_pose, raise_=1.7, out=0.25, elbow=0.4)}
    return [(0, {}), (10, squat(0.55)), (14, air(0.12, 0.0, 0.05)), (20, air(0.45, 0.5, 1.1)), (25, air(0.52, 0.9, 1.7)),
            (31, air(0.35, 0.4, 0.7)), (36, air(0.04, 0.15, 0.2)), (41, squat(0.6)), (50, squat(0.2)), (58, {})]


def hurt():
    """struck in the chest: thrown back, doubled over the wound, down on a knee, up again in pain"""
    clutch = {**arm_pose("L", raise_=0.45, out=-0.35, elbow=1.9, flex=0.3), **hand("L", 0.5)}
    hit = {**legs((-0.25, 0.3), (0.2, 0.25), hips_y=0.08), **torso(yaw=0.4, lean=-0.35), **look(yaw=-0.3, pitch=-0.6),
           **both(arm_pose, raise_=-0.2, out=0.8, elbow=0.8), **both(hand, -0.8)}
    bent = {**legs((0.35, 0.7), (0.15, 0.5)), **torso(lean=0.55, side=-0.1), **look(pitch=0.35), **clutch,
            **arm_pose("R", raise_=0.2, out=0.25, elbow=0.4)}
    knee = {**legs((1.45, 1.55), (-0.15, 1.75)), **torso(lean=0.45, side=0.1), **look(pitch=0.5, tilt=0.2), **clutch,
            **arm_pose("R", raise_=0.55, out=0.2, elbow=0.3), **hand("R", -0.4)}
    steps = [(0, {}, 0), (4, hit, 0.35), (10, hit, 0.6), (22, bent, 0.85), (34, bent, 1), (48, knee, 1), (78, knee, 1),
             (94, bent, 1), (112, {**bent, **torso(lean=0.3)}, 1), (126, {}, 1)]
    return [(f, {**p, "@blood": b, "@drip": (f / 22) % 1.0 if b else 0.0}) for f, p, b in steps]


def look(yaw=0.0, pitch=0.0, tilt=0.0):
    half = turn((Y, tilt / 2), (X, pitch / 2), (Z, yaw / 2))
    return {"neck": half, "head": half}


def torso(yaw=0.0, lean=0.0, side=0.0):
    half = turn((Y, side / 2), (X, lean / 2), (Z, yaw / 2))
    return {"spine": half, "chest": half}


READY = {**both(arm_pose, raise_=0.35, out=0.12, elbow=1.5)}

ACTIONS = {
    "idle": [(0, {}), (30, {**torso(lean=-0.03), **both(arm_pose, out=0.03)}), (60, {})],
    "head": [(0, {}), (15, look(yaw=1.1)), (40, look(yaw=-1.1)), (55, look()), (65, look(pitch=0.55)),
             (80, look(pitch=-0.45)), (92, look(tilt=0.4)), (104, {})],
    "torso": [(0, {}), (18, torso(yaw=0.9)), (48, torso(yaw=-0.9)), (66, {}), (80, torso(lean=0.75)),
              (96, torso(side=0.45)), (112, torso(side=-0.45)), (126, {})],
    "crouch": [(0, {}), (10, crouch(0.5)), (22, {**crouch(1), **both(arm_pose, raise_=0.5, elbow=0.6)}),
               (50, {**crouch(1), **both(arm_pose, raise_=0.5, elbow=0.6)}), (62, crouch(0.5)), (72, {})],
    "hands": [(0, READY), (12, {**READY, **both(hand, -1)}), (30, {**READY, **both(hand, -1)}),
              (44, {**READY, **both(hand, 1)}), (60, {**READY, **both(hand, 1)}), (72, READY)],
    "wrists": [(0, READY), (12, {**both(arm_pose, raise_=0.35, out=0.12, elbow=1.5, twist=1.5), **both(hand, -0.5)}),
               (32, {**both(arm_pose, raise_=0.35, out=0.12, elbow=1.5, twist=-1.5), **both(hand, -0.5)}),
               (44, READY), (54, both(arm_pose, raise_=0.35, out=0.12, elbow=1.5, flex=0.9)),
               (68, both(arm_pose, raise_=0.35, out=0.12, elbow=1.5, flex=-0.9)), (80, READY)],
}


def guard(punch=None):
    """fists up; punch: the side that strikes"""
    p = {**both(hand, 1), **both(arm_pose, raise_=0.55, out=0.1, elbow=1.9)}
    if punch:
        s = -1 if punch == "L" else 1
        p.update(arm_pose(punch, raise_=1.5, elbow=0.05, twist=1.3))
        p.update(torso(yaw=s * 0.35, lean=0.1))        # the shoulder follows the fist
    return p


ACTIONS["fists"] = [(0, {}), (10, guard()), (18, guard()), (23, guard("L")), (31, guard()), (36, guard("R")),
                    (44, guard()), (56, guard()), (70, {})]
ACTIONS.update({"walk": cycle(walk, 32, 3), "run": cycle(run, 20, 4), "jump": jump(), "limp": cycle(limp, 40, 3), "hurt": hurt()})


def animate(rig):
    rest = {b.name: b.bone.matrix_local.to_3x3() for b in rig.pose.bones}

    moved = sorted({k for keys in ACTIONS.values() for _, pose in keys for k in pose if k[0] != "@"})

    def bake(name, keys):
        act = bpy.data.actions.new(name)
        act.use_fake_user = True
        rig.animation_data.action = act
        for frame, pose in keys:
            for b in moved:                                             # all in every action: none keeps another's pose
                pb, r = rig.pose.bones[b], rest[b]
                pb.rotation_mode = "QUATERNION"
                pb.rotation_quaternion = (r.inverted() @ pose.get(b, Matrix.Identity(3)) @ r).to_quaternion()
                pb.keyframe_insert("rotation_quaternion", frame=frame)
            hips = rig.pose.bones["hips"]
            hips.location = rest["hips"].inverted() @ pose.get("@hips", Vector())
            hips.keyframe_insert("location", frame=frame)
            for prop in ("blood", "drip"):
                rig[prop] = float(pose.get("@" + prop, 0.0))
                rig.keyframe_insert(f'["{prop}"]', frame=frame)
        for pb in rig.pose.bones:
            pb.matrix_basis = Matrix.Identity(4)
        rig["blood"] = rig["drip"] = 0.0
        return act

    rig.animation_data_create()
    demo, at = [], 0
    for name, keys in ACTIONS.items():
        bake(name, keys)
        demo += [(at + f, pose) for f, pose in keys]
        at += keys[-1][0] + 12
    bake("demo", demo)
    bpy.context.scene.render.fps = 30
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 0, demo[-1][0]
    bpy.context.scene.frame_set(0)


def build():
    rig = skeleton()
    skin(rig)
    blood(rig)
    animate(rig)
    rig.show_in_front = True
