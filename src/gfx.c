/* GFX — see include/gfx.h.
 *
 * State (matrices, current vertex attributes, lights, fog, material, flags)
 * lives here as plain data. Geometry is collected into vertex arrays and
 * drawn with shaders; the fixed-function lighting/fog/texturing model is
 * reproduced by the "uber" program below, and the same uniforms feed the
 * game's own programs (world, water, sky). Everything that issues GL
 * draw commands is in this file. */
#include "forest.h"

#include <stddef.h>
#ifndef GL_PROGRAM_POINT_SIZE
#define GL_PROGRAM_POINT_SIZE 0x8642
#endif
#define MAXSTK 32
typedef struct { float p[3], n[3], c[4], t[3]; } Vtx;      /* 13 floats: attributes 0..3 */

enum { G_MAT, G_LIGHT, G_MTL, G_FOG, G_FLAG, G_TGEN, NGROUP };
enum { M_MV, M_PR, M_TM };

static struct {
    float mv[MAXSTK][16], pr[MAXSTK][16], tm[MAXSTK][16];
    int dmv, dpr, dtm, mode;
    float color[4], normal[3], tc[3];
    int lighting, fog, tex, alphaTest, texgen, colorMat, twoSide, flat, lon[5];
    float lpos[5][4], ldif[5][4], lamb[5][4], latt[5][3];
    float lmamb[4];
    float mamb[4], mdif[4], mspec[4], memis[4], shin;
    float fogc[4], fogStart, fogEnd, alphaRef;
    float planeS[4], planeT[4];
    float point, line;
    unsigned ver[NGROUP];
} G;

/* ---- matrices (column-major, as OpenGL) ---- */
static float *cur(void) { return G.mode == M_MV ? G.mv[G.dmv] : G.mode == M_PR ? G.pr[G.dpr] : G.tm[G.dtm]; }
static int *curDepth(void) { return G.mode == M_MV ? &G.dmv : G.mode == M_PR ? &G.dpr : &G.dtm; }
static void matDirty(void) { G.ver[G_MAT]++; }

static void ident(float *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static void mul(float *r, const float *a, const float *b) {           /* r = a * b */
    float t[16];
    for (int c = 0; c < 4; c++)
        for (int rw = 0; rw < 4; rw++)
            t[c * 4 + rw] = a[rw] * b[c * 4] + a[4 + rw] * b[c * 4 + 1] + a[8 + rw] * b[c * 4 + 2] + a[12 + rw] * b[c * 4 + 3];
    memcpy(r, t, 64);
}
void gfxMatrixMode(GLenum m) { G.mode = m == GL_PROJECTION ? M_PR : m == GL_TEXTURE ? M_TM : M_MV; }
void gfxPushMatrix(void) {
    int *d = curDepth();
    if (*d + 1 >= MAXSTK) return;
    float *m = cur();
    (*d)++;
    memcpy(cur(), m, 64);
}
void gfxPopMatrix(void) { int *d = curDepth(); if (*d > 0) { (*d)--; matDirty(); } }
void gfxLoadIdentity(void) { ident(cur()); matDirty(); }
void gfxLoadMatrixf(const float *m) { memcpy(cur(), m, 64); matDirty(); }
void gfxMultMatrixf(const float *m) { mul(cur(), cur(), m); matDirty(); }
void gfxTranslatef(float x, float y, float z) {
    float *m = cur();
    for (int i = 0; i < 4; i++) m[12 + i] += m[i] * x + m[4 + i] * y + m[8 + i] * z;
    matDirty();
}
void gfxScalef(float x, float y, float z) {
    float *m = cur();
    for (int i = 0; i < 4; i++) { m[i] *= x; m[4 + i] *= y; m[8 + i] *= z; }
    matDirty();
}
void gfxRotatef(float deg, float x, float y, float z) {
    float l = sqrtf(x * x + y * y + z * z);
    if (l < 1e-9f) return;
    x /= l; y /= l; z /= l;
    float a = deg * 0.017453292519943295f, c = cosf(a), s = sinf(a), k = 1 - c;
    float r[16] = {x * x * k + c, y * x * k + z * s, z * x * k - y * s, 0,
                   x * y * k - z * s, y * y * k + c, z * y * k + x * s, 0,
                   x * z * k + y * s, y * z * k - x * s, z * z * k + c, 0,
                   0, 0, 0, 1};
    gfxMultMatrixf(r);
}
void gfxOrtho(double l, double r, double b, double t, double n, double f) {
    float m[16] = {0};
    m[0] = (float)(2 / (r - l)); m[5] = (float)(2 / (t - b)); m[10] = (float)(-2 / (f - n));
    m[12] = (float)(-(r + l) / (r - l)); m[13] = (float)(-(t + b) / (t - b)); m[14] = (float)(-(f + n) / (f - n)); m[15] = 1;
    gfxMultMatrixf(m);
}
void gfxFrustum(double l, double r, double b, double t, double n, double f) {
    float m[16] = {0};
    m[0] = (float)(2 * n / (r - l)); m[5] = (float)(2 * n / (t - b));
    m[8] = (float)((r + l) / (r - l)); m[9] = (float)((t + b) / (t - b));
    m[10] = (float)(-(f + n) / (f - n)); m[11] = -1; m[14] = (float)(-2 * f * n / (f - n));
    gfxMultMatrixf(m);
}
/* inverse-transpose of the upper 3x3 of the modelview, column-major */
static void normalMatrix(const float *m, float *o) {
    float a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], i = m[10];
    float A = e * i - f * h, B = f * g - d * i, C = d * h - e * g;
    float det = a * A + b * B + c * C;
    float k = fabsf(det) > 1e-12f ? 1 / det : 1;
    o[0] = A * k;                o[3] = B * k;                o[6] = C * k;           /* column-major */
    o[1] = (c * h - b * i) * k;  o[4] = (a * i - c * g) * k;  o[7] = (b * g - a * h) * k;
    o[2] = (b * f - c * e) * k;  o[5] = (c * d - a * f) * k;  o[8] = (a * e - b * d) * k;
}

