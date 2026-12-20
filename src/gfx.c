/* GFX — see include/gfx.h.
 *
 * State (matrices, current vertex attributes, lights, fog, material, flags)
 * lives here as plain data. Geometry is collected into vertex arrays and
 * drawn with shaders; the fixed-function lighting/fog/texturing model is
 * reproduced by the "uber" program below, and the same uniforms feed the
 * game's own programs (world, water, sky). Everything that issues GL
 * draw commands is in this file. */
#include "gfx_int.h"

#define MAXSTK 32
static const GfxBE *be;
static RState RS;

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
static int *rsFlag(GLenum c) {
    switch (c) {
    case GL_DEPTH_TEST: return &RS.depth;
    case GL_CULL_FACE: return &RS.cull;
    case GL_BLEND: return &RS.blend;
    case GL_POLYGON_OFFSET_FILL: return &RS.polyOff;
    default: return NULL;
    }
}
void gfxEnable(GLenum cap) {
    int g, *f = flagOf(cap, &g), *r;
    if (f) { *f = 1; G.ver[g]++; } else if ((r = rsFlag(cap))) *r = 1;
}
void gfxDisable(GLenum cap) {
    int g, *f = flagOf(cap, &g), *r;
    if (f) { *f = 0; G.ver[g]++; } else if ((r = rsFlag(cap))) *r = 0;
}
int gfxIsEnabled(GLenum cap) {
    int g, *f = flagOf(cap, &g), *r;
    return f ? *f : (r = rsFlag(cap)) ? *r : 0;
}
void gfxShadeModel(GLenum m) { G.flat = m == GL_FLAT; }

/* meshes being recorded: state changes inside them are kept with the geometry */
typedef struct { int tex; int hasEm; float em[4]; int first, count; } Seg;
typedef struct { Vtx *v; int n, cap; Seg *seg; int ns, cs; GLuint h; int used, dirty; } Mesh;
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
    default: memset(o, 0, 16);
    }
}

/* what glPushAttrib/PopAttrib saved: the shim flags plus the switches the game toggles around its passes */
typedef struct {
    int lighting, fog, tex, alphaTest, texgen, colorMat, twoSide, flat, lon[5];
    float color[4], alphaRef;
    RState rs;
} Saved;
static Saved saved[4];
static int nsaved;
void gfxSaveState(void) {
    if (nsaved >= 4) return;
    Saved *s = &saved[nsaved++];
    s->lighting = G.lighting; s->fog = G.fog; s->tex = G.tex; s->alphaTest = G.alphaTest; s->texgen = G.texgen;
    s->colorMat = G.colorMat; s->twoSide = G.twoSide; s->flat = G.flat; memcpy(s->lon, G.lon, sizeof(G.lon));
    memcpy(s->color, G.color, 16); s->alphaRef = G.alphaRef;
    s->rs = RS;
}
void gfxRestoreState(void) {
    if (nsaved <= 0) return;
    Saved *s = &saved[--nsaved];
    G.lighting = s->lighting; G.fog = s->fog; G.tex = s->tex; G.alphaTest = s->alphaTest; G.texgen = s->texgen;
    G.colorMat = s->colorMat; G.twoSide = s->twoSide; G.flat = s->flat; memcpy(G.lon, s->lon, sizeof(G.lon));
    memcpy(G.color, s->color, 16); G.alphaRef = s->alphaRef;
    for (int g = 0; g < NGROUP; g++) G.ver[g]++;
    RS = s->rs;
}

/* ---- shaders ---- */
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
    "  gl_Position = MVP(e); gl_PointSize = u_f1.w; vFz = abs(e.z);\n"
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
typedef struct Prog { GLuint id; GLint loc[NU]; unsigned seen[NGROUP]; struct Prog *mv; GLint locPD, *map; } Prog;   /* mv: the twin that draws two views */
static Prog progs[32];
static int nprogs;
static Prog *uber, *active;
static GLuint activeId;

int gfxMvWanted;                             /* set before the programs are made: build the two-view twins */
static int mvMode, nNormal, nTwin;
#define MAPN 4096                           /* the highest uniform location the translation covers */
static float mvTan[2][4], mvD1[16];          /* per view: tangents l, r, b, t; the second eye's shift from the first */

