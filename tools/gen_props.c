/* Generator of the world's static models: writes assets/models/props/<name>.obj
 * (+ props.mtl) for firs, dead trees, tombstones, boulders, lantern, stump,
 * log, mushrooms, bones, gate, menhir and the mound of the buried.
 *
 *   cc -O2 tools/gen_props.c -o build/gen_props -lm && ./build/gen_props
 *
 * The building code is the one that used to be in src/world.c and
 * src/render.c, unchanged: here the GL calls do not draw, they record the
 * triangles (with current matrix, color, normal, UV, texture and emission).
 * OBJ: "v x y z r g b" (per-vertex color), vt, vn; material = game
 * texture (map_Kd <name in assets/textures>), Ke = emission. Game
 * coordinates, no rotations. The game reads them with objList (src/objmesh.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>

/* ---- fake OpenGL: records ------------------------------------------ */
typedef unsigned GLuint;
typedef float GLfloat;
enum { GL_TRIANGLES = 4, GL_TRIANGLE_STRIP = 5, GL_TRIANGLE_FAN = 6, GL_QUADS = 7, GL_QUAD_STRIP = 8, GL_POLYGON = 9,
       GL_COMPILE = 0x1300, GL_TEXTURE_2D = 0x0DE1, GL_FRONT_AND_BACK = 0x0408, GL_EMISSION = 0x1600 };

typedef struct { float p[3], n[3], t[2], c[3]; int mat; } RV;
typedef struct { char tex[32]; float ke[3]; } Mat;
static Mat mats[64];
static int nmat;
static RV *tris[64];                 /* per list: 3 vertices per triangle */
static int ntri[64], cap[64], curList = -1, nlists;
static char texNames[16][32];
static int ntex;
static float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, stack[16][16];
static int sp;
static float cc[3] = {1, 1, 1}, cn[3] = {0, 1, 0}, ct[2], ce[3];
static int ctex = -1, mode;
static RV prim[512];
static int np;