/* ---- enables ---- */
static int *flagOf(GLenum cap, int *grp) {
    *grp = G_FLAG;
    switch (cap) {
    case GL_LIGHTING: return &G.lighting;
    case GL_FOG: return &G.fog;
    case GL_TEXTURE_2D: return &G.tex;
    case GL_ALPHA_TEST: return &G.alphaTest;
    case GL_COLOR_MATERIAL: return &G.colorMat;
    case GL_TEXTURE_GEN_S: case GL_TEXTURE_GEN_T: return &G.texgen;
    case GL_NORMALIZE: { static int ignored; return &ignored; }    /* normals are always renormalized */
    case GL_LIGHT0: case GL_LIGHT0 + 1: case GL_LIGHT0 + 2: case GL_LIGHT0 + 3: case GL_LIGHT0 + 4:
        *grp = G_LIGHT; return &G.lon[cap - GL_LIGHT0];
    default: return NULL;
    }
}
void gfxEnable(GLenum cap) {
    int g, *f = flagOf(cap, &g);
    if (f) { *f = 1; G.ver[g]++; } else glEnable(cap);
}
void gfxDisable(GLenum cap) {
    int g, *f = flagOf(cap, &g);
    if (f) { *f = 0; G.ver[g]++; } else glDisable(cap);
}
int gfxIsEnabled(GLenum cap) {
    int g, *f = flagOf(cap, &g);
    return f ? *f : glIsEnabled(cap);
}
void gfxShadeModel(GLenum m) { G.flat = m == GL_FLAT; }

/* meshes being recorded: state changes inside them are kept with the geometry */
typedef struct { int tex; int hasEm; float em[4]; int first, count; } Seg;
typedef struct { Vtx *v; int n, cap; Seg *seg; int ns, cs; GLuint vbo; int used, dirty; } Mesh;
static Mesh *meshes;
static int nmesh, capMesh;
static Mesh *rec;                          /* mesh being recorded */
static int recColorSet, recPendTex, recPendEm;
static GLuint recTex;
static float recEm[4];

/* ---- lighting, fog, material ---- */
static void xform(const float *m, const float *v, float *o) {
    for (int i = 0; i < 4; i++) o[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3];
}
void gfxLightfv(GLenum light, GLenum pname, const float *v) {
    int i = light - GL_LIGHT0;
    if (i < 0 || i > 4) return;
    if (pname == GL_POSITION) xform(G.mv[G.dmv], v, G.lpos[i]);       /* eye space, at the time of the call */
    else if (pname == GL_DIFFUSE) memcpy(G.ldif[i], v, 16);
    else if (pname == GL_AMBIENT) memcpy(G.lamb[i], v, 16);
    G.ver[G_LIGHT]++;
}
void gfxLightf(GLenum light, GLenum pname, float v) {
    int i = light - GL_LIGHT0;
    if (i < 0 || i > 4) return;
    if (pname == GL_CONSTANT_ATTENUATION) G.latt[i][0] = v;
    else if (pname == GL_LINEAR_ATTENUATION) G.latt[i][1] = v;
    else if (pname == GL_QUADRATIC_ATTENUATION) G.latt[i][2] = v;
    G.ver[G_LIGHT]++;
}
void gfxLightModelfv(GLenum pname, const float *v) {
    if (pname == GL_LIGHT_MODEL_AMBIENT) memcpy(G.lmamb, v, 16);
    else if (pname == GL_LIGHT_MODEL_TWO_SIDE) G.twoSide = v[0] != 0;
    G.ver[G_MTL]++; G.ver[G_FLAG]++;
}
void gfxMaterialfv(GLenum face, GLenum pname, const float *v) {
    (void)face;
    if (rec && pname == GL_EMISSION) { memcpy(recEm, v, 16); recPendEm = 1; return; }
    float *d = pname == GL_AMBIENT ? G.mamb : pname == GL_DIFFUSE ? G.mdif : pname == GL_SPECULAR ? G.mspec :
               pname == GL_EMISSION ? G.memis : pname == GL_AMBIENT_AND_DIFFUSE ? G.mdif : NULL;
    if (!d) return;
    memcpy(d, v, 16);
    if (pname == GL_AMBIENT_AND_DIFFUSE) memcpy(G.mamb, v, 16);
    G.ver[G_MTL]++;
}
void gfxMaterialf(GLenum face, GLenum pname, float v) { (void)face; if (pname == GL_SHININESS) { G.shin = v; G.ver[G_MTL]++; } }
void gfxFogfv(GLenum pname, const float *v) { if (pname == GL_FOG_COLOR) { memcpy(G.fogc, v, 16); G.ver[G_FOG]++; } }
void gfxFogf(GLenum pname, float v) {
    if (pname == GL_FOG_START) G.fogStart = v; else if (pname == GL_FOG_END) G.fogEnd = v;
    G.ver[G_FOG]++;
}
void gfxAlphaGreater(float ref) { G.alphaRef = ref; G.ver[G_FLAG]++; }
void gfxTexGenPlanes(const float *s, const float *t) { memcpy(G.planeS, s, 16); memcpy(G.planeT, t, 16); G.ver[G_TGEN]++; }
void gfxPointSize(float px) { G.point = px; G.ver[G_FLAG]++; }
void gfxLineWidth(float px) { G.line = px; }
void gfxGetFloatv(GLenum what, float *o) {
    switch (what) {
    case GL_CURRENT_COLOR: memcpy(o, G.color, 16); break;
    case GL_MODELVIEW_MATRIX: memcpy(o, G.mv[G.dmv], 64); break;
    case GL_PROJECTION_MATRIX: memcpy(o, G.pr[G.dpr], 64); break;
    case GL_FOG_COLOR: memcpy(o, G.fogc, 16); break;
    default: glGetFloatv(what, o);
    }
}