GLuint gfxProgram(const char *name, const char *vs, const char *fs) {
    if (nprogs + 1 >= 32) return 0;
    GLuint p = be->program(name, vs, fs);
    if (!p) return 0;
    Prog *pr = &progs[nprogs++];
    memset(pr, 0, sizeof(*pr));
    pr->id = p;
    for (int i = 0; i < NU; i++) pr->loc[i] = be->uloc(p, UNAME[i]);
    pr->locPD = -1;
    nNormal++;
    if (be->programMV && gfxMvWanted) {
        GLint *map = malloc(sizeof(GLint) * MAPN);
        GLuint q = map ? be->programMV(p, name, vs, fs, map, MAPN) : 0;
        if (!q) free(map);
        if (q) {
            Prog *m = &progs[nprogs++];
            memset(m, 0, sizeof(*m));
            m->id = q;
            for (int i = 0; i < NU; i++) m->loc[i] = be->uloc(q, UNAME[i]);
            m->locPD = be->uloc(q, "u_pd");
            m->map = map;
            pr->mv = m;
            nTwin++;
        }
    }
    return p;
}

/* every program has its two-view twin (the game's shaders and the base one) */
int gfxMultiviewOk(void) { return nNormal > 0 && nNormal == nTwin; }
/* a pass that must be drawn for one view (the water's reflection, into its own texture): hold = 1 pauses multiview, 0 resumes it */
void gfxMultiviewHold(int hold) {
    static int saved;
    if (hold) { saved = mvMode; mvMode = 0; } else mvMode = saved;
    G.ver[G_MAT]++;
    Prog *t = active ? active : uber;
    be->use((mvMode && t->mv ? t->mv : t)->id);
}
/* on: until switched off, the programs draw two views from the same vertices. tan[v] = l, r, b, t tangents of view v;
 * d1 = view 1's eye space from view 0's (view 0 is the one the matrices are made for) */
void gfxMultiview(int on, const float tan[2][4], const float *d1) {
    mvMode = on && uber && uber->mv;
    if (mvMode) { memcpy(mvTan, tan, sizeof(mvTan)); memcpy(mvD1, d1, 64); }
    G.ver[G_MAT]++;
    Prog *t = active ? active : uber;
    be->use((mvMode && t->mv ? t->mv : t)->id);
}
static Prog *progOf(GLuint id) { for (int i = 0; i < nprogs; i++) if (progs[i].id == id) return &progs[i]; return NULL; }

void gfxUseProgram(GLuint p) {
    activeId = p;
    active = p ? progOf(p) : NULL;
    Prog *t = active ? active : uber;
    be->use((mvMode && t->mv ? t->mv : t)->id);       /* the game sets its own uniforms right after */
}
GLint gfxUniformLoc(GLuint p, const char *n) { return be->uloc(p, n); }
/* the game's locations are the normal program's: when the two-view twin is the one in use they are translated */
static GLint xl(GLint l) {
    if (!mvMode || l < 0 || l >= MAPN) return l;
    Prog *t = active ? active : uber;
    return t->mv && t->mv->map ? t->mv->map[l] : l;
}
#define UX(l, kind, n, v) do { GLint x_ = xl(l); if (x_ >= 0) be->uni(x_, kind, n, v); } while (0)
void gfxUniform1f(GLint l, float a) { UX(l, UK_F1, 1, &a); }
void gfxUniform1i(GLint l, int a) { UX(l, UK_I1, 1, (const float *)&a); }
void gfxUniform2f(GLint l, float a, float b) { float v[2] = {a, b}; UX(l, UK_F2, 1, v); }
void gfxUniform3f(GLint l, float a, float b, float c) { float v[3] = {a, b, c}; UX(l, UK_F3, 1, v); }
void gfxUniform4f(GLint l, float a, float b, float c, float d) { float v[4] = {a, b, c, d}; UX(l, UK_F4, 1, v); }
void gfxUniformMatrix4fv(GLint l, GLsizei n, GLboolean t, const float *m) { (void)t; UX(l, UK_M4, n, m); }

/* send the groups of state that changed since this program last drew */
#define U(loc, kind, n, p) do { if ((loc) >= 0) be->uni(loc, kind, n, p); } while (0)
/* u_pd[v] for the two-view programs: the projection of view v (from the tangents set in gfxMultiview, the near and far of the
 * current projection) times the shift of the eye. A projection that is not a perspective one (the 2D parts) is the same for both. */