static GLuint texGet(const char *name) {
    for (int i = 0; i < ntex; i++) if (!strcmp(texNames[i], name)) return i + 1;
    snprintf(texNames[ntex], 32, "%s", name);
    return ++ntex;
}
static void glBindTexture(int target, GLuint t) { (void)target; ctex = (int)t - 1; }
static void glEnable(int c) { (void)c; }
static void glMaterialfv(int f, int what, const GLfloat *v) { (void)f; if (what == GL_EMISSION) memcpy(ce, v, sizeof(ce)); }
static GLuint glGenLists(int n) { (void)n; return ++nlists; }
static void glNewList(GLuint l, int m) { (void)m; curList = (int)l; }
static void glEndList(void) { curList = -1; }
static void glColor3f(float r, float g, float b) { cc[0] = r; cc[1] = g; cc[2] = b; }
static void glNormal3f(float x, float y, float z) {
    cn[0] = M[0] * x + M[4] * y + M[8] * z; cn[1] = M[1] * x + M[5] * y + M[9] * z; cn[2] = M[2] * x + M[6] * y + M[10] * z;
}
static void glTexCoord2f(float u, float v) { ct[0] = u; ct[1] = v; }
static void mult(const float *b) {
    float r[16];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        r[j * 4 + i] = 0;
        for (int k = 0; k < 4; k++) r[j * 4 + i] += M[k * 4 + i] * b[j * 4 + k];
    }
    memcpy(M, r, sizeof(r));
}
static void glTranslatef(float x, float y, float z) { float t[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1}; mult(t); }
static void glPushMatrix(void) { memcpy(stack[sp++], M, sizeof(M)); }
static void glPopMatrix(void) { memcpy(M, stack[--sp], sizeof(M)); }
static int matOf(void) {
    const char *t = ctex >= 0 ? texNames[ctex] : "";
    for (int i = 0; i < nmat; i++) if (!strcmp(mats[i].tex, t) && !memcmp(mats[i].ke, ce, sizeof(ce))) return i;
    snprintf(mats[nmat].tex, 32, "%s", t); memcpy(mats[nmat].ke, ce, sizeof(ce));
    return nmat++;
}
static void glVertex3f(float x, float y, float z) {
    RV *v = &prim[np++];
    v->p[0] = M[0] * x + M[4] * y + M[8] * z + M[12];
    v->p[1] = M[1] * x + M[5] * y + M[9] * z + M[13];
    v->p[2] = M[2] * x + M[6] * y + M[10] * z + M[14];
    memcpy(v->n, cn, sizeof(cn)); memcpy(v->t, ct, sizeof(ct)); memcpy(v->c, cc, sizeof(cc));
    v->mat = matOf();
}
static void glBegin(int m) { mode = m; np = 0; }
static void tri(int a, int b, int c) {
    if (curList < 0) { fprintf(stderr, "geometry outside a list\n"); exit(1); }
    if (ntri[curList] == cap[curList]) { cap[curList] = cap[curList] ? cap[curList] * 2 : 256; tris[curList] = realloc(tris[curList], cap[curList] * 3 * sizeof(RV)); }
    RV *d = tris[curList] + ntri[curList]++ * 3;
    d[0] = prim[a]; d[1] = prim[b]; d[2] = prim[c];
}
static void glEnd(void) {                        /* same triangles, same winding, as OpenGL would give */
    switch (mode) {
    case GL_TRIANGLES: for (int i = 0; i + 2 < np; i += 3) tri(i, i + 1, i + 2); break;
    case GL_QUADS: for (int i = 0; i + 3 < np; i += 4) { tri(i, i + 1, i + 2); tri(i, i + 2, i + 3); } break;
    case GL_QUAD_STRIP: for (int i = 0; i + 3 < np; i += 2) { tri(i, i + 1, i + 3); tri(i, i + 3, i + 2); } break;
    case GL_TRIANGLE_STRIP: for (int i = 0; i + 2 < np; i++) if (i & 1) tri(i + 1, i, i + 2); else tri(i, i + 1, i + 2); break;
    default: for (int i = 1; i + 1 < np; i++) tri(0, i, i + 1); break;     /* fan, polygon */
    }
}