/* what glPushAttrib/PopAttrib saved: the shim flags plus the GL switches the game toggles around its passes */
typedef struct {
    int lighting, fog, tex, alphaTest, texgen, colorMat, twoSide, flat, lon[5];
    float color[4], alphaRef;
    GLboolean depth, cull, blend, depthMask;
    GLint bsrc, bdst, vp[4];
} Saved;
static Saved saved[4];
static int nsaved;
void gfxSaveState(void) {
    if (nsaved >= 4) return;
    Saved *s = &saved[nsaved++];
    s->lighting = G.lighting; s->fog = G.fog; s->tex = G.tex; s->alphaTest = G.alphaTest; s->texgen = G.texgen;
    s->colorMat = G.colorMat; s->twoSide = G.twoSide; s->flat = G.flat; memcpy(s->lon, G.lon, sizeof(G.lon));
    memcpy(s->color, G.color, 16); s->alphaRef = G.alphaRef;
    s->depth = glIsEnabled(GL_DEPTH_TEST); s->cull = glIsEnabled(GL_CULL_FACE); s->blend = glIsEnabled(GL_BLEND);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &s->depthMask);
    glGetIntegerv(GL_BLEND_SRC_RGB, &s->bsrc); glGetIntegerv(GL_BLEND_DST_RGB, &s->bdst);
    glGetIntegerv(GL_VIEWPORT, s->vp);
}
void gfxRestoreState(void) {
    if (nsaved <= 0) return;
    Saved *s = &saved[--nsaved];
    G.lighting = s->lighting; G.fog = s->fog; G.tex = s->tex; G.alphaTest = s->alphaTest; G.texgen = s->texgen;
    G.colorMat = s->colorMat; G.twoSide = s->twoSide; G.flat = s->flat; memcpy(G.lon, s->lon, sizeof(G.lon));
    memcpy(G.color, s->color, 16); G.alphaRef = s->alphaRef;
    for (int g = 0; g < NGROUP; g++) G.ver[g]++;
    (s->depth ? glEnable : glDisable)(GL_DEPTH_TEST);
    (s->cull ? glEnable : glDisable)(GL_CULL_FACE);
    (s->blend ? glEnable : glDisable)(GL_BLEND);
    glDepthMask(s->depthMask);
    glBlendFunc(s->bsrc, s->bdst);
    glViewport(s->vp[0], s->vp[1], s->vp[2], s->vp[3]);
}

/* ---- shaders ---- */
#define GLSL_VERSION "#version 330 core\n"
#define GLSL_COMMON \
    "uniform mat4 u_mv, u_proj, u_tm; uniform mat3 u_nrm;\n" \
    "uniform vec4 u_lpos[5], u_ldif[5], u_lamb[5], u_lmamb;\n" \
    "uniform vec3 u_latt[5]; uniform float u_lon[5];\n" \
    "uniform vec4 u_mamb, u_mdif, u_mspec, u_memis; uniform float u_shin;\n" \
    "uniform vec4 u_fogc, u_fog;\n"                  /* fog: x = end, y = 1/(end-start) */ \
    "uniform vec4 u_f0, u_f1;\n"                     /* f0: lighting, fog, tex, colormat; f1: texgen, twoside, alpha ref, point size */ \
    "uniform vec4 u_planeS, u_planeT, u_color;\n"
#define GLSL_VS_HEAD GLSL_VERSION "#define attribute in\n#define varying out\n#define tex2D texture\n" GLSL_COMMON \
    "attribute vec3 a_pos, a_nrm, a_tc; attribute vec4 a_col;\n"
#define GLSL_FS_HEAD GLSL_VERSION "#define varying in\n#define tex2D texture\nout vec4 gfx_FragColor;\n" GLSL_COMMON

static const char *UBER_VS =
    "varying vec4 vC, vCb; varying vec3 vT; varying float vFz;\n"
    "void lightAt(int i, vec3 n, vec3 e, vec4 amb, vec4 dif, inout vec3 acc) {\n"
    "  if (u_lon[i] < 0.5) return;\n"
    "  vec3 L = u_lpos[i].xyz - e * u_lpos[i].w; float d = length(L);\n"
    "  float att = u_lpos[i].w > 0.5 ? 1.0 / (u_latt[i].x + u_latt[i].y * d + u_latt[i].z * d * d) : 1.0;\n"
    "  L = normalize(L);\n"
    "  float nl = dot(n, L);\n"
    "  vec3 c = u_lamb[i].rgb * amb.rgb + u_ldif[i].rgb * dif.rgb * max(nl, 0.0);\n"
    "  if (nl > 0.0 && i == 0) c += u_mspec.rgb * pow(max(dot(n, normalize(L + vec3(0.0, 0.0, 1.0))), 0.0), u_shin);\n"
    "  acc += att * c;\n"
    "}\n"
    "void main() {\n"
    "  vec4 p = vec4(a_pos, 1.0), e = u_mv * p;\n"
    "  gl_Position = u_proj * e; gl_PointSize = u_f1.w; vFz = abs(e.z);\n"
    "  vec4 col = a_col.a < 0.0 ? u_color : a_col;\n"
    "  vec4 tc = vec4(a_tc, 1.0);\n"
    "  if (u_f1.x > 0.5) tc = vec4(dot(p, u_planeS), dot(p, u_planeT), 0.0, 1.0);\n"
    "  vT = (u_tm * tc).xyz;\n"
    "  if (u_f0.x > 0.5) {\n"
    "    vec3 n = normalize(u_nrm * a_nrm);\n"
    "    vec4 amb = u_f0.w > 0.5 ? col : u_mamb, dif = u_f0.w > 0.5 ? col : u_mdif;\n"
    "    vec3 f = u_memis.rgb + u_lmamb.rgb * amb.rgb, b = f;\n"
    "    for (int i = 0; i < 5; i++) { lightAt(i, n, e.xyz, amb, dif, f); lightAt(i, -n, e.xyz, amb, dif, b); }\n"
    "    vC = vec4(clamp(f, 0.0, 1.0), clamp(dif.a, 0.0, 1.0));\n"
    "    vCb = u_f1.y > 0.5 ? vec4(clamp(b, 0.0, 1.0), vC.a) : vC;\n"
    "  } else vC = vCb = clamp(col, 0.0, 1.0);\n"
    "}\n";
