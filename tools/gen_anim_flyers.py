"""Rigs the wraith, the crow and the bat in Blender and exports their .iqm.

Usage (from the project folder):
  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/gen_anim_flyers.py

The meshes are those of the .obj files (tools/gen_{wraith,crow,bat}_model.py),
left untouched. The game plays the actions of each blend (30 fps): edit them
there. Crow and bat: idle (four wing beats), glide, perch, attack, pain, death.
Wraith: idle, attack, pain, death. The transparent hem of the cloak, the lunge
forward and the fall of a corpse stay in the game code.
If a .blend exists it is only exported; add "-- --rebuild" to make the three
again (after regenerating an .obj, too).
"""
import math
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gen_anim_grunt as base

TAU = 2 * math.pi
ATTACK = 36                     # frames; 18 is the strike (model.c ATTACK_HIT)


def key(pitch=0.0, yaw=0.0, roll=0.0, move=(0, 0, 0)):
    """angles and offsets as model.c counts them (pitch > 0: front down; move: game x, up, forward) to a key"""
    return (-pitch, yaw, roll, -move[0], move[2], move[1])


def wings(roll, tip=0.0, fold=0.0):
    """both wings: roll > 0 up, tip the outer half on top of it, fold back along the body"""
    return {"wing.L": key(yaw=fold, roll=roll), "wing.R": key(yaw=-fold, roll=-roll),
            "tip.L": key(roll=tip), "tip.R": key(roll=-tip)}


# ------------------------------------------------------------ crow and bat ----

def flyer(bat):
    head_at = .07 if bat else .11
    bones = [("body", None, (0, 0, .14), (0, 0, .2)),
             ("head", "body", (0, head_at, .17), (0, head_at, .23)),
             ("jaw", "head", (0, .11 if bat else .205, .153 if bat else .173), (0, .17 if bat else .28, .15)),
             ("tail", "body", (0, -.08, .155), (0, -.2, .155)),
             ("legs", "body", (0, -.075 if bat else -.02, .125 if bat else .09), (0, -.10, .03))]
    for side, x in (("L", -1), ("R", 1)):
        bones += [("wing." + side, "body", (.045 * x, .035 if bat else .045, .175), (.26 * x, .04, .185)),
                  ("tip." + side, "wing." + side, (.26 * x, .04, .185), (.55 * x, .04, .19))]
        if bat:
            bones.append(("ear." + side, "head", (.035 * x, .11, .21), (.06 * x, .11, .28)))

    def weights(part, v):
        side = "L" if v.x < 0 else "R"
        if "wing" in part or "bone" in part or "vein" in part:
            return base.ramp(abs(v.x), .27, .07, "wing." + side, "tip." + side)
        if "ears" in part:
            return [("ear." + side, 1.0)]
        if "jaw" in part:
            return [("jaw", 1.0)]
        if "tail" in part:
            return [("tail", 1.0)]
        if "legs" in part or "talons" in part:
            return [("legs", 1.0)]
        if any(s in part for s in ("head", "skull", "cracks", "beak", "eyes", "nose", "mouth", "fangs")):
            return [("head", 1.0)]
        return [("body", 1.0)]

    # jaw: the rest pose is open, so < 0 shuts it
    def fly(f, n=40):                       # four beats; the head looks about over the whole loop
        u = f / n
        a = u * 4 * TAU
        beat = (.05 + .8 * math.sin(a)) if bat else (.12 + .62 * math.sin(a))
        p = wings(beat, .45 * math.sin(a - 1.1))
        p.update({"body": key(.04 * math.sin(a), move=(0, -.012 * math.sin(a), 0)),
                  "head": key(.10 + .06 * math.sin(a), .25 * math.sin(u * TAU), .20 * math.sin(u * 2 * TAU)),
                  "jaw": key(-.22 - .14 * math.sin(u * 3 * TAU)), "tail": key(.14 * math.sin(a - 2.0)),
                  "legs": key((.35 if bat else 1.35) + .10 * math.sin(a)),     # a crow tucks them back
                  "ear.L": key(.2 * math.sin(a)), "ear.R": key(.2 * math.sin(a))})
        return p

    def glide(f, n=60):
        u = f / n * TAU
        p = wings(.14 + .03 * math.sin(2 * u), .06 * math.sin(3 * u))
        p.update({"head": key(.14, .35 * math.sin(u), .12 * math.sin(2 * u)), "jaw": key(-.3),
                  "tail": key(.05 * math.sin(2 * u), 0, .2 * math.sin(u)), "legs": key(.6 if bat else 1.35)})
        return p

    def perch(f, n=120):                    # on the ground: wings folded, a shake, two pecks
        u = f / n
        shake = math.sin(math.pi * (u - .55) / .15) if .55 < u < .7 else 0.0
        peck = sum(math.sin(math.pi * (u - s) / .07) for s in (.2, .3) if s < u < s + .07)
        p = wings(.1 + .3 * shake * math.sin(u * 60), .0, 1.35 - .5 * shake)
        p.update({"body": key(.25 * peck), "head": key(.55 * peck, .5 * math.sin(u * TAU), .25 * math.sin(u * 3 * TAU)),
                  "jaw": key(-.45 + .3 * peck), "tail": key(-.15 * peck, .25 * shake * math.sin(u * 90))})
        return p

    def pose(beat, tip, body=0.0, head=0.0, jaw=-.2, legs=.35, tail=0.0):
        if not bat and legs == .35:
            legs = 1.35
        p = wings(beat, tip)
        p.update({"body": key(body), "head": key(head), "jaw": key(jaw), "legs": key(legs), "tail": key(tail)})
        return p

    attack = {0: pose(.12, 0), 9: pose(.75, .25, -.25, -.2, .05, -.3), 18: pose(.95, .35, -.4, -.35, .35, -1.1, -.3),
              22: pose(-.35, -.5, .3, .45, -.55, -.9, .2), 28: pose(.6, .1, .1, .15, -.35, -.3), ATTACK: pose(.12, 0)}
    pain = {0: pose(.8, -.4, -.3, -.55, .3, -.4, .3), 6: pose(-.2, .5, -.1, -.2, .1, 0), 12: pose(.12, 0)}
    death = {0: pose(.8, -.3, 0, -.4, .3), 8: pose(-.35, -.55, .15, .4, .1, .8, .25), 30: pose(-.35, -.65, .1, .6, .0, 1.0, .35)}
    clips = {"idle": {f: fly(f) for f in range(41)}, "glide": {f: glide(f) for f in range(0, 61, 3)},
             "perch": {f: perch(f) for f in range(121)}, "attack": attack, "pain": pain, "death": death}
    return bones, weights, clips