/* ---- building code (from src/world.c) ------------------------------ */
typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 vscl(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static V3 vcross(V3 a, V3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static float vlen(V3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
static V3 vnorm(V3 a) { float l = vlen(a); return l > 1e-6f ? vscl(a, 1 / l) : v3(0, 1, 0); }

static unsigned rs = 1;
static float rr(void) { rs = rs * 1664525u + 1013904223u; return (float)(rs >> 8) / 16777216.0f; }

/* truncated cone from p0 to p1 (texture: u around, v along) */
static void cyl(V3 p0, V3 p1, float r0, float r1, int sides) {
    V3 d = vnorm(vsub(p1, p0));
    V3 a = fabsf(d.y) < 0.9f ? v3(0, 1, 0) : v3(1, 0, 0);
    V3 u = vnorm(vcross(d, a)), w = vcross(d, u);
    float len = vlen(vsub(p1, p0));
    glBegin(GL_QUAD_STRIP);
    for (int k = 0; k <= sides; k++) {
        float an = k * 6.2831853f / sides;
        V3 n = vadd(vscl(u, cosf(an)), vscl(w, sinf(an)));
        glNormal3f(n.x, n.y, n.z);
        glTexCoord2f((float)k / sides, 0);
        glVertex3f(p0.x + n.x * r0, p0.y + n.y * r0, p0.z + n.z * r0);
        glTexCoord2f((float)k / sides, len * 0.5f);
        glVertex3f(p1.x + n.x * r1, p1.y + n.y * r1, p1.z + n.z * r1);
    }
    glEnd();
}

/* tapered box: base (bx,bz) at y0, top (tx,tz) at y1 */
static void taperBox(float y0, float y1, float bx, float bz, float tx, float tz) {
    float c[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    glBegin(GL_QUADS);
    for (int k = 0; k < 4; k++) {
        int l = (k + 1) & 3;
        float nx = (c[k][0] + c[l][0]) * 0.5f, nz = (c[k][1] + c[l][1]) * 0.5f;
        glNormal3f(nx, 0.25f, nz);
        float w = (k & 1) ? bz : bx;
        glTexCoord2f(0, 0);         glVertex3f(c[k][0] * bx, y0, c[k][1] * bz);
        glTexCoord2f(w * 2, 0);     glVertex3f(c[l][0] * bx, y0, c[l][1] * bz);
        glTexCoord2f(w * 2, y1 - y0); glVertex3f(c[l][0] * tx, y1, c[l][1] * tz);
        glTexCoord2f(0, y1 - y0);   glVertex3f(c[k][0] * tx, y1, c[k][1] * tz);
    }
    if (tx > 0) {
        glNormal3f(0, 1, 0);
        glTexCoord2f(0, 0); glVertex3f(-tx, y1, -tz);
        glTexCoord2f(0, 1); glVertex3f(-tx, y1, tz);
        glTexCoord2f(1, 1); glVertex3f(tx, y1, tz);
        glTexCoord2f(1, 0); glVertex3f(tx, y1, -tz);
    }
    glEnd();
}

static void boxAt(float cx, float cy, float cz, float hx, float hy, float hz) {
    glPushMatrix();
    glTranslatef(cx, cy - hy, cz);
    taperBox(0, hy * 2, hx, hz, hx, hz);
    glPopMatrix();
}
/* deformed sphere (boulders, skulls). squash = Y scale */
static void blob(float r, float squash, float rough, int lat, int lon) {
    float k[5][4];
    for (int i = 0; i < 5; i++) {
        V3 d = vnorm(v3(rr() - 0.5f, rr() - 0.5f, rr() - 0.5f));
        k[i][0] = d.x; k[i][1] = d.y; k[i][2] = d.z; k[i][3] = rr() * 6.28f;
    }
    for (int a = 0; a < lat; a++) {
        glBegin(GL_QUAD_STRIP);
        for (int b = 0; b <= lon; b++)
            for (int s = 1; s >= 0; s--) {
                float th = (a + s) * 3.14159265f / lat, ph = (b % lon) * 6.2831853f / lon;
                V3 d = v3(sinf(th) * cosf(ph), cosf(th), sinf(th) * sinf(ph));
                float n = 0;
                for (int i = 0; i < 5; i++)
                    n += sinf((d.x * k[i][0] + d.y * k[i][1] + d.z * k[i][2]) * (2.0f + i) + k[i][3]);
                float rad = r * (1 + rough * n * 0.2f);
                glNormal3f(d.x, d.y, d.z);
                glTexCoord2f((float)b / lon * 2, th);
                glVertex3f(d.x * rad, d.y * rad * squash, d.z * rad);
            }
        glEnd();
    }
}

static void branch(V3 p, V3 d, float len, float r, int depth) {
    int segs = depth >= 2 ? 3 : 2, sides = depth >= 2 ? 6 : 4;
    for (int s = 0; s < segs; s++) {
        V3 nd = vnorm(vadd(d, v3((rr() - 0.5f) * 0.55f,
                                 (rr() - 0.5f) * 0.2f - (depth < 2 ? 0.1f : 0),
                                 (rr() - 0.5f) * 0.55f)));
        V3 e = vadd(p, vscl(nd, len / segs));
        float ra = r * (1 - 0.3f * s / segs), rb = r * (1 - 0.3f * (s + 1) / segs);
        cyl(p, e, ra, rb, sides);
        p = e; d = nd;
    }
    if (depth == 0) return;
    int nc = 2 + (rr() < 0.45f);
    V3 a = fabsf(d.y) < 0.9f ? v3(0, 1, 0) : v3(1, 0, 0);
    V3 u = vnorm(vcross(d, a)), w = vcross(d, u);
    for (int c = 0; c < nc; c++) {
        float tilt = 0.45f + rr() * 0.5f, phi = c * 6.2831853f / nc + rr();
        V3 side = vadd(vscl(u, cosf(phi)), vscl(w, sinf(phi)));
        V3 nd = vnorm(vadd(vscl(d, cosf(tilt)), vscl(side, sinf(tilt))));
        nd.y += 0.12f;
        branch(p, vnorm(nd), len * (0.62f + rr() * 0.15f), r * 0.6f, depth - 1);
    }
}

static GLuint L_pine[3], L_dead[3], L_grave[3], L_rock[3], L_lantern, L_stump, L_log, L_mush, L_bones, L_gate, L_menhir, L_mound;
static GLuint whiteT;

static void buildModels(void) {
    whiteT = texGet("white");
    GLuint barkT = texGet("bark"), stoneT = texGet("stone"), rockT = texGet("rock");
    for (int v = 0; v < 3; v++) {
        /* black fir: trunk + whorls of drooping boughs with upturned tips */
        rs = 100 + v * 7;
        L_pine[v] = glGenLists(1);
        glNewList(L_pine[v], GL_COMPILE);
        glBindTexture(GL_TEXTURE_2D, barkT);
        glColor3f(0.50f, 0.46f, 0.42f);
        cyl(v3(0, -0.4f, 0), v3(0, 8.6f, 0), 0.34f, 0.05f, 7);
        glBindTexture(GL_TEXTURE_2D, whiteT);   /* = no texture, for the shader too */
        int layers = 11 + v;
        for (int k = 0; k < layers; k++) {
            float f = (float)k / layers, y = 1.5f + k * (6.8f / layers), R = 2.7f * (1 - 0.92f * f) + 0.2f;
            /* dark heart: the trunk does not show through the whole crown */
            glBegin(GL_TRIANGLES);
            for (int q = 0; q < 7; q++) {
                glColor3f(0.030f, 0.052f, 0.045f);
                glNormal3f(0, 1, 0);
                glVertex3f(0, y + 1.0f, 0);
                for (int e = 0; e < 2; e++) {
                    float an = (q + e) * 6.2831853f / 7 + k;
                    glNormal3f(cosf(an), 0.6f, sinf(an));
                    glVertex3f(cosf(an) * R * 0.42f, y - 0.05f, sinf(an) * R * 0.42f);
                }
            }
            glEnd();
            int nb = 9 - (int)(f * 4);
            float a0 = rr() * 6.2831853f;
            for (int b = 0; b < nb; b++) {
                float an = a0 + b * 6.2831853f / nb + (rr() - 0.5f) * 0.45f, ca = cosf(an), sa = sinf(an);
                float len = R * (0.75f + 0.45f * rr()), droop = len * (0.22f + 0.22f * rr()), g = 0.75f + 0.5f * rr();
                float y0 = y + 0.30f + (rr() - 0.5f) * 0.25f;
                /* spine at t: out along the bough, down, then up again at the tip */
#define SPY(t) (y0 - droop * (2.0f * (t) - 1.25f * (t) * (t)))
                glBegin(GL_TRIANGLES);
                for (int i = 0; i < 6; i++) {                       /* twigs, narrower towards the tip */
                    float t0 = i * 0.16f, t1 = t0 + 0.20f, tm = t0 + 0.25f;
                    float w = len * 0.28f * (1 - 0.65f * t0);
                    for (int side = -1; side <= 1; side += 2) {
                        float tx = ca * len * tm - sa * side * w, tz = sa * len * tm + ca * side * w;
                        glColor3f(0.050f * g, 0.090f * g, 0.078f * g);
                        glNormal3f(ca * 0.45f - sa * side * 0.35f, 0.85f, sa * 0.45f + ca * side * 0.35f);
                        glVertex3f(ca * len * t0, SPY(t0), sa * len * t0);
                        glVertex3f(ca * len * t1, SPY(t1), sa * len * t1);
                        glColor3f(0.105f * g, 0.180f * g, 0.135f * g);          /* young needles at the ends */
                        glVertex3f(tx, SPY(tm) - w * 0.45f, tz);
                    }
                }
                glColor3f(0.075f * g, 0.130f * g, 0.105f * g);
                glNormal3f(ca * 0.5f, 0.85f, sa * 0.5f);
                glVertex3f(ca * len * 0.80f - sa * len * 0.05f, SPY(0.80f), sa * len * 0.80f + ca * len * 0.05f);
                glVertex3f(ca * len * 0.80f + sa * len * 0.05f, SPY(0.80f), sa * len * 0.80f - ca * len * 0.05f);
                glColor3f(0.120f * g, 0.200f * g, 0.150f * g);
                glVertex3f(ca * len * 1.12f, SPY(1.12f), sa * len * 1.12f);
                glEnd();
#undef SPY
            }
        }
        /* spire */
        glBegin(GL_TRIANGLES);
        for (int q = 0; q < 6; q++) {
            glColor3f(0.075f, 0.130f, 0.105f);
            glNormal3f(0, 1, 0);
            glVertex3f(0, 9.3f, 0);
            for (int e = 0; e < 2; e++) {
                float an = (q + e) * 6.2831853f / 6;
                glNormal3f(cosf(an), 0.5f, sinf(an));
                glVertex3f(cosf(an) * 0.34f, 7.9f, sinf(an) * 0.34f);
            }
        }
        glEnd();
        glEndList();

        /* dead tree: recursive twisted branches + roots */
        rs = 300 + v * 13;
        L_dead[v] = glGenLists(1);
        glNewList(L_dead[v], GL_COMPILE);
        glBindTexture(GL_TEXTURE_2D, barkT);
        glColor3f(0.42f, 0.40f, 0.38f);
        branch(v3(0, -0.4f, 0), v3(0, 1, 0), 3.4f, 0.40f, 4);
        for (int k = 0; k < 4; k++) {
            float a = k * 1.5708f + rr();
            cyl(v3(0, 0.5f, 0), v3(cosf(a) * 1.3f, -0.3f, sinf(a) * 1.3f), 0.24f, 0.04f, 5);
        }
        glEndList();

        /* tombstones: 0 rounded stele, 1 cross, 2 obelisk */
        rs = 500 + v;
        L_grave[v] = glGenLists(1);
        glNewList(L_grave[v], GL_COMPILE);
        glBindTexture(GL_TEXTURE_2D, stoneT);
        glColor3f(0.62f, 0.62f, 0.60f);
        if (v == 0) {
            float pr[12][2]; int n = 0;
            pr[n][0] = -0.36f; pr[n][1] = -0.3f; n++;
            pr[n][0] = 0.36f; pr[n][1] = -0.3f; n++;
            for (int k = 0; k <= 8; k++) {
                float an = k * 3.14159265f / 8;
                pr[n][0] = cosf(an) * 0.36f; pr[n][1] = 0.8f + sinf(an) * 0.32f; n++;
            }
            for (int f = -1; f <= 1; f += 2) {          /* front/back */
                glBegin(GL_POLYGON);
                glNormal3f(0, 0, (float)f);
                for (int k = 0; k < n; k++) {
                    int kk = f > 0 ? k : n - 1 - k;
                    glTexCoord2f(pr[kk][0] + 0.5f, pr[kk][1]);
                    glVertex3f(pr[kk][0], pr[kk][1], f * 0.09f);
                }
                glEnd();
            }
            glBegin(GL_QUADS);                            /* edges */
            for (int k = 0; k < n; k++) {
                int l = (k + 1) % n;
                float ex = pr[l][0] - pr[k][0], ey = pr[l][1] - pr[k][1];
                V3 nn = vnorm(v3(ey, -ex, 0));
                glNormal3f(nn.x, nn.y, 0);
                glTexCoord2f(0, 0);   glVertex3f(pr[k][0], pr[k][1], -0.09f);
                glTexCoord2f(0, 0.2f); glVertex3f(pr[k][0], pr[k][1], 0.09f);
                glTexCoord2f(0.3f, 0.2f); glVertex3f(pr[l][0], pr[l][1], 0.09f);
                glTexCoord2f(0.3f, 0); glVertex3f(pr[l][0], pr[l][1], -0.09f);
            }
            glEnd();
        } else if (v == 1) {
            boxAt(0, 0.05f, 0, 0.26f, 0.12f, 0.16f);
            boxAt(0, 0.75f, 0, 0.08f, 0.70f, 0.07f);
            boxAt(0, 1.05f, 0, 0.34f, 0.07f, 0.07f);
        } else {
            taperBox(-0.3f, 0.1f, 0.30f, 0.30f, 0.28f, 0.28f);
            taperBox(0.1f, 1.45f, 0.20f, 0.20f, 0.13f, 0.13f);
            taperBox(1.45f, 1.75f, 0.13f, 0.13f, 0, 0);
        }
        glEndList();

        rs = 700 + v * 3;
        L_rock[v] = glGenLists(1);
        glNewList(L_rock[v], GL_COMPILE);
        glBindTexture(GL_TEXTURE_2D, rockT);
        glColor3f(0.60f, 0.62f, 0.60f);
        glTranslatef(0, -0.25f, 0);
        blob(1.0f, 0.7f, 1.0f, 7, 12);
        glTranslatef(0, 0.25f, 0);
        glEndList();
    }

    /* lantern on a wooden post, iron cage */
    L_lantern = glGenLists(1);
    glNewList(L_lantern, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, barkT);
    glColor3f(0.40f, 0.32f, 0.26f);
    taperBox(-0.3f, 2.0f, 0.08f, 0.08f, 0.06f, 0.06f);
    glBindTexture(GL_TEXTURE_2D, whiteT);   /* = no texture, for the shader too */
    glColor3f(0.12f, 0.12f, 0.13f);
    taperBox(2.0f, 2.05f, 0.17f, 0.17f, 0.17f, 0.17f);
    for (int k = 0; k < 4; k++) {
        float cx = (k & 1) ? 0.14f : -0.14f, cz = (k & 2) ? 0.14f : -0.14f;
        boxAt(cx, 2.25f, cz, 0.015f, 0.2f, 0.015f);
    }
    glPushMatrix(); glTranslatef(0, 2.45f, 0);
    taperBox(0, 0.25f, 0.22f, 0.22f, 0, 0);
    glPopMatrix();
    glEnable(GL_TEXTURE_2D);
    glEndList();

    L_stump = glGenLists(1);
    glNewList(L_stump, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, barkT);
    glColor3f(0.45f, 0.40f, 0.36f);
    rs = 900;
    cyl(v3(0, -0.3f, 0), v3(0, 0.55f, 0), 0.44f, 0.36f, 9);
    for (int k = 0; k < 3; k++) {
        float a = k * 2.1f + rr();
        cyl(v3(0, 0.25f, 0), v3(cosf(a) * 0.8f, -0.2f, sinf(a) * 0.8f), 0.16f, 0.03f, 5);
    }
    glBindTexture(GL_TEXTURE_2D, whiteT);   /* = no texture, for the shader too */
    glColor3f(0.36f, 0.30f, 0.22f);
    glBegin(GL_TRIANGLE_FAN);
    glNormal3f(0, 1, 0);
    glVertex3f(0, 0.56f, 0);
    for (int k = 0; k <= 9; k++) glVertex3f(cosf(k * 0.698f) * 0.36f, 0.55f, sinf(k * 0.698f) * 0.36f);
    glEnd();
    glEnable(GL_TEXTURE_2D);
    glEndList();

    L_log = glGenLists(1);
    glNewList(L_log, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, barkT);
    glColor3f(0.40f, 0.38f, 0.34f);
    cyl(v3(-0.1f, 0.3f, -1.7f), v3(0.1f, 0.28f, 1.7f), 0.38f, 0.30f, 9);
    cyl(v3(0, 0.4f, 0.5f), v3(0.7f, 0.9f, 0.8f), 0.10f, 0.02f, 5);
    glEndList();

    /* glowing mushrooms (emissive caps) */
    rs = 1000;
    L_mush = glGenLists(1);
    glNewList(L_mush, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, whiteT);   /* = no texture, for the shader too */
    for (int k = 0; k < 5; k++) {
        float x = (rr() - 0.5f) * 0.7f, z = (rr() - 0.5f) * 0.7f, h = 0.08f + rr() * 0.18f;
        glColor3f(0.65f, 0.65f, 0.58f);
        cyl(v3(x, -0.05f, z), v3(x, h, z), 0.025f, 0.02f, 5);
        float gg = 0.85f + rr() * 0.15f;                 /* glowing cap: emission */
        GLfloat em[4] = {0.25f, gg, 0.75f, 1};
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, em);
        glColor3f(0.0f, 0.0f, 0.0f);
        glBegin(GL_TRIANGLE_FAN);
        glVertex3f(x, h + 0.05f, z);
        for (int s = 0; s <= 8; s++)
            glVertex3f(x + cosf(s * 0.785f) * 0.08f, h - 0.01f, z + sinf(s * 0.785f) * 0.08f);
        glEnd();
        static const GLfloat noem[4] = {0, 0, 0, 1};
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noem);
    }
    glEnable(GL_TEXTURE_2D);
    glEndList();

    /* skull and bones */
    rs = 1100;
    L_bones = glGenLists(1);
    glNewList(L_bones, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, whiteT);   /* = no texture, for the shader too */
    glColor3f(0.80f, 0.77f, 0.66f);
    glPushMatrix(); glTranslatef(0, 0.1f, 0);
    blob(0.13f, 0.9f, 0.3f, 5, 8);
    glPopMatrix();
    glColor3f(0.08f, 0.07f, 0.06f);
    boxAt(-0.045f, 0.13f, 0.11f, 0.03f, 0.03f, 0.02f);
    boxAt(0.045f, 0.13f, 0.11f, 0.03f, 0.03f, 0.02f);
    glColor3f(0.76f, 0.73f, 0.62f);
    cyl(v3(0.2f, 0.03f, -0.1f), v3(0.6f, 0.03f, 0.15f), 0.03f, 0.03f, 5);
    cyl(v3(-0.25f, 0.03f, 0.2f), v3(-0.5f, 0.03f, -0.2f), 0.025f, 0.025f, 5);
    glEnable(GL_TEXTURE_2D);
    glEndList();


    /* ruin gate (from drawGates): spiked bars and two crossbars */
    L_gate = glGenLists(1);
    glNewList(L_gate, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, whiteT);
    glColor3f(0.16f, 0.16f, 0.18f);
        for (int b = -4; b <= 4; b++) {                 /* spiked bars */
            boxAt(b * 0.45f, 1.5f, 0, 0.03f, 1.5f, 0.03f);
            glPushMatrix(); glTranslatef(b * 0.45f, 3.0f, 0);
            taperBox(0, 0.25f, 0.06f, 0.06f, 0, 0);
            glPopMatrix();
        }
        boxAt(0, 0.4f, 0, 2.0f, 0.04f, 0.04f);
        boxAt(0, 2.6f, 0, 2.0f, 0.04f, 0.04f);
    glEndList();

    /* menhir around the portal (from buildDecor): 2.4 m tall above ground, the game stretches it */
    L_menhir = glGenLists(1);
    glNewList(L_menhir, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, texGet("stone"));
    glColor3f(0.5f, 0.52f, 0.5f);
    taperBox(-0.4f, 2.4f, 0.35f, 0.22f, 0.18f, 0.12f);
    glEndList();

    /* mound of earth over a buried monster (from drawMound, render.c): no
     * texture; the game turns it and swells it when something moves below */
    L_mound = glGenLists(1);
    glNewList(L_mound, GL_COMPILE);
    ctex = -1;
    glColor3f(0.20f, 0.16f, 0.12f);
    glBegin(GL_TRIANGLE_FAN);
    glNormal3f(0, 1, 0);
    glVertex3f(0, 0.32f, 0);
    for (int k = 0; k <= 12; k++) {
        float a = k * 0.5236f, r = 0.9f + 0.15f * sinf(k * 2.7f);
        glNormal3f(cosf(a), 0.6f, sinf(a));
        glVertex3f(cosf(a) * r, -0.05f, sinf(a) * r * 1.4f);
    }
    glEnd();
    glEndList();
}

/* ---- writing ------------------------------------------------------- */
static void writeObj(GLuint l, const char *name) {
    char path[128];
    snprintf(path, sizeof(path), "assets/models/props/%s.obj", name);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "# %s - generated by tools/gen_props.c (game coordinates, per-vertex color)\nmtllib props.mtl\no %s\n", name, name);
    RV *t = tris[l];
    int n = ntri[l] * 3;
    for (int i = 0; i < n; i++) fprintf(f, "v %.5f %.5f %.5f %.4f %.4f %.4f\n", t[i].p[0], t[i].p[1], t[i].p[2], t[i].c[0], t[i].c[1], t[i].c[2]);
    for (int i = 0; i < n; i++) fprintf(f, "vt %.5f %.5f\n", t[i].t[0], t[i].t[1]);
    for (int i = 0; i < n; i++) fprintf(f, "vn %.5f %.5f %.5f\n", t[i].n[0], t[i].n[1], t[i].n[2]);
    int cur = -2;
    for (int i = 0; i < n; i += 3) {
        if (t[i].mat != cur) { cur = t[i].mat; if (mats[cur].tex[0]) fprintf(f, "usemtl m%d\n", cur); else fprintf(f, "usemtl none\n"); }
        fprintf(f, "f %d/%d/%d %d/%d/%d %d/%d/%d\n", i + 1, i + 1, i + 1, i + 2, i + 2, i + 2, i + 3, i + 3, i + 3);
    }
    fclose(f);
    printf("%s: %d triangles\n", path, ntri[l]);
}

int main(void) {
    mkdir("assets/models/props", 0755);
    buildModels();
    static const char *nm[] = {"pine", "dead", "grave", "rock"};
    GLuint *L[] = {L_pine, L_dead, L_grave, L_rock};
    char name[32];
    for (int k = 0; k < 4; k++)
        for (int v = 0; v < 3; v++) { snprintf(name, sizeof(name), "%s%d", nm[k], v); writeObj(L[k][v], name); }
    writeObj(L_lantern, "lantern"); writeObj(L_stump, "stump"); writeObj(L_log, "log");
    writeObj(L_mush, "mushrooms"); writeObj(L_bones, "bones"); writeObj(L_gate, "gate");
    writeObj(L_menhir, "menhir"); writeObj(L_mound, "mound");
    FILE *f = fopen("assets/models/props/props.mtl", "w");
    if (!f) { perror("props.mtl"); return 1; }
    fprintf(f, "# prop materials (tools/gen_props.c): map_Kd = texture in assets/textures, Ke = emission\nnewmtl none\n");
    for (int i = 0; i < nmat; i++)
        if (mats[i].tex[0]) fprintf(f, "newmtl m%d\nmap_Kd %s\nKe %.4f %.4f %.4f\n", i, mats[i].tex, mats[i].ke[0], mats[i].ke[1], mats[i].ke[2]);
    fclose(f);
    return 0;
}