static const char *UBER_FS =
    "uniform sampler2D tex; varying vec4 vC, vCb; varying vec3 vT; varying float vFz;\n"
    "void main() {\n"
    "  vec4 c = gl_FrontFacing ? vC : vCb;\n"
    "  if (u_f0.z > 0.5) c *= tex2D(tex, vT.xy);\n"
    "  if (c.a <= u_f1.z) discard;\n"
    "  if (u_f0.y > 0.5) c.rgb = mix(u_fogc.rgb, c.rgb, clamp((u_fog.x - vFz) * u_fog.y, 0.0, 1.0));\n"
    "  gfx_FragColor = c;\n"
    "}\n";

/* programs and their uniform locations */
enum { U_MV, U_PROJ, U_TM, U_NRM, U_LPOS, U_LDIF, U_LAMB, U_LMAMB, U_LATT, U_LON, U_MAMB, U_MDIF, U_MSPEC, U_MEMIS, U_SHIN,
       U_FOGC, U_FOG, U_F0, U_F1, U_PLANES, U_PLANET, U_COLOR, U_TEX, NU };
static const char *UNAME[NU] = {"u_mv", "u_proj", "u_tm", "u_nrm", "u_lpos", "u_ldif", "u_lamb", "u_lmamb", "u_latt", "u_lon",
                                "u_mamb", "u_mdif", "u_mspec", "u_memis", "u_shin", "u_fogc", "u_fog", "u_f0", "u_f1",
                                "u_planeS", "u_planeT", "u_color", "tex"};
typedef struct { GLuint id; GLint loc[NU]; unsigned seen[NGROUP]; } Prog;
static Prog progs[16];
static int nprogs;
static Prog *uber, *active;
static GLuint activeId;

static GLuint compile(GLenum type, const char *head, const char *src, const char *name) {
    const char *parts[2] = {head, src};
    GLuint s = glCreateShader(type);
    glShaderSource(s, 2, parts, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "shader %s (%s): %s\n", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
GLuint gfxProgram(const char *name, const char *vs, const char *fs) {
    if (nprogs >= 16) return 0;
    GLuint v = compile(GL_VERTEX_SHADER, GLSL_VS_HEAD, vs, name), f = compile(GL_FRAGMENT_SHADER, GLSL_FS_HEAD, fs, name);
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_nrm");
    glBindAttribLocation(p, 2, "a_col");
    glBindAttribLocation(p, 3, "a_tc");
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "shader %s (link): %s\n", name, log);
        glDeleteProgram(p);
        return 0;
    }
    Prog *pr = &progs[nprogs++];
    memset(pr, 0, sizeof(*pr));
    pr->id = p;
    for (int i = 0; i < NU; i++) pr->loc[i] = glGetUniformLocation(p, UNAME[i]);
    return p;
}
static Prog *progOf(GLuint id) { for (int i = 0; i < nprogs; i++) if (progs[i].id == id) return &progs[i]; return NULL; }

void gfxUseProgram(GLuint p) {
    activeId = p;
    active = p ? progOf(p) : NULL;
    glUseProgram(p);                 /* the game sets its own uniforms right after */
}