static void uploadPD(GLint loc) {
    const float *P = G.pr[G.dpr];
    float pd[32];
    if (P[11] == -1.0f && P[15] == 0.0f) {
        for (int v = 0; v < 2; v++) {
            float l = mvTan[v][0], r = mvTan[v][1], b = mvTan[v][2], t = mvTan[v][3], m[16] = {0};
            m[0] = 2 / (r - l); m[5] = 2 / (t - b); m[8] = (r + l) / (r - l); m[9] = (t + b) / (t - b);
            m[10] = P[10]; m[11] = -1; m[14] = P[14];
            if (v) mul(pd + 16, m, mvD1); else memcpy(pd, m, 64);
        }
    } else { memcpy(pd, P, 64); memcpy(pd + 16, P, 64); }
    be->uni(loc, UK_M4, 2, pd);
}
static void syncUniforms(Prog *pr) {
    const GLint *L = pr->loc;
    unsigned *s = pr->seen;
    if (s[G_MAT] != G.ver[G_MAT] + 1) {
        float nm[9];
        normalMatrix(G.mv[G.dmv], nm);
        U(L[U_MV], UK_M4, 1, G.mv[G.dmv]);
        if (be->clip01 && L[U_PROJ] >= 0) {          /* GL clip depth -w..w to 0..w: z' = (z + w) / 2 */
            static const float R[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.5f, 0, 0, 0, 0.5f, 1};
            float pz[16];
            mul(pz, R, G.pr[G.dpr]);
            be->uni(L[U_PROJ], UK_M4, 1, pz);
        } else U(L[U_PROJ], UK_M4, 1, G.pr[G.dpr]);
        if (pr->locPD >= 0) uploadPD(pr->locPD);
        U(L[U_TM], UK_M4, 1, G.tm[G.dtm]);
        U(L[U_NRM], UK_M3, 1, nm);
        s[G_MAT] = G.ver[G_MAT] + 1;
    }
    if (s[G_LIGHT] != G.ver[G_LIGHT] + 1) {
        float on[5];
        for (int i = 0; i < 5; i++) on[i] = (float)G.lon[i];
        U(L[U_LPOS], UK_F4, 5, &G.lpos[0][0]);
        U(L[U_LDIF], UK_F4, 5, &G.ldif[0][0]);
        U(L[U_LAMB], UK_F4, 5, &G.lamb[0][0]);
        U(L[U_LATT], UK_F3, 5, &G.latt[0][0]);
        U(L[U_LON], UK_F1, 5, on);
        s[G_LIGHT] = G.ver[G_LIGHT] + 1;
    }
    if (s[G_MTL] != G.ver[G_MTL] + 1) {
        U(L[U_LMAMB], UK_F4, 1, G.lmamb);
        U(L[U_MAMB], UK_F4, 1, G.mamb);
        U(L[U_MDIF], UK_F4, 1, G.mdif);
        U(L[U_MSPEC], UK_F4, 1, G.mspec);
        U(L[U_MEMIS], UK_F4, 1, G.memis);
        U(L[U_SHIN], UK_F1, 1, &G.shin);
        s[G_MTL] = G.ver[G_MTL] + 1;
    }
    if (s[G_FOG] != G.ver[G_FOG] + 1) {
        float d = G.fogEnd - G.fogStart, f[4] = {G.fogEnd, d != 0 ? 1 / d : 1, 0, 0};
        U(L[U_FOGC], UK_F4, 1, G.fogc);
        U(L[U_FOG], UK_F4, 1, f);
        s[G_FOG] = G.ver[G_FOG] + 1;
    }
    if (s[G_FLAG] != G.ver[G_FLAG] + 1) {
        float f0[4] = {(float)G.lighting, (float)G.fog, (float)G.tex, (float)G.colorMat};
        float f1[4] = {(float)G.texgen, (float)G.twoSide, G.alphaTest ? G.alphaRef : -1.0f, G.point};
        U(L[U_F0], UK_F4, 1, f0);
        U(L[U_F1], UK_F4, 1, f1);
        s[G_FLAG] = G.ver[G_FLAG] + 1;
    }
    if (s[G_TGEN] != G.ver[G_TGEN] + 1) {
        U(L[U_PLANES], UK_F4, 1, G.planeS);
        U(L[U_PLANET], UK_F4, 1, G.planeT);
        s[G_TGEN] = G.ver[G_TGEN] + 1;
    }
    U(L[U_COLOR], UK_F4, 1, G.color);
    if (L[U_TEX] >= 0 && (pr == uber || pr == uber->mv)) { int zero = 0; be->uni(L[U_TEX], UK_I1, 1, (const float *)&zero); }
}

