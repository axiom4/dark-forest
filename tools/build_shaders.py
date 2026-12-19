#!/usr/bin/env python3
"""Build the shaders for the GPU backends (Metal, Vulkan) from the GLSL embedded in the sources.

The game keeps one GLSL source per program (the OpenGL one, in src/gfx.c and src/world.c). This script
rewrites it as Vulkan GLSL (uniform blocks, explicit locations), compiles it to SPIR-V with glslang and
translates that to Metal with spirv-cross. For each program it writes into assets/shaders/:
  NAME.vert.spv NAME.frag.spv NAME.vert.msl NAME.frag.msl NAME.json (where each uniform lives)
and, when dxc is available (on PATH, or its command in $DXC), NAME.vert.dxil NAME.frag.dxil for Direct3D 12:
SPIR-V -> HLSL (shader model 6.0) with spirv-cross, then dxc. The descriptor sets of the Vulkan GLSL become the
register spaces SDL's D3D12 driver expects (vertex: samplers 0, uniforms 1; fragment: samplers 2, uniforms 3).
Without dxc the .dxil files are left as they are and the game keeps using Vulkan on Windows.
Usage: tools/build_shaders.py            (needs glslang and spirv-cross)
"""
import json, os, re, shlex, shutil, subprocess, sys, tempfile

TMP = tempfile.TemporaryDirectory()      # removed at exit
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "shaders")

def c_strings(text, name):
    """the concatenated string literals of `static const char *NAME = "..." "...";`"""
    m = re.search(r'(?:static const char \*|#define )%s\b\s*=?(.*?)(?:;\n|\n\n)' % name, text, re.S)
    if not m:
        sys.exit("shader source %s not found" % name)
    lit = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1))
    return "".join(l.encode().decode("unicode_escape") for l in lit)

def common():
    t = open(os.path.join(ROOT, "src/gfx_gl.c")).read()
    m = re.search(r'#define GLSL_COMMON((?:.*\\\n)*.*)', t)    # the macro: all its continuation lines
    return "".join(l.encode().decode("unicode_escape") for l in re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)))

PROGRAMS = {
    "uber": ("src/gfx.c", "UBER_VS", "UBER_FS"),
    "world": ("src/world.c", "WORLD_VS", "WORLD_FS"),
    "water": ("src/world.c", "WATER_VS", "WATER_FS"),
    "sky": ("src/world.c", "SKY_VS", "SKY_FS"),
}
ATTRS = "layout(location=0) in vec3 a_pos;\nlayout(location=1) in vec3 a_nrm;\nlayout(location=2) in vec4 a_col;\nlayout(location=3) in vec3 a_tc;\n"

def convert(body, stage, locs):
    src = common() + body
    uniforms, samplers, varyings = [], [], []
    def grab_uniform(m):
        typ = m.group(1)
        for d in m.group(2).split(","):
            d = d.strip()
            (samplers if typ.startswith("sampler") else uniforms).append((typ, d))
        return ""
    src = src.replace('gl_FragCoord.xy / scr', 'vec2(gl_FragCoord.x, scr.y - gl_FragCoord.y) / scr')   # Vulkan/Metal window origin is top-left
    src = re.sub(r'uniform\s+(\w+)\s+([^;]+);', grab_uniform, src)
    def grab_varying(m):
        typ = m.group(1)
        for d in m.group(2).split(","):
            varyings.append((typ, d.strip()))
        return ""
    src = re.sub(r'varying\s+(\w+)\s+([^;]+);', grab_varying, src)
    seen, uu = set(), []
    for t, d in uniforms:
        if d not in seen: seen.add(d); uu.append((t, d))
    vs = stage == "vert"
    out = "#version 450\n#define tex2D texture\n"
    if uu:
        out += "layout(std140, set=%d, binding=0) uniform %s {\n" % (1 if vs else 3, "VU" if vs else "FU")
        out += "".join("  %s %s;\n" % (t, d) for t, d in uu) + "};\n"
    for i, (t, d) in enumerate(samplers):
        out += "layout(set=%d, binding=%d) uniform %s %s;\n" % (0 if vs else 2, i, t, d)
    if vs:
        out += ATTRS
        for t, d in varyings:
            locs.setdefault(d, len(locs))
            out += "layout(location=%d) out %s %s;\n" % (locs[d], t, d)
    else:
        for t, d in varyings:
            out += "layout(location=%d) in %s %s;\n" % (locs[d], t, d)
        out += "layout(location=0) out vec4 gfx_FragColor;\n"
    return out + src, [d for t, d in samplers]

