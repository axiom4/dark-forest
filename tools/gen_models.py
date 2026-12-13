#!/usr/bin/env python3
"""Creates the 3D monster models with Blender and exports them to OBJ.

Each monster is made of separate (named) parts so the C code can rotate
arms/legs/head/tail around pivots for the animations.
Monsters face +Y (muzzle/rifle on +Y), feet at z=0, centered on x=z=0.

Usage:  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/gen_models.py
"""
import math
import os

import bpy

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                   "..", "assets", "models", "monsters")


# ----------------------------------------------------------- primitives ----

def clear():
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete()


def box(name, loc, scale, bevel=0.02):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    if bevel > 0:
        m = o.modifiers.new("bev", 'BEVEL')
        m.width = bevel
        m.segments = 2
    return o


def sphere(name, loc, r, scale=(1, 1, 1)):
    bpy.ops.mesh.primitive_uv_sphere_add(radius=r, location=loc,
                                         segments=18, ring_count=12)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    bpy.ops.object.shade_smooth()
    return o


def cyl(name, loc, r, depth, rot=(0, 0, 0), verts=12):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, location=loc,
                                        vertices=verts)
    o = bpy.context.active_object
    o.name = name
    o.rotation_euler = rot
    bpy.ops.object.shade_smooth()
    return o


def cone(name, loc, r, depth, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cone_add(radius1=r, radius2=r * 0.12, depth=depth,
                                    location=loc, vertices=10)
    o = bpy.context.active_object
    o.name = name
    o.rotation_euler = rot
    bpy.ops.object.shade_smooth()
    return o


def join(objs, name):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    objs[0].name = name
    return objs[0]


def export(name):
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".obj")
    bpy.ops.wm.obj_export(filepath=path,
                          export_materials=False,
                          export_triangulated_mesh=True)
    print("  wrote", os.path.normpath(path))


# ---------------------------------------------------------------- grunt ----

def grunt():
    clear()
    # legs (hip pivot at C at z=1.0)
    box("g_legL", (-0.22, 0, 0.5), (0.30, 0.30, 1.0))
    box("g_legR", (0.22, 0, 0.5), (0.30, 0.30, 1.0))
    # boots
    box("g_bootL", (-0.22, 0.06, 0.09), (0.32, 0.42, 0.18))
    box("g_bootR", (0.22, 0.06, 0.09), (0.32, 0.42, 0.18))
    # torso + belt + pauldrons
    box("g_torso", (0, 0, 1.45), (0.66, 0.42, 0.9))
    box("g_belt", (0, 0, 1.06), (0.70, 0.46, 0.12), bevel=0.01)
    box("g_pauldronL", (-0.42, 0, 1.86), (0.24, 0.44, 0.16))
    box("g_pauldronR", (0.42, 0, 1.86), (0.24, 0.44, 0.16))
    # head + jaw + eyes
    sphere("g_head", (0, 0, 2.14), 0.26)
    box("g_jaw", (0, 0.14, 2.02), (0.30, 0.22, 0.16), bevel=0.01)
    box("g_eyeL", (-0.10, 0.22, 2.20), (0.07, 0.06, 0.05), bevel=0)
    box("g_eyeR", (0.10, 0.22, 2.20), (0.07, 0.06, 0.05), bevel=0)
    # arms (shoulder pivot at C at z=1.85)
    box("g_armL", (-0.47, 0, 1.5), (0.20, 0.20, 0.76))
    box("g_armR", (0.47, 0, 1.5), (0.20, 0.20, 0.76))
    # rifle: barrel + stock + magazine, joined in one part
    barrel = cyl("g_gun_b", (0.47, 0.38, 1.52), 0.045, 0.72,
                 rot=(math.pi / 2, 0, 0))
    stock = box("g_gun_s", (0.47, 0.02, 1.48), (0.10, 0.30, 0.14), bevel=0.01)
    mag = box("g_gun_m", (0.47, 0.16, 1.36), (0.07, 0.10, 0.18), bevel=0.01)
    join([barrel, stock, mag], "g_gun")
    export("grunt")


# --------------------------------------------------------------- knight ----

def knight():
    clear()
    box("k_legL", (-0.28, 0, 0.6), (0.38, 0.38, 1.2))
    box("k_legR", (0.28, 0, 0.6), (0.38, 0.38, 1.2))
    box("k_bootL", (-0.28, 0.08, 0.1), (0.40, 0.5, 0.2))
    box("k_bootR", (0.28, 0.08, 0.1), (0.40, 0.5, 0.2))
    # massive torso + raised chest
    box("k_torso", (0, 0, 1.7), (0.92, 0.58, 1.0))
    box("k_chest", (0, 0.16, 1.85), (0.62, 0.34, 0.62))
    box("k_belt", (0, 0, 1.26), (0.96, 0.62, 0.14), bevel=0.01)
    # head + horns + eyes
    sphere("k_head", (0, 0, 2.5), 0.30)
    cone("k_hornL", (-0.24, 0, 2.78), 0.08, 0.42, rot=(0, 0.5, 0))
    cone("k_hornR", (0.24, 0, 2.78), 0.08, 0.42, rot=(0, -0.5, 0))
    box("k_eyeL", (-0.11, 0.26, 2.54), (0.08, 0.06, 0.06), bevel=0)
    box("k_eyeR", (0.11, 0.26, 2.54), (0.08, 0.06, 0.06), bevel=0)
    # huge arms
    box("k_armL", (-0.64, 0, 1.72), (0.28, 0.28, 0.92))
    box("k_armR", (0.64, 0, 1.72), (0.28, 0.28, 0.92))
    box("k_fistL", (-0.64, 0.04, 1.2), (0.30, 0.30, 0.26))
    box("k_fistR", (0.64, 0.04, 1.2), (0.30, 0.30, 0.26))
    export("knight")


# ------------------------------------------------------------------ dog ----

def dog():
    clear()
    # elongated body
    sphere("d_body", (0, 0, 0.72), 0.3, scale=(1.0, 1.9, 0.95))
    box("d_hump", (0, -0.1, 0.92), (0.4, 0.6, 0.24))
    # head + muzzle + eyes + ears
    sphere("d_head", (0, 0.62, 0.94), 0.22)
    box("d_snout", (0, 0.84, 0.88), (0.20, 0.26, 0.16), bevel=0.01)
    box("d_eyeL", (-0.09, 0.78, 1.0), (0.05, 0.05, 0.05), bevel=0)
    box("d_eyeR", (0.09, 0.78, 1.0), (0.05, 0.05, 0.05), bevel=0)
    cone("d_earL", (-0.12, 0.56, 1.16), 0.06, 0.2, rot=(0.3, 0, 0.2))
    cone("d_earR", (0.12, 0.56, 1.16), 0.06, 0.2, rot=(0.3, 0, -0.2))
    # 4 legs (pivot at C at the top of the leg)
    cyl("d_legFL", (-0.22, 0.38, 0.34), 0.06, 0.62)
    cyl("d_legFR", (0.22, 0.38, 0.34), 0.06, 0.62)
    cyl("d_legBL", (-0.22, -0.38, 0.34), 0.06, 0.62)
    cyl("d_legBR", (0.22, -0.38, 0.34), 0.06, 0.62)
    # tail tilted up
    cyl("d_tail", (0, -0.62, 0.92), 0.045, 0.44, rot=(0.9, 0, 0))
    export("dog")


def main():
    print("generating models in", os.path.normpath(OUT))
    grunt()
    knight()
    dog()
    print("done.")


main()