/* select the program that draws now and bring its uniforms up to date */
static void useProg(void) {
    Prog *pr = active ? active : uber;
    if (mvMode && pr->mv) pr = pr->mv;
    be->use(pr->id);
    syncUniforms(pr);
}
static void streamDraw(const Vtx *v, int n, GLenum mode) { useProg(); be->stream(v, n, mode, &RS); }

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
    gfxGetViewport(vp);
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

static GLuint curTex[8];
static int activeUnit;
void gfxBindTexture(GLenum target, GLuint t) {
    (void)target;
    if (rec) { recTex = t; recPendTex = 1; return; }
    curTex[activeUnit] = t;
    be->texBind(t);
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
    if (m->h) be->meshFree(m->h);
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
        if (rec->h) be->meshFree(rec->h);
        rec->h = be->meshBuild(rec->v, rec->n);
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
        if (sg->tex) { curTex[activeUnit] = (GLuint)sg->tex; be->texBind((GLuint)sg->tex); }
        if (sg->hasEm) { memcpy(G.memis, sg->em, 16); G.ver[G_MTL]++; }
        if (sg->count == 0) continue;
        useProg();
        be->meshDraw(m->h, sg->first, sg->count, &RS);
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
    be->arrays(o, nv);
}
void gfxDrawElements(const unsigned *idx, int n) { useProg(); be->elements(idx, n, &RS); }
void gfxArraysEnd(void) { arr.n = 0; }

/* ---- init ---- */
static const GfxBE *chosen = &gfxGL;
void gfxChoose(const GfxBE *b) { chosen = b; }
const GfxBE *gfxByName(const char *n) { return !n ? NULL : !strcmp(n, "opengl") ? &gfxGL : !strcmp(n, "gpu") ? &gfxGPU : NULL; }
void gfxVsync(int on) { chosen->vsync(on); }
int gfxSelect(const char *name) { const GfxBE *b = gfxByName(name); if (b) chosen = b; return b != NULL; }
SDL_WindowFlags gfxWindowFlags(void) { return chosen->windowFlags; }
void gfxPreWindow(int samples) { chosen->preWindow(samples); }
const GfxBE *gfxBackend(void) { return chosen; }
int gfxAttach(SDL_Window *win) {
    be = chosen;
    if (!be->init(win)) { fprintf(stderr, "gfx: %s backend failed\n", be->name); return 0; }
    SDL_GetWindowSizeInPixels(win, &RS.vp[2], &RS.vp[3]);
    gfxInit();
    return 1;
}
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
    RS.depthMask = GL_TRUE; RS.bsrc = GL_ONE; RS.bdst = GL_ZERO;
    GLuint u = gfxProgram("uber", UBER_VS, UBER_FS);
    if (!u) { fprintf(stderr, "gfx: base shader failed\n"); exit(1); }
    uber = progOf(u);
    gfxUseProgram(0);
}

/* ---- state, textures, framebuffer ---- */
void gfxBlendFunc(GLenum s, GLenum d) { RS.bsrc = s; RS.bdst = d; }
void gfxDepthMask(GLboolean on) { RS.depthMask = on; }
void gfxViewport(GLint x, GLint y, GLsizei w, GLsizei h) { RS.vp[0] = x; RS.vp[1] = y; RS.vp[2] = w; RS.vp[3] = h; }
void gfxGetViewport(GLint *vp) { memcpy(vp, RS.vp, sizeof(RS.vp)); }
void gfxPolygonOffset(float f, float u) { RS.polyF = f; RS.polyU = u; }
static float clearRGBA[4];
void gfxClearColor(float r, float g, float b, float a) { clearRGBA[0] = r; clearRGBA[1] = g; clearRGBA[2] = b; clearRGBA[3] = a; }
void gfxClear(GLbitfield m) { be->clear(m, clearRGBA, &RS); }
void gfxReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *px) { (void)x; (void)y; (void)h; (void)f; (void)t; be->readPixels(w, (int)h, px); }
void gfxActiveTexture(GLenum u) { activeUnit = (int)(u - GL_TEXTURE0) & 7; be->activeTex(activeUnit); }
void gfxGenTextures(GLsizei n, GLuint *ids) { for (int i = 0; i < n; i++) ids[i] = be->texNew(); }
void gfxTexParameteri(GLenum t, GLenum p, GLint v) { (void)t; be->texParam(curTex[activeUnit], p, (float)v); }
void gfxTexParameterf(GLenum t, GLenum p, float v) { (void)t; be->texParam(curTex[activeUnit], p, v); }
void gfxTexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *px) {
    (void)t; (void)b;
    be->texImage(curTex[activeUnit], l, w, h, (GLenum)i, f, ty, px);
}
void gfxCopyTexSubImage2D(GLenum t, GLint l, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h) { (void)t; (void)l; be->texCopy(curTex[activeUnit], xo, yo, x, y, w, h); }
void gfxGenerateMipmap(GLenum t) { (void)t; be->texMip(curTex[activeUnit]); }
void gfxPixelStorei(GLenum p, GLint v) { be->pixelStore(p, v); }
/* The driver builds its pipeline objects the first time a draw uses a program + blend + depth + primitive
 * combination: mid-game that is a visible freeze. Draw every combination the game uses once, on one pixel. */