def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit("%s\n%s%s" % (" ".join(cmd), r.stdout, r.stderr))
    return r.stdout

def dxil(glsl, stage, out):
    """Direct3D 12 shader from the Vulkan GLSL; False if there is no dxc.
    HLSL has no point size, so the stars (the only points) are one pixel there."""
    dxc = shlex.split(os.environ.get("DXC", "")) or ([shutil.which("dxc")] if shutil.which("dxc") else None)
    if not dxc:
        return False
    with tempfile.TemporaryDirectory() as tmp:
        f = os.path.join(tmp, "s." + stage)
        open(f, "w").write(re.sub(r"gl_PointSize\s*=[^;]*;", "", glsl))
        spv = os.path.join(tmp, "s.spv")
        run(["glslang", "-V", f, "-o", spv])
        hlsl = os.path.join(tmp, "s.hlsl")
        open(hlsl, "w").write(run(["spirv-cross", spv, "--hlsl", "--shader-model", "60"]))
        run(dxc + ["-T", "vs_6_0" if stage == "vert" else "ps_6_0", "-E", "main", "-Fo", out, hlsl])
    return True

def reflect(spv):
    d = json.loads(run(["spirv-cross", spv, "--reflect"]))
    members = {}
    for ubo in d.get("ubos", []):
        for m in d["types"][ubo["type"]]["members"]:
            members[m["name"]] = {"off": m["offset"], "type": m["type"], "stride": m.get("array_stride", m.get("matrix_stride", 0)),
                                  "n": (m.get("array") or [1])[0]}
    size = d["ubos"][0]["block_size"] if d.get("ubos") else 0
    return {"size": size, "members": members}

def check_es():
    head = "#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D;\n#define tex2D texture\n"
    tmp = TMP.name
    for name, (path, vsn, fsn) in PROGRAMS.items():
        text = open(os.path.join(ROOT, path)).read()
        for stage, sym in (("vert", vsn), ("frag", fsn)):
            vs = stage == "vert"
            src = head + ("#define attribute in\n#define varying out\n" if vs else "#define varying in\nout vec4 gfx_FragColor;\n")
            src += common() + ("attribute vec3 a_pos, a_nrm, a_tc; attribute vec4 a_col;\n" if vs else "") + c_strings(text, sym)
            f = os.path.join(tmp, "%s.%s" % (name, stage))
            open(f, "w").write(src)
            run(["glslang", f])
        print("es", name, "ok")

def main():
    os.makedirs(OUT, exist_ok=True)
    tmp = TMP.name
    for name, (path, vsn, fsn) in PROGRAMS.items():
        text = open(os.path.join(ROOT, path)).read()
        info, locs = {}, {}
        for stage, sym in (("vert", vsn), ("frag", fsn)):
            glsl, samplers = convert(c_strings(text, sym), stage, locs)
            f = os.path.join(tmp, "%s.%s" % (name, stage))
            open(f, "w").write(glsl)
            spv = os.path.join(OUT, "%s.%s.spv" % (name, stage))
            run(["glslang", "-V", f, "-o", spv])
            open(os.path.join(OUT, "%s.%s.msl" % (name, stage)), "w").write(run(["spirv-cross", spv, "--msl", "--msl-version", "20000"]))
            if not dxil(glsl, stage, os.path.join(OUT, "%s.%s.dxil" % (name, stage))):
                print("WARNING no dxc: %s.%s.dxil NOT rebuilt (Direct3D 12 uses the old one)" % (name, stage))
            info[stage] = reflect(spv)
            info[stage]["samplers"] = samplers
        json.dump(info, open(os.path.join(OUT, name + ".json"), "w"), indent=1)
        print("shader", name, "ok")

check_es() if "--check-es" in sys.argv else main()