/* send the groups of state that changed since this program last drew */
static void syncUniforms(Prog *pr) {
    const GLint *L = pr->loc;
    unsigned *s = pr->seen;
    if (s[G_MAT] != G.ver[G_MAT] + 1) {
        float nm[9];
        normalMatrix(G.mv[G.dmv], nm);
        if (L[U_MV] >= 0) glUniformMatrix4fv(L[U_MV], 1, GL_FALSE, G.mv[G.dmv]);
        if (L[U_PROJ] >= 0) glUniformMatrix4fv(L[U_PROJ], 1, GL_FALSE, G.pr[G.dpr]);
        if (L[U_TM] >= 0) glUniformMatrix4fv(L[U_TM], 1, GL_FALSE, G.tm[G.dtm]);
        if (L[U_NRM] >= 0) glUniformMatrix3fv(L[U_NRM], 1, GL_FALSE, nm);
        s[G_MAT] = G.ver[G_MAT] + 1;
    }
    if (s[G_LIGHT] != G.ver[G_LIGHT] + 1) {
        float on[5];
        for (int i = 0; i < 5; i++) on[i] = (float)G.lon[i];
        if (L[U_LPOS] >= 0) glUniform4fv(L[U_LPOS], 5, &G.lpos[0][0]);
        if (L[U_LDIF] >= 0) glUniform4fv(L[U_LDIF], 5, &G.ldif[0][0]);
        if (L[U_LAMB] >= 0) glUniform4fv(L[U_LAMB], 5, &G.lamb[0][0]);
        if (L[U_LATT] >= 0) glUniform3fv(L[U_LATT], 5, &G.latt[0][0]);
        if (L[U_LON] >= 0) glUniform1fv(L[U_LON], 5, on);
        s[G_LIGHT] = G.ver[G_LIGHT] + 1;
    }
    if (s[G_MTL] != G.ver[G_MTL] + 1) {
        if (L[U_LMAMB] >= 0) glUniform4fv(L[U_LMAMB], 1, G.lmamb);
        if (L[U_MAMB] >= 0) glUniform4fv(L[U_MAMB], 1, G.mamb);
        if (L[U_MDIF] >= 0) glUniform4fv(L[U_MDIF], 1, G.mdif);
        if (L[U_MSPEC] >= 0) glUniform4fv(L[U_MSPEC], 1, G.mspec);
        if (L[U_MEMIS] >= 0) glUniform4fv(L[U_MEMIS], 1, G.memis);
        if (L[U_SHIN] >= 0) glUniform1f(L[U_SHIN], G.shin);
        s[G_MTL] = G.ver[G_MTL] + 1;
    }
    if (s[G_FOG] != G.ver[G_FOG] + 1) {
        float d = G.fogEnd - G.fogStart;
        if (L[U_FOGC] >= 0) glUniform4fv(L[U_FOGC], 1, G.fogc);
        if (L[U_FOG] >= 0) glUniform4f(L[U_FOG], G.fogEnd, d != 0 ? 1 / d : 1, 0, 0);
        s[G_FOG] = G.ver[G_FOG] + 1;
    }
    if (s[G_FLAG] != G.ver[G_FLAG] + 1) {
        if (L[U_F0] >= 0) glUniform4f(L[U_F0], (float)G.lighting, (float)G.fog, (float)G.tex, (float)G.colorMat);
        if (L[U_F1] >= 0) glUniform4f(L[U_F1], (float)G.texgen, (float)G.twoSide, G.alphaTest ? G.alphaRef : -1.0f, G.point);
        s[G_FLAG] = G.ver[G_FLAG] + 1;
    }
    if (s[G_TGEN] != G.ver[G_TGEN] + 1) {
        if (L[U_PLANES] >= 0) glUniform4fv(L[U_PLANES], 1, G.planeS);
        if (L[U_PLANET] >= 0) glUniform4fv(L[U_PLANET], 1, G.planeT);
        s[G_TGEN] = G.ver[G_TGEN] + 1;
    }
    if (L[U_COLOR] >= 0) glUniform4fv(L[U_COLOR], 1, G.color);
    if (L[U_TEX] >= 0 && pr == uber) glUniform1i(L[U_TEX], 0);
}

/* ---- vertex streams ---- */
static GLuint vboImm, vboIdx;
static int unitsOn;

static void attribs(void) {                      /* the buffer bound to GL_ARRAY_BUFFER holds Vtx */
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, p));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, n));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, c));
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, t));
}
static void arraysOn(void)  { for (int i = 0; i < 4; i++) glEnableVertexAttribArray(i); unitsOn = 1; }
static void arraysOff(void) { for (int i = 0; i < 4; i++) glDisableVertexAttribArray(i); unitsOn = 0; }

/* bind the program that draws now and bring its uniforms up to date */
static void useProg(void) {
    Prog *pr = active ? active : uber;
    glUseProgram(pr->id);
    syncUniforms(pr);
}
/* draw vertices already in the stream buffer (offsets are in vertices) */
static void drawStream(GLuint vbo, int first, int count, GLenum mode) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    attribs();
    arraysOn();
    useProg();
    glDrawArrays(mode, first, count);
    arraysOff();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (!active) glUseProgram(0);
    else glUseProgram(activeId);
}

/* ---- immediate geometry ---- */
typedef struct { Vtx *v; int n, cap; } VList;
static VList im, tri;                      /* vertices as given / expanded to triangles */
static GLenum imMode;
static int inBegin;


static Vtx *grow(VList *l, int add) {
    if (l->n + add > l->cap) {
        l->cap = (l->n + add) * 2 + 64;
        l->v = realloc(l->v, (size_t)l->cap * sizeof(Vtx));
        if (!l->v) { fprintf(stderr, "gfx: out of memory\n"); exit(1); }
    }
    return l->v + l->n;
}

void gfxColor4f(float r, float g, float b, float a) { G.color[0] = r; G.color[1] = g; G.color[2] = b; G.color[3] = a; recColorSet = 1; }
void gfxColor3f(float r, float g, float b) { gfxColor4f(r, g, b, 1); }
void gfxColor3fv(const float *c) { gfxColor4f(c[0], c[1], c[2], 1); }
void gfxColor4fv(const float *c) { gfxColor4f(c[0], c[1], c[2], c[3]); }
void gfxNormal3f(float x, float y, float z) { G.normal[0] = x; G.normal[1] = y; G.normal[2] = z; }
void gfxNormal3fv(const float *n) { gfxNormal3f(n[0], n[1], n[2]); }
void gfxTexCoord2f(float s, float t) { G.tc[0] = s; G.tc[1] = t; G.tc[2] = 0; }
void gfxTexCoord2fv(const float *t) { gfxTexCoord2f(t[0], t[1]); }
void gfxTexCoord3f(float s, float t, float p) { G.tc[0] = s; G.tc[1] = t; G.tc[2] = p; }

void gfxBegin(GLenum mode) { imMode = mode; im.n = 0; inBegin = 1; }
void gfxVertex3f(float x, float y, float z) {
    if (!inBegin) return;
    Vtx *v = grow(&im, 1);
    v->p[0] = x; v->p[1] = y; v->p[2] = z;
    memcpy(v->n, G.normal, 12);
    if (rec && !recColorSet) { v->c[0] = v->c[1] = v->c[2] = 0; v->c[3] = -1; }   /* the color of whoever draws the mesh */
    else memcpy(v->c, G.color, 16);
    memcpy(v->t, G.tc, 12);
    im.n++;
}
void gfxVertex2f(float x, float y) { gfxVertex3f(x, y, 0); }
void gfxVertex3fv(const float *v) { gfxVertex3f(v[0], v[1], v[2]); }