void gfxWarmup(void) {
    static const GLenum BL[][2] = {{GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA}, {GL_SRC_ALPHA, GL_ONE}, {GL_ONE, GL_ONE},
        {GL_ONE, GL_ONE_MINUS_SRC_ALPHA}, {GL_DST_COLOR, GL_ONE}, {GL_DST_COLOR, GL_ZERO}, {GL_ZERO, GL_ONE_MINUS_SRC_ALPHA},
        {GL_ZERO, GL_SRC_COLOR}};
    GLint vp[4];
    gfxGetViewport(vp);
    gfxSaveState();
    gfxViewport(0, 0, 1, 1);
    gfxDisable(GL_CULL_FACE);
    static const unsigned char WHITE[4] = {255, 255, 255, 255};     /* the driver complains about an empty sampler */
    GLuint tex;
    gfxGenTextures(1, &tex);
    gfxBindTexture(GL_TEXTURE_2D, tex);
    gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gfxTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, WHITE);
    for (int pi = -1; pi < nprogs; pi++) {
        gfxUseProgram(pi < 0 ? 0 : progs[pi].id);
        for (int b = -1; b < (int)(sizeof(BL) / sizeof(BL[0])); b++)
            for (int d = 0; d < 3; d++)                   /* no depth test, test + write, test only */
                for (int pt = 0; pt < 2; pt++) {
                    if (b < 0) gfxDisable(GL_BLEND); else { gfxEnable(GL_BLEND); gfxBlendFunc(BL[b][0], BL[b][1]); }
                    if (d) gfxEnable(GL_DEPTH_TEST); else gfxDisable(GL_DEPTH_TEST);
                    gfxDepthMask(d != 2);
                    gfxBegin(pt ? GL_POINTS : GL_TRIANGLES);
                    for (int v = 0; v < (pt ? 1 : 3); v++) gfxVertex3f(0, 0, 0);
                    gfxEnd();
                }
    }
    gfxUseProgram(0);
    gfxBindTexture(GL_TEXTURE_2D, 0);
    gfxRestoreState();
    gfxViewport(vp[0], vp[1], vp[2], vp[3]);
}

/* A buffer or texture is only really copied to the GPU the first time something draws with it: draw each one once, on a pixel. */
static void warmBegin(GLint *vp) {
    gfxGetViewport(vp);
    gfxSaveState();
    gfxViewport(0, 0, 1, 1);
    gfxDisable(GL_CULL_FACE); gfxDisable(GL_BLEND); gfxDisable(GL_DEPTH_TEST);
    gfxUseProgram(0);
}
static void warmEnd(const GLint *vp) {
    gfxBindTexture(GL_TEXTURE_2D, 0);
    gfxRestoreState();
    gfxViewport(vp[0], vp[1], vp[2], vp[3]);
}
void gfxWarmTexture(GLuint t) {
    GLint vp[4];
    warmBegin(vp);
    gfxEnable(GL_TEXTURE_2D);
    gfxBindTexture(GL_TEXTURE_2D, t);
    gfxBegin(GL_TRIANGLES);
    for (int v = 0; v < 3; v++) { gfxTexCoord2f(0.5f, 0.5f); gfxVertex3f(0, 0, 0); }
    gfxEnd();
    warmEnd(vp);
}
void gfxWarmMeshes(void) {
    GLint vp[4];
    warmBegin(vp);
    for (int i = 0; i < nmesh; i++) gfxMeshDraw((GLuint)i + 1);
    warmEnd(vp);
}

void gfxPresent(void) { be->present(); }
void gfxFrameBegin(void) { be->frameBegin(); }