# ------------------------------------------------------------------ wraith ----

HEM = 8                         # bones round the hem of the cloak


def wraith():
    bones = [("body", None, (0, 0, 1.0), (0, 0, 1.4)), ("head", "body", (0, .2, 1.8), (0, .2, 2.2))]
    for k in range(HEM):
        a = TAU * k / HEM
        bones.append(("hem%d" % k, "body", (.45 * math.cos(a), .45 * math.sin(a), .5),
                      (.75 * math.cos(a), .75 * math.sin(a), .1)))
    for side, x in (("L", -1), ("R", 1)):
        bones += [("arm." + side, "body", (.32 * x, 0, 1.52), (.24 * x, .64, 1.44)),
                  ("claw." + side, "arm." + side, (.24 * x, .64, 1.44), (.2 * x, .95, 1.3))]

    def weights(part, v):
        side = "L" if v.x < 0 else "R"
        if "claws" in part:
            return [("claw." + side, 1.0)]
        if "arm" in part:
            return [("arm." + side, 1.0)]
        if "cloak" in part:             # the further from the axis (the hem), the more it waves
            w = min(1.0, max(0.0, (math.hypot(v.x, v.y) - .18) / .62))
            at = math.atan2(v.y, v.x) / TAU * HEM
            k, f = int(math.floor(at)), at - math.floor(at)
            return [("body", 1 - w), ("hem%d" % (k % HEM), w * (1 - f)), ("hem%d" % ((k + 1) % HEM), w * f)]
        return [("body" if "ribs" in part else "head", 1.0)]

    def pose(u, arms=(0, 0, 0), claw=0.0, head=0.0, body=0.0, flare=0.0, sink=0.0):
        """u: 0..1 round the loop; arms: (pitch, up, forward) of the sleeves"""
        a = u * TAU
        p = {"body": key(body, 0, .03 * math.sin(a), (0, sink, 0)),
             "head": key(head + .08 * math.sin(2 * a), .18 * math.sin(a), .12 * math.sin(a + 1))}
        for k in range(HEM):
            an = TAU * k / HEM
            wave = .09 * math.sin(a - 2 * an) + flare
            tat = .07 * math.sin(2 * a + 3 * an)
            p["hem%d" % k] = key(move=(-wave * math.cos(an), tat, wave * math.sin(an)))     # game x = -Blender x
        for side, sd in (("L", 1), ("R", -1)):
            ang, up, fwd = arms
            p["arm." + side] = key(ang + .06 * math.sin(2 * a + sd), move=(0, up + .06 * math.sin(a + 2 * sd), fwd))
            p["claw." + side] = key(claw + .18 * math.sin(3 * a + sd))
        return p

    rest = pose(0)
    attack = {0: rest, 9: pose(.1, (-.3, .18, -.15), -.3, -.15, -.08), 18: pose(.2, (-.55, .3, -.3), -.7, -.3, -.18, .06),
              22: pose(.3, (.15, .02, .42), .5, .25, .28, .12), 27: pose(.4, (.05, 0, .25), .3, .1, .15), ATTACK: rest}
    pain = {0: pose(0, (-.7, .15, -.25), -.6, -.5, -.3, .14), 6: pose(.2, (-.25, .05, -.1), -.2, -.2, -.1, .05), 12: rest}
    death = {0: rest, 12: pose(.3, (-.6, .25, -.2), -.8, -.55, -.25, .15), 45: pose(1.0, (1.25, -.35, -.2), .6, .7, .2, .35, -.45)}
    return bones, weights, {"idle": {f: pose(f / 90) for f in range(0, 91, 3)}, "attack": attack, "pain": pain, "death": death}


# ------------------------------------------------------------------- build ----

if __name__ == "__main__":
    for name, (bones, weights, clips) in (("wraith", wraith()), ("crow", flyer(False)), ("bat", flyer(True))):
        if {"wraith", "crow", "bat"} & set(sys.argv) and name not in sys.argv:      # "-- --rebuild crow bat": only those
            continue
        base.NAME, base.SKIP, base.CLIPS = name, (), tuple(clips)
        base.BONES, base.weights, base.dress, base.REWRITE = bones, weights, lambda: None, False
        base.clips = lambda clips=clips: clips
        base.run()