static void copyV(Vtx *d, const Vtx *s) { *d = *s; }
/* a primitive's color and normal come from its last vertex when flat */
static void flatten(Vtx *a, int n, const Vtx *src) { for (int i = 0; i < n; i++) { memcpy(a[i].c, src->c, 16); memcpy(a[i].n, src->n, 12); } }
static void addTri(const Vtx *a, const Vtx *b, const Vtx *c, const Vtx *prov) {
    Vtx *o = grow(&tri, 3);
    copyV(o, a); copyV(o + 1, b); copyV(o + 2, c);
    if (G.flat && prov) flatten(o, 3, prov);
    tri.n += 3;
}
static void addLine(const Vtx *a, const Vtx *b, float w) {          /* screen-space quad of width w pixels */
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    const float *pm = G.pr[G.dpr], *mm = G.mv[G.dmv];
    float ca[4], cb[4], e[4], pa[4] = {a->p[0], a->p[1], a->p[2], 1}, pb[4] = {b->p[0], b->p[1], b->p[2], 1};
    xform(mm, pa, e); xform(pm, e, ca);
    xform(mm, pb, e); xform(pm, e, cb);
    if (ca[3] < 1e-4f || cb[3] < 1e-4f) return;                       /* behind the camera: not clipped, dropped */
    float ax = ca[0] / ca[3] * vp[2] * 0.5f, ay = ca[1] / ca[3] * vp[3] * 0.5f;
    float bx = cb[0] / cb[3] * vp[2] * 0.5f, by = cb[1] / cb[3] * vp[3] * 0.5f;
    float dx = bx - ax, dy = by - ay, l = sqrtf(dx * dx + dy * dy);
    if (l < 1e-6f) return;
    float nx = -dy / l * w * 0.5f * 2 / vp[2], ny = dx / l * w * 0.5f * 2 / vp[3];   /* NDC offset */
    /* build in clip space via an identity pass: positions are already clip coordinates */
    Vtx q[4];
    q[0] = *a; q[1] = *a; q[2] = *b; q[3] = *b;
    float sg[4] = {1, -1, -1, 1};
    const float *cc[4] = {ca, ca, cb, cb};
    for (int i = 0; i < 4; i++) {
        q[i].p[0] = cc[i][0] / cc[i][3] + sg[i] * nx; q[i].p[1] = cc[i][1] / cc[i][3] + sg[i] * ny; q[i].p[2] = cc[i][2] / cc[i][3];
    }
    Vtx *o = grow(&tri, 6);
    int ix[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) copyV(o + i, &q[ix[i]]);
    tri.n += 6;
}

/* put the pending Begin..End batch into `tri` as triangles (lines as clip-space quads) */
static int assemble(int *clipSpace) {
    Vtx *v = im.v;
    int n = im.n;
    tri.n = 0;
    *clipSpace = 0;
    switch (imMode) {
    case GL_TRIANGLES:
        for (int i = 0; i + 2 < n; i += 3) addTri(v + i, v + i + 1, v + i + 2, v + i + 2);
        break;
    case GL_TRIANGLE_STRIP:
        for (int i = 0; i + 2 < n; i++) {
            if (i & 1) addTri(v + i + 1, v + i, v + i + 2, v + i + 2); else addTri(v + i, v + i + 1, v + i + 2, v + i + 2);
        }
        break;
    case GL_TRIANGLE_FAN:
        for (int i = 1; i + 1 < n; i++) addTri(v, v + i, v + i + 1, v + i + 1);
        break;
    case GL_QUADS:
        for (int i = 0; i + 3 < n; i += 4) { addTri(v + i, v + i + 1, v + i + 2, v + i + 3); addTri(v + i, v + i + 2, v + i + 3, v + i + 3); }
        break;
    case GL_QUAD_STRIP:
        for (int i = 0; i + 3 < n; i += 2) { addTri(v + i, v + i + 1, v + i + 3, v + i + 3); addTri(v + i, v + i + 3, v + i + 2, v + i + 3); }
        break;
    case GL_LINES:
        *clipSpace = 1;
        for (int i = 0; i + 1 < n; i += 2) addLine(v + i, v + i + 1, G.line);
        break;
    case GL_LINE_STRIP:
        *clipSpace = 1;
        for (int i = 0; i + 1 < n; i++) addLine(v + i, v + i + 1, G.line);
        break;
    default: break;
    }
    return tri.n;
}

/* upload vertices to the stream buffer and draw them */
static void streamDraw(const Vtx *v, int n, GLenum mode) {
    glBindBuffer(GL_ARRAY_BUFFER, vboImm);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(Vtx), v, GL_STREAM_DRAW);
    drawStream(vboImm, 0, n, mode);
}

