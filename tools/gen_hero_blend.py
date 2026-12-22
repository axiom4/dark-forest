"""The hero as a Blender object: assets/models/player/hero.blend, one object per part, rigged and
animated (gen_hero_rig.py).

Without hero.blend (or with --rebuild) it is made from hero.obj, as written by gen_hero_model.py: the old plain body,
without the actions; the textured one is put on that skeleton by gen_hero_human.py.
With it, hero.obj, hero.mtl and hero.iqm are exported from it, keeping what was edited by hand:
the game reads those (the .obj for the weapon arms, the .iqm, skinned, for the body). Keep the
object, bone and action names and the pivots (see gen_hero_model.py).

Usage:  blender -b --factory-startup -P tools/gen_hero_blend.py [-- --rebuild]
"""
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_anim_grunt as iqm  # noqa: E402
import gen_hero_rig  # noqa: E402

DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "models", "player")
BLEND, OBJ = os.path.join(DIR, "hero.blend"), os.path.join(DIR, "hero.obj")
AXES = {"forward_axis": "NEGATIVE_Z", "up_axis": "Y"}           # the same both ways: upright in Blender
PARTS = ["hips", "torso", "belly", "shoulders", "chest", "head", "face", "thighL", "thighR", "shinL", "shinR",
         "uparmL", "uparmR", "forearmL", "sleeveR", "handL", "handR"]

CLIPS = ("idle", "walk", "run", "jump", "limp", "hurt") + tuple(f"grip_{n}" for n in ("axe", "stock", "fore", "pisr", "pisl", "load", "fendr", "fendl", "fendlf", "pisf")) + \
    tuple(f"{w}_{s}" for w in ("pistol", "axe", "shotgun", "defender") for s in ("hold", "down", "run", "walk", "limp", "jump")) + \
    ("pistol_fire", "pistol_reload", "axe_swing", "shotgun_fire", "shotgun_reload", "defender_fire", "defender_reload", "mauled", "mauled_punch", "knockdown", "getup", "hardland", "kneel")     # those the game plays (src/player.c, gen_hero_actions.py)
# triangles kept in the skin: it is deformed on the CPU every frame
KEEP = {"head": 0.35, "face": 0.4, "handL": 1.0}                # the left hand is small and seen close
KEEP_ELSE = 0.45


def only(ob):
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob


def separate(ob, kind):
    """splits ob (kind: by material or by selection), returns the pieces"""
    before = set(bpy.data.objects)
    only(ob)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.separate(type=kind)
    bpy.ops.object.mode_set(mode="OBJECT")
    return [ob] + [o for o in bpy.data.objects if o not in before]


def colours():
    """material name -> RRGGBB, as hero.mtl gives it to the game"""
    out = {}
    with open(os.path.join(DIR, "hero.mtl")) as f:
        for line in f:
            w = line.split()
            if w[:1] == ["newmtl"]:
                name = w[1]
            elif w[:1] == ["Kd"]:
                out[name] = "".join("%02x" % round(float(c) * 255) for c in w[1:4])
    return out


def named(ob, part):
    """the game reads part, colour and texture from the mesh name"""
    mat = ob.data.materials[ob.data.polygons[0].material_index]
    ob.name = part + ":" + (colours().get(mat.name) or "".join("%02x" % round(c * 255) for c in mat.diffuse_color[:3]))
    if mat.get("tex"):
        ob.name += ":" + mat["tex"]


def skin_export():
    """hero.iqm: the parts thinned out and split by colour, the blood fully open; the blend is not saved"""
    for a in bpy.data.armatures:
        a.pose_position = "POSE"
    for o in [o for o in bpy.data.objects if o.name.startswith("ref_")]:      # the weapons, for checking only: not exported
        bpy.data.objects.remove(o, do_unlink=True)
    for o in [o for o in bpy.data.objects if o.type == "MESH"]:
        o.modifiers.clear()
        if o.name == "blood":
            continue
        o.data.transform(o.matrix_world)
        o.matrix_world.identity()
        only(o)
        if not o.data.uv_layers:                                 # the human mesh is already light, and textured
            m = o.modifiers.new("thin", "DECIMATE")
            m.ratio = KEEP.get(o.name, KEEP_ELSE)
            bpy.ops.object.modifier_apply(modifier=m.name)
        part = o.name
        o.name = "_" + part
        for i, piece in enumerate(separate(o, "MATERIAL")):
            piece.name = f"_{part}_{i}"
            named(piece, part)

    blood = bpy.data.objects["blood"]
    keys = blood.data.shape_keys.key_blocks
    base, grow, fall = ([k.co.copy() for k in keys[n].data] for n in ("Basis", "grow", "fall"))
    drop = [(f - b).length > 1e-4 for b, f in zip(base, fall)]
    head = blood.vertex_groups.find("head")
    top = [any(g.group == head and g.weight > 0.5 for g in v.groups) for v in blood.data.vertices]
    blood.shape_key_clear()
    for v, co in zip(blood.data.vertices, grow):
        v.co = co
    blood.data.transform(blood.matrix_world)
    blood.matrix_world.identity()

    def take(ob, chosen):
        """moves the chosen vertices of ob into a new object"""
        me = ob.data
        for e in (me.vertices, me.edges, me.polygons):
            for x in e:
                x.select = False
        for v in me.vertices:
            v.select = chosen[v.index]
        for e in me.edges:
            e.select = all(chosen[i] for i in e.vertices)
        for f in me.polygons:
            f.select = all(chosen[i] for i in f.vertices)
        return separate(ob, "SELECTED")[1]

    mark = blood.data.attributes.new("top", "BOOLEAN", "POINT")
    mark.data.foreach_set("value", top)
    drips = take(blood, drop)
    named(drips, "drip")
    top = [bool(d.value) for d in blood.data.attributes["top"].data]
    named(take(blood, top), "stainhead")                        # not drawn in first person, like the head
    named(blood, "stain")

    iqm.CLIPS, iqm.SKIP, iqm.FPS = CLIPS, (), 30
    iqm.export(os.path.join(DIR, "hero.iqm"))


if "--rebuild" in sys.argv or not os.path.exists(BLEND):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.wm.obj_import(filepath=OBJ, **AXES)
    assert sorted(o.name for o in bpy.data.objects) == sorted(PARTS), [o.name for o in bpy.data.objects]
    gen_hero_rig.build()
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
else:
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    missing = [p for p in PARTS if p not in bpy.data.objects]
    assert not missing, f"the game moves these parts, they are gone: {missing}"
    for a in bpy.data.armatures:
        a.pose_position = "REST"                                # the game wants him standing straight
    for o in bpy.data.objects:
        o.select_set(o.name in PARTS)                            # not the blood
    bpy.ops.wm.obj_export(filepath=OBJ, export_selected_objects=True, export_uv=False, export_normals=True, export_materials=True, **AXES)
skin_export()