/* record triangles into a mesh, transformed by the local matrix */
static void recordTris(const Vtx *v, int n) {
    if (rec->ns == 0 || recPendTex || recPendEm) {
        if (rec->ns == rec->cs) { rec->cs = rec->cs * 2 + 4; rec->seg = realloc(rec->seg, rec->cs * sizeof(Seg)); }
        Seg *s = &rec->seg[rec->ns++];
        memset(s, 0, sizeof(*s));
        s->tex = recPendTex ? (int)recTex : 0;
        s->hasEm = recPendEm;
        memcpy(s->em, recEm, 16);
        s->first = rec->n;
        recPendTex = recPendEm = 0;
    }
    float nm[9];
    const float *m = G.mv[G.dmv];
    normalMatrix(m, nm);
    VList tmp = {rec->v, rec->n, rec->cap};
    Vtx *o = grow(&tmp, n);
    for (int i = 0; i < n; i++) {
        o[i] = v[i];
        float x = v[i].p[0], y = v[i].p[1], z = v[i].p[2];
        o[i].p[0] = m[0] * x + m[4] * y + m[8] * z + m[12];
        o[i].p[1] = m[1] * x + m[5] * y + m[9] * z + m[13];
        o[i].p[2] = m[2] * x + m[6] * y + m[10] * z + m[14];
        float nx = v[i].n[0], ny = v[i].n[1], nz = v[i].n[2];
        float a = nm[0] * nx + nm[3] * ny + nm[6] * nz, b = nm[1] * nx + nm[4] * ny + nm[7] * nz, c = nm[2] * nx + nm[5] * ny + nm[8] * nz;
        float l = sqrtf(a * a + b * b + c * c);
        if (l > 1e-9f) { a /= l; b /= l; c /= l; }
        o[i].n[0] = a; o[i].n[1] = b; o[i].n[2] = c;
    }
    rec->v = tmp.v; rec->cap = tmp.cap;
    rec->n += n;
    rec->seg[rec->ns - 1].count += n;
    rec->dirty = 1;
}

void gfxEnd(void) {
    if (!inBegin) return;
    inBegin = 0;
    if (imMode == GL_POINTS) {
        if (rec) return;
        streamDraw(im.v, im.n, GL_POINTS);
        return;
    }
    int clip;
    int n = assemble(&clip);
    if (n == 0) return;
    if (rec) { recordTris(tri.v, n); return; }
    if (clip) {                                   /* already in clip space: draw with identity matrices */
        float smv[16], spr[16];
        memcpy(smv, G.mv[G.dmv], 64); memcpy(spr, G.pr[G.dpr], 64);
        ident(G.mv[G.dmv]); ident(G.pr[G.dpr]); matDirty();
        streamDraw(tri.v, n, GL_TRIANGLES);
        memcpy(G.mv[G.dmv], smv, 64); memcpy(G.pr[G.dpr], spr, 64); matDirty();
        return;
    }
    streamDraw(tri.v, n, GL_TRIANGLES);
}

void gfxRectf(float x0, float y0, float x1, float y1) {
    gfxBegin(GL_QUADS);
    gfxVertex2f(x0, y0); gfxVertex2f(x1, y0); gfxVertex2f(x1, y1); gfxVertex2f(x0, y1);
    gfxEnd();
}

void gfxBindTexture(GLenum target, GLuint t) {
    if (rec) { recTex = t; recPendTex = 1; return; }
    glBindTexture(target, t);
}

/* ---- meshes ---- */
GLuint gfxMeshNew(void) {
    for (int i = 0; i < nmesh; i++) if (!meshes[i].used) { memset(&meshes[i], 0, sizeof(Mesh)); meshes[i].used = 1; return (GLuint)i + 1; }
    if (nmesh == capMesh) { capMesh = capMesh * 2 + 16; meshes = realloc(meshes, capMesh * sizeof(Mesh)); }
    memset(&meshes[nmesh], 0, sizeof(Mesh));
    meshes[nmesh].used = 1;
    return (GLuint)++nmesh;
}
void gfxMeshFree(GLuint id) {
    if (id == 0 || id > (GLuint)nmesh || !meshes[id - 1].used) return;
    Mesh *m = &meshes[id - 1];
    free(m->v); free(m->seg);
    if (m->vbo) glDeleteBuffers(1, &m->vbo);
    memset(m, 0, sizeof(*m));
}
void gfxMeshBegin(GLuint id) {
    if (id == 0 || id > (GLuint)nmesh) return;
    rec = &meshes[id - 1];
    rec->n = rec->ns = 0;
    recColorSet = recPendTex = recPendEm = 0;
    gfxMatrixMode(GL_MODELVIEW);
    gfxPushMatrix();                              /* local space: identity */
    gfxLoadIdentity();
}
void gfxMeshEnd(void) {
    if (!rec) return;
    if (recPendTex || recPendEm) {                /* state change with no geometry after it (e.g. emission back to none) */
        if (rec->ns == rec->cs) { rec->cs = rec->cs * 2 + 4; rec->seg = realloc(rec->seg, rec->cs * sizeof(Seg)); }
        Seg *s = &rec->seg[rec->ns++];
        memset(s, 0, sizeof(*s));
        s->tex = recPendTex ? (int)recTex : 0;
        s->hasEm = recPendEm;
        memcpy(s->em, recEm, 16);
        s->first = rec->n;
    }
    gfxPopMatrix();
    if (rec->n > 0) {
        if (!rec->vbo) glGenBuffers(1, &rec->vbo);
        glBindBuffer(GL_ARRAY_BUFFER, rec->vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)rec->n * sizeof(Vtx), rec->v, GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    rec->dirty = 0;
    rec = NULL;
}
void gfxMeshDraw(GLuint id) {
    if (id == 0 || id > (GLuint)nmesh || !meshes[id - 1].used) return;
    Mesh *m = &meshes[id - 1];
    if (rec) {                                    /* nested: copy, transformed by the local matrix */
        if (m == rec) return;
        for (int s = 0; s < m->ns; s++) {
            if (m->seg[s].tex) { recTex = (GLuint)m->seg[s].tex; recPendTex = 1; }
            if (m->seg[s].hasEm) { memcpy(recEm, m->seg[s].em, 16); recPendEm = 1; }
            if (m->seg[s].count > 0) recordTris(m->v + m->seg[s].first, m->seg[s].count);
        }
        if (!recColorSet) { /* nested vertices keep their own colors */ }
        return;
    }
    if (m->n == 0 && m->ns == 0) return;
    for (int s = 0; s < m->ns; s++) {
        const Seg *sg = &m->seg[s];
        if (sg->tex) glBindTexture(GL_TEXTURE_2D, (GLuint)sg->tex);
        if (sg->hasEm) { memcpy(G.memis, sg->em, 16); G.ver[G_MTL]++; }
        if (sg->count == 0) continue;
        drawStream(m->vbo, sg->first, sg->count, GL_TRIANGLES);
    }
}

/* ---- indexed arrays ---- */
static VList arr;
void gfxArrays(const float *pos, const float *nrm, const float *tc, int nv) {
    arr.n = 0;
    Vtx *o = grow(&arr, nv);
    for (int i = 0; i < nv; i++) {
        memcpy(o[i].p, pos + i * 3, 12);
        memcpy(o[i].n, nrm + i * 3, 12);
        o[i].c[0] = o[i].c[1] = o[i].c[2] = 0; o[i].c[3] = -1;
        o[i].t[0] = tc ? tc[i * 2] : 0; o[i].t[1] = tc ? tc[i * 2 + 1] : 0; o[i].t[2] = 0;
    }
    arr.n = nv;
    glBindBuffer(GL_ARRAY_BUFFER, vboImm);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nv * sizeof(Vtx), o, GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
void gfxDrawElements(const unsigned *idx, int n) {
    if (!vboIdx) glGenBuffers(1, &vboIdx);
    glBindBuffer(GL_ARRAY_BUFFER, vboImm);
    attribs();
    arraysOn();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vboIdx);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(unsigned), idx, GL_STREAM_DRAW);
    useProg();
    glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_INT, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    arraysOff();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(active ? activeId : 0);
}
void gfxArraysEnd(void) { arr.n = 0; }

/* ---- init ---- */
void gfxInit(void) {
    memset(&G, 0, sizeof(G));
    ident(G.mv[0]); ident(G.pr[0]); ident(G.tm[0]);
    G.color[0] = G.color[1] = G.color[2] = G.color[3] = 1;
    G.normal[2] = 1;
    for (int i = 0; i < 5; i++) {
        G.lpos[i][2] = 1;
        G.lamb[i][3] = 1; G.ldif[i][3] = 1;
        if (i == 0) G.ldif[0][0] = G.ldif[0][1] = G.ldif[0][2] = 1;
        G.latt[i][0] = 1;
    }
    G.lmamb[0] = G.lmamb[1] = G.lmamb[2] = 0.2f; G.lmamb[3] = 1;
    G.mamb[0] = G.mamb[1] = G.mamb[2] = 0.2f; G.mamb[3] = 1;
    G.mdif[0] = G.mdif[1] = G.mdif[2] = 0.8f; G.mdif[3] = 1;
    G.mspec[3] = 1; G.memis[3] = 1;
    G.fogc[3] = 1; G.fogStart = 0; G.fogEnd = 1;
    G.planeS[0] = 1; G.planeT[1] = 1;
    G.point = 1; G.line = 1; G.alphaRef = 0;
    for (int g = 0; g < NGROUP; g++) G.ver[g] = 1;
    glGenBuffers(1, &vboImm);
    GLuint u = gfxProgram("uber", UBER_VS, UBER_FS);
    if (!u) { fprintf(stderr, "gfx: base shader failed\n"); exit(1); }
    uber = progOf(u);
    glEnable(GL_PROGRAM_POINT_SIZE);
    GLuint vao;                                  /* core profile: attributes need a vertex array object */
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
}

/* ---- thin wrappers: the OpenGL backend forwards them ---- */
void gfxBlendFunc(GLenum s, GLenum d) { glBlendFunc(s, d); }
void gfxDepthMask(GLboolean on) { glDepthMask(on); }
void gfxViewport(GLint x, GLint y, GLsizei w, GLsizei h) { glViewport(x, y, w, h); }
void gfxGetViewport(GLint *vp) { glGetIntegerv(GL_VIEWPORT, vp); }
void gfxClear(GLbitfield m) { glClear(m); }
void gfxClearColor(float r, float g, float b, float a) { glClearColor(r, g, b, a); }
void gfxReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *px) { glReadPixels(x, y, w, h, f, t, px); }
void gfxPolygonOffset(float f, float u) { glPolygonOffset(f, u); }
void gfxActiveTexture(GLenum u) { glActiveTexture(u); }
void gfxGenTextures(GLsizei n, GLuint *ids) { glGenTextures(n, ids); }
void gfxTexParameteri(GLenum t, GLenum p, GLint v) { glTexParameteri(t, p, v); }
void gfxTexParameterf(GLenum t, GLenum p, float v) { glTexParameterf(t, p, v); }
void gfxTexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *px) { glTexImage2D(t, l, i, w, h, b, f, ty, px); }
void gfxCopyTexSubImage2D(GLenum t, GLint l, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h) { glCopyTexSubImage2D(t, l, xo, yo, x, y, w, h); }
void gfxGenerateMipmap(GLenum t) { glGenerateMipmap(t); }
void gfxPixelStorei(GLenum p, GLint v) { glPixelStorei(p, v); }
GLint gfxUniformLoc(GLuint p, const char *n) { return glGetUniformLocation(p, n); }
void gfxUniform1f(GLint l, float a) { glUniform1f(l, a); }
void gfxUniform1i(GLint l, int a) { glUniform1i(l, a); }
void gfxUniform2f(GLint l, float a, float b) { glUniform2f(l, a, b); }
void gfxUniform3f(GLint l, float a, float b, float c) { glUniform3f(l, a, b, c); }
void gfxUniform4f(GLint l, float a, float b, float c, float d) { glUniform4f(l, a, b, c, d); }
void gfxUniformMatrix4fv(GLint l, GLsizei n, GLboolean t, const float *m) { glUniformMatrix4fv(l, n, t, m); }
