/* WORLD — the forest.
 *
 * Hilly terrain (1m heightfield) instead of a grid floor:
 * '#' cells become wooded hills, smoothed with blur + noise,
 * so the edges are no longer square. On top: black firs and dead trees
 * generated procedurally, tombstones, boulders, stumps, logs, stone
 * ruins, gates, lanterns (flickering point lights), grass, glowing
 * mushrooms, bones. Night sky with moon, stars, drifting clouds
 * and lightning. Particles: low fog, fireflies, leaves,
 * ichor, souls, earth, sparks. Weather (weather.c): rain, snow,
 * wind bending the trees, wet or snowy ground, bolts.
 *
 * Everything static is compiled into display lists: terrain and
 * decorations once per level, models only once. */
#include "forest.h"

_Static_assert((int)T == 4, "the heightfield assumes 4m cells (4 samples)");

float camY = 2.0f;
float moonSX, moonSY, moonVis;     /* moon on screen (0..1) and how visible it is */

static float wt;                  /* world time (runs on the title too) */

/* ------------------------------------------------------------------ */
/* NOISE                                                               */

static float hash2(int x, int y, int s) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)s * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xffffff) / 16777215.0f;
}

static float vnoise2(float x, float y, int s) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    float a = hash2(xi, yi, s), b = hash2(xi + 1, yi, s);
    float c = hash2(xi, yi + 1, s), d = hash2(xi + 1, yi + 1, s);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}

static float fbm2(float x, float y, int oct, int s) {
    float v = 0, amp = 1, tot = 0;
    for (int o = 0; o < oct; o++) {
        v += amp * vnoise2(x, y, s + o * 17);
        tot += amp; amp *= 0.5f; x *= 2; y *= 2;
    }
    return v / tot;
}

/* deterministic rng for building the models */

/* ------------------------------------------------------------------ */
/* PER-LEVEL PARAMETERS                                                */

/* level atmosphere with the current weather (weather.c) */
static const LvP *lp(void) { static LvP cur; weatherApply(&cur, levelParams()); return &cur; }

static const float MOON[3] = {-0.42f, 0.55f, -0.72f};

/* lightning */
static float flashLv, strikeT = 8, thunderT = -1, thunderVol;
#define NBOLT 14
static float bolt[NBOLT][3], boltT;          /* bolt in sky coordinates (centered on the eye) */
#define NPRINT 640                            /* footprints in the snow (see footprint); distant monsters leave them too */
static struct { float x, z, fx, fz, s, age; int paw; } prints[NPRINT];
static int printNext;

/* ------------------------------------------------------------------ */
/* HEIGHTFIELD                                                         */

#define HM 24                                  /* margin outside the map (m) */
#define HN (MAPW * 4 + 2 * HM + 1)
static float hgt[HN][HN], aoF[HN][HN], tmpF[HN][HN];

float groundH(float x, float z) {
    float u = x + HM, v = z + HM;
    if (u < 0) u = 0;
    if (v < 0) v = 0;
    if (u > HN - 1.001f) u = HN - 1.001f;
    if (v > HN - 1.001f) v = HN - 1.001f;
    int i = (int)u, j = (int)v;
    float fu = u - i, fv = v - j;
    float a = hgt[j][i], b = hgt[j][i + 1], c = hgt[j + 1][i], d = hgt[j + 1][i + 1];
    return a + (b - a) * fu + (c - a) * fv + (a - b - c + d) * fu * fv;
}

static float blockAt(float x, float z) {
    float u = x / T - 0.5f, v = z / T - 0.5f;
    int i = (int)floorf(u), j = (int)floorf(v);
    float fu = u - i, fv = v - j;
#define BK(ii, jj) (cellChar(ii, jj) == '#' ? 1.0f : 0.0f)
    float a = BK(i, j), b = BK(i + 1, j), c = BK(i, j + 1), d = BK(i + 1, j + 1);
#undef BK
    return a + (b - a) * fu + (c - a) * fv + (a - b - c + d) * fu * fv;
}

static void blur(void) {             /* separable box blur, radius 2 */
    static float t2[HN][HN];
    for (int j = 0; j < HN; j++)
        for (int i = 0; i < HN; i++) {
            float s = 0; int n = 0;
            for (int k = -2; k <= 2; k++)
                if (i + k >= 0 && i + k < HN) { s += tmpF[j][i + k]; n++; }
            t2[j][i] = s / n;
        }
    for (int j = 0; j < HN; j++)
        for (int i = 0; i < HN; i++) {
            float s = 0; int n = 0;
            for (int k = -2; k <= 2; k++)
                if (j + k >= 0 && j + k < HN) { s += t2[j + k][i]; n++; }
            tmpF[j][i] = s / n;
        }
}

/* ---- water ----
 * '~' cells: each joined group (diagonals too) has a single level, lower
 * than all the surrounding ground, so the surface never sticks out of the
 * banks; the bed is dug below. The current runs from one end of the
 * group to the other and stops in ponds. */
static float watL[HN][HN];                      /* water level, -1e9 = dry */
static float watF[MAPH][MAPW][2];               /* current per cell */
static int hasWater;

float waterDepth(float x, float z) {
    int i = (int)(x + HM + 0.5f), j = (int)(z + HM + 0.5f);
    if (i < 0 || j < 0 || i >= HN || j >= HN || watL[j][i] < -1e8f) return 0;
    return fmaxf(0, watL[j][i] - groundH(x, z));
}

/* breadth-first visit from cell s: dist (-1 = not reached), returns the last cell */
static int waterBfs(int s, int *dist) {
    static int q[MAPW * MAPH];
    int n = 1, last = s;
    for (int k = 0; k < MAPW * MAPH; k++) dist[k] = -1;
    q[0] = s; dist[s] = 0;
    for (int h = 0; h < n; h++) {
        last = q[h];
        for (int d = 0; d < 9; d++) {
            int i = last % MAPW + d % 3 - 1, j = last / MAPW + d / 3 - 1, c = j * MAPW + i;
            if (cellChar(i, j) != '~' || dist[c] >= 0) continue;
            dist[c] = dist[last] + 1; q[n++] = c;
        }
    }
    return last;
}

static void carveWater(void) {
    static int dist[MAPW * MAPH], done[MAPW * MAPH];
    static float w[HN][HN];
    memset(done, 0, sizeof(done));
    memset(watF, 0, sizeof(watF));
    hasWater = 0;
    for (int j = 0; j < HN; j++) for (int i = 0; i < HN; i++) watL[j][i] = -1e9f;
    for (int s = 0; s < MAPW * MAPH; s++) {
        if (done[s] || levelMap[s / MAPW][s % MAPW] != '~') continue;
        hasWater = 1;
        waterBfs(waterBfs(s, dist), dist);                         /* distances from one end */
        for (int c = 0; c < MAPW * MAPH; c++) {
            if (dist[c] < 0) continue;
            done[c] = 1;
            int ci = c % MAPW, cj = c / MAPW, nb = 0;
            float fx = 0, fz = 0;
            for (int d = 0; d < 9; d++) {
                int i = ci + d % 3 - 1, j = cj + d / 3 - 1;
                if (d == 4 || cellChar(i, j) != '~') continue;
                int dd = dist[j * MAPW + i] - dist[c];
                fx += dd * (i - ci); fz += dd * (j - cj); nb++;
            }
            float l = sqrtf(fx * fx + fz * fz);
            if (l > 0 && nb <= 4) { watF[cj][ci][0] = fx / l; watF[cj][ci][1] = fz / l; }   /* many neighbors = pond, still */
        }
        /* how "inside the water" each vertex is: smoothed cells + noise on the banks */
        for (int j = 0; j < HN; j++)
            for (int i = 0; i < HN; i++) {
                float u = (i - HM) / T - 0.5f, v = (j - HM) / T - 0.5f;
                int a = (int)floorf(u), b = (int)floorf(v);
                float fu = u - a, fv = v - b, m = 0;
                for (int k = 0; k < 4; k++) {
                    int ii = a + (k & 1), jj = b + (k >> 1);
                    if (ii < 0 || jj < 0 || ii >= MAPW || jj >= MAPH || dist[jj * MAPW + ii] < 0) continue;
                    m += ((k & 1) ? fu : 1 - fu) * ((k >> 1) ? fv : 1 - fv);
                }
                tmpF[j][i] = m;
            }
        blur();
        float lev = 1e9f;
        for (int j = 0; j < HN; j++)
            for (int i = 0; i < HN; i++) {
                w[j][i] = tmpF[j][i];
                if (w[j][i] > 0.001f) lev = fminf(lev, hgt[j][i]);
            }
        lev -= 0.05f;
        for (int j = 0; j < HN; j++)
            for (int i = 0; i < HN; i++) {
                if (w[j][i] <= 0.001f) continue;
                float m = w[j][i] + (vnoise2(i * 0.35f, j * 0.35f, level + 31) - 0.5f) * 0.16f * fminf(1, w[j][i] * 5);
                float shore = fminf(1, m / 0.30f), bed = fminf(1, fmaxf(0, (m - 0.26f) / 0.40f));
                shore = fmaxf(0, shore) * fmaxf(0, shore) * (3 - 2 * fmaxf(0, shore));
                bed = bed * bed * (3 - 2 * bed);
                float deep = fmaxf(0, (m - 0.75f) / 0.25f);
                hgt[j][i] += (lev + 0.14f - hgt[j][i]) * shore;
                hgt[j][i] -= 0.55f * bed + 0.35f * fminf(1, deep);
                watL[j][i] = lev;
            }
    }
}

static void buildHeights(void) {
    int sd = level * 13 + 1;
    for (int j = 0; j < HN; j++)
        for (int i = 0; i < HN; i++)
            tmpF[j][i] = blockAt((float)(i - HM), (float)(j - HM));
    blur(); blur(); blur();
    for (int j = 0; j < HN; j++)
        for (int i = 0; i < HN; i++) {
            float x = (float)(i - HM), z = (float)(j - HM), b = tmpF[j][i];
            float n = fbm2(x * 0.06f, z * 0.06f, 4, sd);
            float n2 = fbm2(x * 0.3f, z * 0.3f, 2, sd + 5);
            hgt[j][i] = b * b * 7.0f + (n - 0.5f) * 2.2f + (n2 - 0.5f) * 0.35f;
            aoF[j][i] = 1.0f;
        }
    carveWater();
    /* ambient occlusion under trees and boulders */
    for (int k = 0; k < nprop; k++) {
        Prop *p = &props[k];
        if (p->type == PR_COLL) continue;
        float R = (p->type == PR_PINE ? 3.0f : p->type == PR_DEAD ? 2.2f : 1.6f) * p->s;
        int i0 = (int)(p->x - R) + HM, i1 = (int)(p->x + R) + HM + 1;
        int j0 = (int)(p->z - R) + HM, j1 = (int)(p->z + R) + HM + 1;
        for (int j = j0; j <= j1; j++)
            for (int i = i0; i <= i1; i++) {
                if (i < 0 || j < 0 || i >= HN || j >= HN) continue;
                float dx = (i - HM) - p->x, dz = (j - HM) - p->z;
                float d = sqrtf(dx * dx + dz * dz);
                if (d < R) aoF[j][i] *= 1.0f - 0.45f * (1 - d / R);
            }
    }
}

/* ------------------------------------------------------------------ */
/* BASE GEOMETRY (used inside display lists)                           */

typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vscl(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static V3 vcross(V3 a, V3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static float vlen(V3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
static V3 vnorm(V3 a) { float l = vlen(a); return l > 1e-6f ? vscl(a, 1 / l) : v3(0, 1, 0); }

/* ------------------------------------------------------------------ */
/* MODELS (display lists built once)                                   */

static GLuint L_pine[TREEVARS], L_dead[TREEVARS], L_grave[3], L_rock[3], L_lantern, L_stump,
              L_log, L_mush, L_bones, L_gate, L_menhir, L_pebble;
static GLuint terrList, decorList, grassList, shoreList;   /* shore = mushrooms and bones near water: only these are reflected */

/* plants (tools/gen_plants.py): grass tufts, then bushes. One list per chunk of cells, so that only the ones in view are
 * drawn; [1] = near water, reflected too. They bend in the world shader: with the wind, and under the feet in press[] */
#define NGRASS 3
#define NBUSH 5
#define CHUNK 4
#define NCHUNK ((MAPW + 2 + CHUNK - 1) / CHUNK)      /* cells -1..MAPW */
static GLuint plantList[NCHUNK][NCHUNK][2];
#define NPRESS 24
static struct { float x, z, r, k; int on; } press[NPRESS];
static int modelsBuilt;

static void buildModels(void) {
    /* models are in assets/models/props/<name>.obj (tools/gen_props.py, the trees tools/gen_trees.py) */
    static const char *nm[4] = {"pine", "dead", "grave", "rock"};
    GLuint *L[4] = {L_pine, L_dead, L_grave, L_rock};
    char name[32];
    for (int k = 0; k < 4; k++)
        for (int v = 0; v < (k < 2 ? TREEVARS : 3); v++) { snprintf(name, sizeof(name), "props/%s%d", nm[k], v); L[k][v] = objList(name); }
    L_lantern = objList("props/lantern"); L_stump = objList("props/stump"); L_log = objList("props/log");
    L_mush = objList("props/mushrooms"); L_bones = objList("props/bones"); L_gate = objList("props/gate"); L_menhir = objList("props/menhir");
    L_pebble = objList("props/pebble");
    modelsBuilt = 1;
}

/* ------------------------------------------------------------------ */
/* LEVEL BUILDING                                                      */

static void hv(int x, int z, float *ox, float *oz, float *h) {
    /* ruin vertices: height and jitter shared between neighboring cells */
    *h = 1.3f + hash2(x, z, 77) * 2.2f;
    *ox = (hash2(x, z, 78) - 0.5f) * 0.25f;
    *oz = (hash2(x, z, 79) - 0.5f) * 0.25f;
}

static void ruinFace(int i, int j, int dir) {
    /* dir: 0 -Z, 1 +X, 2 +Z, 3 -X ; 4 segments of 1m */
    static const int sx[4] = {0, 4, 4, 0}, sz[4] = {0, 0, 4, 4};
    static const int ex[4] = {4, 4, 0, 0}, ez[4] = {0, 4, 4, 0};
    static const float nx[4] = {0, 1, 0, -1}, nz[4] = {-1, 0, 1, 0};
    int gx0 = i * 4 + sx[dir], gz0 = j * 4 + sz[dir];
    int dx = (ex[dir] - sx[dir]) / 4, dz = (ez[dir] - sz[dir]) / 4;
    glBegin(GL_QUAD_STRIP);
    glNormal3f(nx[dir], 0.1f, nz[dir]);
    for (int k = 0; k <= 4; k++) {
        int gx = gx0 + dx * k, gz = gz0 + dz * k;
        float ox, oz, h;
        hv(gx, gz, &ox, &oz, &h);
        float x = gx + ox, z = gz + oz, g = groundH((float)gx, (float)gz);
        float u = (float)(gx + gz) * 0.5f;
        glTexCoord2f(u, 0);              glVertex3f(x, g - 0.8f, z);
        glTexCoord2f(u, (h + 0.8f) * 0.5f); glVertex3f(x, g + h, z);
    }
    glEnd();
}

static void ruinTop(int i, int j) {
    glNormal3f(0, 1, 0);
    for (int a = 0; a < 4; a++) {
        glBegin(GL_QUAD_STRIP);
        for (int b = 0; b <= 4; b++)
            for (int s = 0; s < 2; s++) {
                int gx = i * 4 + b, gz = j * 4 + a + s;
                float ox, oz, h;
                hv(gx, gz, &ox, &oz, &h);
                /* cell interior: average height so there are no spikes */
                int inner = (b > 0 && b < 4 && a + s > 0 && a + s < 4);
                float hh = inner ? 1.3f + hash2(i, j, 80) * 2.0f : h;
                glTexCoord2f(gx * 0.5f, gz * 0.5f);
                glVertex3f(gx + (inner ? 0 : ox), groundH((float)gx, (float)gz) + hh, gz + (inner ? 0 : oz));
            }
        glEnd();
    }
}

static void buildTerrain(void) {
    if (terrList) glDeleteLists(terrList, 1);
    terrList = glGenLists(1);
    const LvP *P = lp();
    glNewList(terrList, GL_COMPILE);
    glBindTexture(GL_TEXTURE_2D, texGet("ground"));
    for (int j = 0; j < HN - 1; j++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (int i = 0; i < HN; i++)
            for (int s = 0; s < 2; s++) {
                int jj = j + s;
                float x = (float)(i - HM), z = (float)(jj - HM);
                int il = i > 0 ? i - 1 : i, ir = i < HN - 1 ? i + 1 : i;
                int jd = jj > 0 ? jj - 1 : jj, ju = jj < HN - 1 ? jj + 1 : jj;
                V3 n = vnorm(v3(hgt[jj][il] - hgt[jj][ir], 2.0f, hgt[jd][i] - hgt[ju][i]));
                float v = 0.7f + 0.5f * fbm2(x * 0.15f, z * 0.15f, 3, 9);
                float hill = fminf(1, fmaxf(0, hgt[jj][i] / 5.0f));
                float ao = aoF[jj][i];
                if (hgt[jj][i] < watL[jj][i] + 0.12f)               /* wet bank and bed: darker */
                    ao *= fmaxf(0.45f, 0.6f + 2.5f * (hgt[jj][i] - watL[jj][i]));
                glColor3f(P->tint[0] * v * ao * (1 - 0.3f * hill),
                          P->tint[1] * v * ao,
                          P->tint[2] * v * ao * (1 - 0.15f * hill));
                glNormal3f(n.x, n.y, n.z);
                glTexCoord2f(x / 3.0f, z / 3.0f);
                glVertex3f(x, hgt[jj][i], z);
            }
        glEnd();
    }
    glEndList();
}

static GLuint waterList;
static void buildWater(void) {
    if (waterList) { glDeleteLists(waterList, 1); waterList = 0; }
    if (!hasWater) return;
    waterList = glGenLists(1);
    glNewList(waterList, GL_COMPILE);
    glNormal3f(0, 1, 0);
    glBegin(GL_QUADS);
    for (int j = 0; j < HN - 1; j++)
        for (int i = 0; i < HN - 1; i++) {
            float L = -1e9f; int under = 0;
            for (int k = 0; k < 4; k++) {
                int a = i + (k & 1), b = j + (k >> 1);
                L = fmaxf(L, watL[b][a]);
                under |= hgt[b][a] < watL[b][a];
            }
            if (!under) continue;
            for (int k = 0; k < 4; k++) {
                int a = i + (k == 1 || k == 2), b = j + (k >= 2);
                /* current blended between cells, in texcoord */
                float u = (a - HM) / T - 0.5f, v = (b - HM) / T - 0.5f, fx = 0, fz = 0;
                int ci = (int)floorf(u), cj = (int)floorf(v);
                for (int q = 0; q < 4; q++) {
                    int ii = ci + (q & 1), jj = cj + (q >> 1);
                    if (ii < 0 || jj < 0 || ii >= MAPW || jj >= MAPH) continue;
                    float ww = ((q & 1) ? u - ci : 1 - u + ci) * ((q >> 1) ? v - cj : 1 - v + cj);
                    fx += watF[jj][ii][0] * ww; fz += watF[jj][ii][1] * ww;
                }
                glTexCoord2f(fx, fz);
                glVertex3f((float)(a - HM), L, (float)(b - HM));
            }
        }
    glEnd();
    glEndList();
}

static void place(float x, float z, float rot, float s) {
    glTranslatef(x, groundH(x, z), z);
    glRotatef(rot, 0, 1, 0);
    glScalef(s, s, s);
}

static int nearWater(int i, int j) {
    for (int d = 0; d < 9; d++)
        if (cellChar(i + d % 3 - 1, j + d / 3 - 1) == '~') return 1;
    return 0;
}

/* copies one plant into the list being compiled: the texture coordinate r carries how far the vertex can bend */
static void emitPlant(const ObjMesh *o, float x, float z, float rot, float s, float stiff, const float *col) {
    float c = cosf(rot), sn = sinf(rot), g = groundH(x, z) - 0.02f;
    for (int v = 0; v < o->ntri * 3; v++) {
        const float *d = o->v + v * 11;               /* position, normal, uv, colour */
        float y = d[1] * s, h = fmaxf(y, 0);
        glColor3f(d[8] * col[0], d[9] * col[1], d[10] * col[2]);
        glNormal3f(c * d[3] + sn * d[5], d[4], c * d[5] - sn * d[3]);
        glTexCoord3f(d[6], d[7], stiff * h * h / (h + 0.25f));
        glVertex3f(x + s * (c * d[0] + sn * d[2]), g + y, z + s * (c * d[2] - sn * d[0]));
    }
}

static void buildPlants(void) {
    static ObjMesh mesh[NGRASS + NBUSH];
    static const float stiff[NGRASS + NBUSH] = {1, 1, 1, 0.45f, 0.8f, 0.4f, 0.5f, 0.45f};
    for (int k = 0; k < NGRASS + NBUSH; k++) {
        if (mesh[k].ntri) continue;
        char path[64];
        snprintf(path, sizeof(path), "assets/models/props/%s%d.obj", k < NGRASS ? "grass" : "bush", k < NGRASS ? k : k - NGRASS);
        if (!objParse(path, &mesh[k])) fprintf(stderr, "objmesh: loading failed %s\n", path);
    }
    const LvP *P = lp();
    GLuint leafT = texGet("leaf");
    for (int cy = 0; cy < NCHUNK; cy++)
        for (int cx = 0; cx < NCHUNK; cx++)
            for (int shore = 0; shore < 2; shore++) {
                if (!plantList[cy][cx][shore]) plantList[cy][cx][shore] = glGenLists(1);
                glNewList(plantList[cy][cx][shore], GL_COMPILE);
                glBindTexture(GL_TEXTURE_2D, leafT);
                glBegin(GL_TRIANGLES);
                for (int j = cy * CHUNK - 1; j < (cy + 1) * CHUNK - 1 && j <= MAPH; j++)
                    for (int i = cx * CHUNK - 1; i < (cx + 1) * CHUNK - 1 && i <= MAPW; i++) {
                        int c = cellChar(i, j);
                        if (c == 'C' || c == 'd' || nearWater(i, j) != shore) continue;
                        srand((unsigned)(hash2(i, j, 777 + level) * 16777215));
                        int ngrass = c == '#' ? 3 : 7, nbush = rndf() < (c == '#' ? 0.8f : 0.5f) ? 1 + (rndf() < 0.35f) : 0;
                        int kind = rand() % NBUSH;                       /* a cell grows one kind of bush */
                        for (int t = 0; t < ngrass + nbush; t++) {
                            float x = (i + rndf()) * T, z = (j + rndf()) * T;
                            int m = t < ngrass ? rand() % NGRASS : NGRASS + kind;
                            float rot = rndf() * 6.2832f, s = (t < ngrass ? 1.0f : 0.8f) + rndf() * 0.6f, k = 0.8f + rndf() * 0.4f;
                            if (t >= ngrass) k *= 0.95f;               /* the broad leaves catch more light than the blades */
                            float col[3] = {P->tint[0] * k, P->tint[1] * 1.1f * k, P->tint[2] * 0.95f * k};
                            for (int q = 0; q < 3; q++) col[q] = fminf(col[q], 1.3f);
                            if (waterDepth(x, z) <= 0) emitPlant(&mesh[m], x, z, rot, s, stiff[m], col);
                        }
                    }
                glEnd();
                glEndList();
            }
}

static void buildDecor(void) {
    if (decorList) { glDeleteLists(decorList, 1); glDeleteLists(grassList, 1); glDeleteLists(shoreList, 1); }
    decorList = glGenLists(1);
    grassList = glGenLists(1);
    shoreList = glGenLists(1);
    GLuint ruinT = texGet("ruin");
    glNewList(decorList, GL_COMPILE);

    /* fixed objects */
    for (int k = 0; k < nprop; k++) {
        Prop *p = &props[k];
        GLuint l = 0;
        switch (p->type) {
        case PR_GRAVE:   l = L_grave[p->var]; break;
        case PR_ROCK:    l = L_rock[p->var]; break;
        case PR_LANTERN: l = L_lantern; break;
        case PR_STUMP:   l = L_stump; break;
        case PR_LOG:     l = L_log; break;
        default: break;
        }
        if (!l) continue;
        glPushMatrix();
        place(p->x, p->z, p->rot, p->s);
        if (p->type == PR_GRAVE) {                       /* crooked tombstones */
            glRotatef((hash2(k, 1, 5) - 0.5f) * 22, 1, 0, 0);
            glRotatef((hash2(k, 2, 5) - 0.5f) * 14, 0, 0, 1);
        }
        glCallList(l);
        glPopMatrix();
    }

    /* stone ruins */
    glBindTexture(GL_TEXTURE_2D, ruinT);
    glColor3f(0.70f, 0.70f, 0.68f);
    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++) {
            if (levelMap[j][i] != 'C') continue;
            if (cellChar(i, j - 1) != 'C') ruinFace(i, j, 0);
            if (cellChar(i + 1, j) != 'C') ruinFace(i, j, 1);
            if (cellChar(i, j + 1) != 'C') ruinFace(i, j, 2);
            if (cellChar(i - 1, j) != 'C') ruinFace(i, j, 3);
            ruinTop(i, j);
        }

    /* menhirs around the portal */
    for (int k = 0; k < 6; k++) {
        float a = k * 1.0472f, x = portalX + cosf(a) * 3.2f, z = portalZ + sinf(a) * 3.2f;
        glPushMatrix();
        place(x, z, a * 57.3f, 1.0f);
        glTranslatef(0, -0.4f, 0);                       /* props/menhir.obj is 2.4 m tall: it is stretched from the base */
        glScalef(1, (2.8f + hash2(k, 3, 3)) / 2.8f, 1);
        glTranslatef(0, 0.4f, 0);
        glCallList(L_menhir);
        glPopMatrix();
    }

    glEndList();

    /* mushrooms, bones, pebbles on free cells */
    for (int shore = 0; shore < 2; shore++) {
    glNewList(shore ? shoreList : grassList, GL_COMPILE);
    for (int j = -1; j <= MAPH; j++)
        for (int i = -1; i <= MAPW; i++) {
            int c = cellChar(i, j);
            if (c == 'C' || c == 'd' || nearWater(i, j) != shore) continue;
            srand((unsigned)(hash2(i, j, 4242 + level) * 16777215));   /* per cell: the two lists do not affect each other */
            if (c == '#') continue;
            float x = (i + 0.2f + rndf() * 0.6f) * T, z = (j + 0.2f + rndf() * 0.6f) * T;
            float r = rndf();
            if (r < 0.15f && waterDepth(x, z) > 0) continue;      /* mushrooms and bones only on dry ground */
            if (r < 0.10f) {
                glPushMatrix(); place(x, z, rndf() * 360, 1.0f); glCallList(L_mush); glPopMatrix();
            } else if (r < 0.15f) {
                glPushMatrix(); place(x, z, rndf() * 360, 1.0f); glCallList(L_bones); glPopMatrix();
            } else if (r < 0.35f) {
                glPushMatrix(); place(x, z, rndf() * 360, 0.15f + rndf() * 0.2f);
                glCallList(L_pebble); glPopMatrix();
            }
        }
    glEndList();
    }
}

static void uploadHeights(void);

void worldBuild(void) {
    /* textures must be loaded BEFORE glNewList: glTexImage2D inside
     * a list would be recorded, not executed */
    static const char *pre[] = {"ground", "bark", "stone", "ruin", "rock", "leaf",
                                "mist", "clouds", "moon", "flesh", "proj_skull"};
    for (unsigned k = 0; k < sizeof(pre) / sizeof(*pre); k++) texGet(pre[k]);
    glEnable(GL_NORMALIZE);
    if (!modelsBuilt) buildModels();
    buildHeights();
    uploadHeights();
    buildTerrain();
    buildWater();
    buildDecor();
    buildPlants();
    memset(press, 0, sizeof(press));
    memset(prints, 0, sizeof(prints));            /* new level: untouched snow */
    srand(9000 + level);
}

/* ------------------------------------------------------------------ */
/* LIGHTS                                                              */

static float lanternFlick(Prop *p) {
    return 0.8f + 0.14f * sinf(wt * 9.0f + p->x) + 0.08f * sinf(wt * 23.0f + p->z);
}

static void setupLights(void) {
    const LvP *P = lp();
    float L = 1 + flashLv * 3.0f;
    GLfloat pos0[4] = {MOON[0], MOON[1], MOON[2], 0};
    GLfloat dif0[4] = {P->moon[0] * 1.55f * L, P->moon[1] * 1.55f * L, P->moon[2] * 1.55f * L, 1};
    GLfloat zero[4] = {0, 0, 0, 1};
    glLightfv(GL_LIGHT0, GL_POSITION, pos0);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, dif0);
    glLightfv(GL_LIGHT0, GL_AMBIENT, zero);
    glEnable(GL_LIGHT0);
    GLfloat amb[4] = {0.30f + P->fog[0] + flashLv * 0.4f, 0.33f + P->fog[1] + flashLv * 0.4f,
                      0.36f + P->fog[2] + flashLv * 0.45f, 1};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);

    /* the 3 nearest lanterns as point lights */
    int best[3] = {-1, -1, -1}; float bd[3] = {1e9f, 1e9f, 1e9f};
    for (int k = 0; k < nprop; k++) {
        if (props[k].type != PR_LANTERN) continue;
        float dx = props[k].x - playerX, dz = props[k].z - playerZ, d = dx * dx + dz * dz;
        for (int s = 0; s < 3; s++)
            if (d < bd[s]) {
                for (int q = 2; q > s; q--) { bd[q] = bd[q - 1]; best[q] = best[q - 1]; }
                bd[s] = d; best[s] = k; break;
            }
    }
    for (int s = 0; s < 3; s++) {
        GLenum li = GL_LIGHT1 + s;
        if (best[s] < 0) { glLightfv(li, GL_DIFFUSE, zero); glDisable(li); continue; }
        Prop *p = &props[best[s]];
        float f = lanternFlick(p) * 2.4f;
        GLfloat pos[4] = {p->x, groundH(p->x, p->z) + 2.25f, p->z, 1};
        GLfloat dif[4] = {P->lant[0] * f, P->lant[1] * f, P->lant[2] * f, 1};
        glLightfv(li, GL_POSITION, pos);
        glLightfv(li, GL_DIFFUSE, dif);
        glLightfv(li, GL_AMBIENT, zero);
        glLightf(li, GL_CONSTANT_ATTENUATION, 0.3f);
        glLightf(li, GL_LINEAR_ATTENUATION, 0.08f);
        glLightf(li, GL_QUADRATIC_ATTENUATION, 0.06f);
        glEnable(li);
    }
    /* muzzle flash */
    if (flashT > 0) {
        float f = flashT * 30.0f;
        GLfloat pos[4] = {playerX - sinf(playerYaw) * 0.8f, camY, playerZ - cosf(playerYaw) * 0.8f, 1};
        GLfloat dif[4] = {1.0f * f, 0.75f * f, 0.4f * f, 1};
        glLightfv(GL_LIGHT4, GL_POSITION, pos);
        glLightfv(GL_LIGHT4, GL_DIFFUSE, dif);
        glLightfv(GL_LIGHT4, GL_AMBIENT, zero);
        glLightf(GL_LIGHT4, GL_CONSTANT_ATTENUATION, 0.5f);
        glLightf(GL_LIGHT4, GL_QUADRATIC_ATTENUATION, 0.08f);
        glEnable(GL_LIGHT4);
    } else { glLightfv(GL_LIGHT4, GL_DIFFUSE, zero); glDisable(GL_LIGHT4); }
}

/* ------------------------------------------------------------------ */
/* SHADER                                                              */
/* World: per-pixel light. "Wrapping" diffuse moon, hemisphere ambient
 * (cold sky from above, warm earth from below), lanterns with
 * attenuation and specular, moon rim on the edges, linear fog.
 * Reads the fixed state (gl_LightSource, gl_Fog, emission), so the
 * fixed pipeline remains the identical fallback. */
static const char *WORLD_VS =
    "#version 120\n"
    "uniform mat4 invV; uniform float texGen, sway, time;\n"
    "uniform vec2 wind; uniform vec4 press[24];\n"     /* plants: wind in m/s; x, z, radius, strength of who treads */
    "varying vec3 vP, vN, vW, vO, vNO; varying vec4 vC;\n"
    "void main() {\n"
    "  vec4 e = gl_ModelViewMatrix * gl_Vertex;\n"
    "  vP = e.xyz; vN = gl_NormalMatrix * gl_Normal; vC = gl_Color;\n"
    "  vO = gl_Vertex.xyz; vNO = gl_Normal;\n"
    "  vW = (invV * e).xyz;\n"
    "  float flex = gl_MultiTexCoord0.p;\n"
    "  if (sway > 0.5 && flex > 0.0) {\n"
    "    vec2 d = wind * (0.022 + 0.014 * sin(time * 2.3 + dot(vW.xz, vec2(0.9, 0.7))))\n"    /* gusts run across the meadow */
    "           + 0.07 * vec2(sin(time * 1.7 + vW.x * 1.3 + vW.z), cos(time * 1.4 + vW.z * 1.1));\n"
    "    float crush = 0.0;\n"
    "    for (int i = 0; i < 24; i++) {\n"
    "      if (press[i].w <= 0.0) continue;\n"
    "      vec2 r = vW.xz - press[i].xy; float l = length(r), k = press[i].w * max(1.0 - l / press[i].z, 0.0);\n"
    "      d += r / (l + 0.05) * k * 1.4; crush = max(crush, min(k * 1.8, 1.0));\n"
    "    }\n"
    "    float far = length(d); if (far > 1.1) d *= 1.1 / far;\n"
    "    vec3 mv = vec3(d.x, -min(crush * 0.8 + dot(d, d) * 0.3, 0.85), d.y) * flex;\n"
    "    vW += mv; e.xyz += transpose(mat3(invV)) * mv; vP = e.xyz;\n"   /* the view is rigid: its inverse rotation, transposed */
    "  }\n"
    "  vec4 tc = gl_MultiTexCoord0;\n"
    "  if (texGen > 0.5) tc = vec4(dot(gl_Vertex, gl_ObjectPlaneS[0]), dot(gl_Vertex, gl_ObjectPlaneT[0]), 0.0, 1.0);\n"
    "  gl_TexCoord[0] = gl_TextureMatrix[0] * tc;\n"
    "  gl_Position = gl_ProjectionMatrix * e;\n"
    "}\n";
/* unlit: 0 lit, 1 unlit (eyes), 2 unlit additive (halos:
 * fog fades them towards black instead of towards its color) */
static const char *WORLD_FS =
    "#version 120\n"
    "uniform sampler2D tex, hTex; uniform vec3 upE; uniform float unlit, time, mistK, obj, tri, wet, snow, env;\n"
    "uniform vec2 mistOff;\n"                 /* distance travelled by the haze with the wind */
    "uniform vec4 hMap;\n"                 /* height map: offset, 1/side, scale, minimum */
    "varying vec3 vP, vN, vW, vO, vNO; varying vec4 vC;\n"
    "float h2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
    "float n2(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(h2(i), h2(i + vec2(1, 0)), f.x), mix(h2(i + vec2(0, 1)), h2(i + vec2(1, 1)), f.x), f.y); }\n"
    "void main() {\n"
    "  float dist = length(vP);\n"
    "  float f = clamp((gl_Fog.end - dist) * gl_Fog.scale, 0.0, 1.0);\n"
    "  if (unlit > 0.5) {\n"
    "    vec3 fc = unlit > 1.5 ? vec3(0.0) : gl_Fog.color.rgb;\n"
    "    gl_FragColor = vec4(mix(fc, vC.rgb, f), vC.a); return;\n"
    "  }\n"
    "  vec4 base = vC * texture2D(tex, gl_TexCoord[0].st);\n"
    /* tri > 0: detail texture projected along the three axes in object space
     * (weapons without texture coordinates); 128 = neutral */
    "  float gloss = 1.0;\n"
    "  if (tri > 0.0) {\n"
    /* the texture matrix orients the grain (stock along Z instead of Y) */
    "    vec3 o = (gl_TextureMatrix[0] * vec4(vO, 1.0)).xyz;\n"
    "    vec3 w = pow(abs(normalize(mat3(gl_TextureMatrix[0]) * vNO)), vec3(4.0)); w /= w.x + w.y + w.z;\n"
    "    vec3 t = texture2D(tex, o.zy * tri).rgb * w.x + texture2D(tex, o.xz * tri).rgb * w.y\n"
    "           + texture2D(tex, o.xy * tri).rgb * w.z;\n"
    "    base = vec4(vC.rgb * t * 2.0, vC.a);\n"
    "    gloss = clamp((t.b * 2.0 - 0.55) * 2.0, 0.0, 1.3);\n"      /* rust (little blue) does not reflect */
    "  }\n"
    /* large-scale patches: break up texture repetition */
    "  float mac = n2(vW.xz * 0.07) * 0.6 + n2(vW.xz * 0.23 + 7.0) * 0.4;\n"
    "  if (obj < 0.5) base.rgb *= 0.80 + 0.40 * mac;\n"
    "  vec3 N = normalize(vN);\n"
    "  vec3 V = normalize(-vP);\n"
    "  if (dot(N, V) < 0.0 && dot(N, upE) < 0.98) N = -N;\n"   /* side facing the camera (needles); grass, standing upright, stays lit even seen from below */
    "  vec3 amb = gl_LightModel.ambient.rgb;\n"
    "  float up = dot(N, upE);\n"
    /* snow on up-facing surfaces, in patches; under rain the rest darkens and glistens */
    "  float sn = snow * smoothstep(0.5, 0.9, up) * smoothstep(0.25, 0.75, mac + snow * 0.5);\n"
    "  base.rgb = mix(base.rgb, vec3(0.80, 0.84, 0.92), sn);\n"
    "  float wetK = wet * (1.0 - sn);\n"
    "  base.rgb *= 1.0 - 0.35 * wetK;\n"
    "  vec3 lit = mix(amb * vec3(0.50, 0.44, 0.38), amb * vec3(0.98, 1.04, 1.16), 0.5 + 0.5 * up);\n"
    "  vec3 Lm = normalize(gl_LightSource[0].position.xyz);\n"
    "  vec3 mc = gl_LightSource[0].diffuse.rgb;\n"
    "  lit += mc * max((dot(N, Lm) + 0.3) / 1.3, 0.0);\n"
    /* objects (weapons, hands): specular from the material instead of fixed */
    "  float shM = 18.0, shL = 24.0; vec3 kM = vec3(0.10), kL = vec3(0.30);\n"
    "  if (obj > 0.5) { shM = shL = max(gl_FrontMaterial.shininess, 1.0);\n"
    "    kM = gl_FrontMaterial.specular.rgb * 1.6; kL = gl_FrontMaterial.specular.rgb * 1.2; }\n"
    "  shM = mix(shM, 70.0, wetK); shL = mix(shL, 80.0, wetK); kM += vec3(0.6) * wetK; kL += vec3(0.8) * wetK;\n"
    "  vec3 spec = mc * pow(max(dot(reflect(-Lm, N), V), 0.0), shM) * kM;\n"
    "  for (int i = 1; i < 5; i++) {\n"
    "    vec3 L = gl_LightSource[i].position.xyz - vP; float d = length(L); L /= d;\n"
    "    float att = 1.0 / (gl_LightSource[i].constantAttenuation + gl_LightSource[i].linearAttenuation * d\n"
    "                     + gl_LightSource[i].quadraticAttenuation * d * d);\n"
    "    vec3 c = gl_LightSource[i].diffuse.rgb * att;\n"
    "    lit += c * max(dot(N, L), 0.0);\n"
    "    spec += c * pow(max(dot(reflect(-L, N), V), 0.0), shL) * kL;\n"
    "  }\n"
    "  if (obj > 0.5) { lit = min(lit, vec3(1.15)); spec = min(spec, vec3(0.6)) * gloss; }\n"  /* lantern one step away: nothing burnt out */
    "  float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0) * (1.0 - abs(up));\n"
    "  vec3 col = base.rgb * lit + spec * (0.4 + base.rgb) + rim * mc * (0.15 + base.rgb) * 0.45\n"
    "           + gl_FrontMaterial.emission.rgb;\n"
    /* polished things mirror the night: dark ground, pale sky, the moon; stronger at grazing angles */
    "  if (env > 0.0) {\n"
    "    vec3 R = reflect(-V, N); float m = max(dot(R, Lm), 0.0);\n"
    "    vec3 sky = mix(vec3(0.035, 0.028, 0.022), gl_Fog.color.rgb * 1.7 + amb * 0.45, smoothstep(-0.35, 0.55, dot(R, upE)))\n"
    "             + mc * (pow(m, 14.0) * 1.3 + 0.3 * smoothstep(0.7, 0.95, m));\n"
    "    float fr = 0.3 + 0.7 * pow(1.0 - max(dot(N, V), 0.0), 3.0);\n"
    "    col += sky * (fr * env * gloss) + amb * base.rgb * 0.18;\n"   /* and a little fill, or they are lost in the dark */
    "  }\n"
    "  col = mix(gl_Fog.color.rgb, col, f);\n"
    /* low moving haze: dense on the ground below the point, grows with distance */
    "  float gY = texture2D(hTex, (vW.xz + hMap.x) * hMap.y).r * hMap.z + hMap.w;\n"
    "  float wisp = 0.55 + 0.45 * n2((vW.xz - mistOff) * 0.12);\n"
    "  float hm = exp(-max(vW.y - gY, 0.0) * 1.2) * (1.0 - exp(-dist * 0.07)) * mistK * wisp;\n"
    "  col = mix(col, gl_Fog.color.rgb * 1.5 + vec3(0.02, 0.03, 0.03), clamp(hm, 0.0, 0.65));\n"
    "  gl_FragColor = vec4(col, base.a);\n"
    "}\n";

/* Water: ripples following the current (two offset phases, so they do not
 * stretch), mirrored scene from drawReflection, moon, lanterns, bed showing
 * through where shallow, bent by the ripples (refraction). A mirror at another level (different planeY)
 * falls back to sky and fake trees: dark towards the horizon. */
static const char *WATER_VS =
    "#version 120\n"
    "varying vec3 vP, vW; varying vec2 vF;\n"
    "void main() { vec4 e = gl_ModelViewMatrix * gl_Vertex; vP = e.xyz; vW = gl_Vertex.xyz;\n"
    "  vF = gl_MultiTexCoord0.xy; gl_Position = gl_ProjectionMatrix * e; }\n";
static const char *WATER_FS =
    "#version 120\n"
    "uniform sampler2D hTex, rTex, bTex; uniform vec4 hMap; uniform vec3 eye, zenC, moonD; uniform vec2 scr; uniform float time, planeY, rain;\n"
    "varying vec3 vP, vW; varying vec2 vF;\n"
    "float h2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
    "float n2(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(h2(i), h2(i + vec2(1, 0)), f.x), mix(h2(i + vec2(0, 1)), h2(i + vec2(1, 1)), f.x), f.y); }\n"
    "float rip(vec2 p) {\n"
    "  return n2(p * 1.7 + time * vec2(0.22, 0.13)) * 0.6 + n2(p * 4.3 - time * vec2(0.31, -0.24)) * 0.3\n"
    "       + n2(p * 9.0 + time * vec2(-0.5, 0.4)) * 0.12; }\n"
    /* raindrops: one widening ring per cell, at offset times */
    "float drop(vec2 p) {\n"
    "  vec2 i = floor(p), f = fract(p) - 0.5; float h = h2(i);\n"
    "  float t = fract(time * 0.9 + h * 5.0), r = length(f - (vec2(h, fract(h * 37.0)) - 0.5) * 0.5) - t * 0.45;\n"
    "  return exp(-r * r * 300.0) * (1.0 - t) * 0.5; }\n"
    "float wav(vec2 p) {\n"
    "  float a = fract(time * 0.5), b = fract(time * 0.5 + 0.5);\n"
    "  float w = mix(rip(p - vF * a * 2.4), rip(p - vF * b * 2.4 + 5.3), abs(a * 2.0 - 1.0));\n"
    "  if (rain > 0.01) w += rain * (drop(p * 1.6) + drop(p * 2.2 + 4.1));\n"
    "  return w; }\n"
    "void main() {\n"
    "  float dist = length(vP), sp = length(vF);\n"
    "  float dep = vW.y - (texture2D(hTex, (vW.xz + hMap.x) * hMap.y).r * hMap.z + hMap.w);\n"
    "  float c = wav(vW.xz), e = 0.06;\n"
    "  vec2 g = vec2(wav(vW.xz + vec2(e, 0.0)) - c, wav(vW.xz + vec2(0.0, e)) - c) / e;\n"
    "  vec3 N = normalize(vec3(-g * (0.07 + 0.10 * sp) / (1.0 + dist * 0.08), 1.0).xzy);\n"
    "  vec3 V = normalize(eye - vW), R = reflect(-V, N), M = normalize(moonD);\n"
    "  vec3 mc = gl_LightSource[0].diffuse.rgb;\n"
    "  float F = 0.04 + 0.96 * pow(1.0 - max(dot(N, V), 0.0), 5.0);\n"
    "  float tree = 0.22 + 0.22 * n2(vec2(atan(R.x, R.z) * 9.0, 3.0));\n"
    "  vec3 sky = mix(gl_Fog.color.rgb, zenC, sqrt(clamp(R.y, 0.0, 1.0))) + mc * pow(max(dot(R, M), 0.0), 6.0) * 0.25;\n"
    "  vec3 refl = mix(gl_Fog.color.rgb * 0.45, sky * 1.6, smoothstep(tree - 0.08, tree + 0.08, R.y));\n"
    "  if (abs(vW.y - planeY) < 0.01) {\n"
    "    vec2 off = (gl_NormalMatrix * (N - vec3(0.0, 1.0, 0.0))).xy;\n"
    "    refl = texture2D(rTex, clamp(gl_FragCoord.xy / scr + off * 0.22, 0.002, 0.998)).rgb * 1.25; }\n"
    "  float sd = max(dot(R, M), 0.0);\n"
    "  vec3 spec = mc * (pow(sd, 350.0) * 2.2 + pow(sd, 40.0) * 0.18);\n"
    "  vec3 Ne = normalize(gl_NormalMatrix * N), Ve = normalize(-vP), glow = vec3(0.0);\n"
    "  for (int i = 1; i < 5; i++) {\n"
    "    vec3 L = gl_LightSource[i].position.xyz - vP; float d = length(L); L /= d;\n"
    "    vec3 lc = gl_LightSource[i].diffuse.rgb / (gl_LightSource[i].constantAttenuation\n"
    "            + gl_LightSource[i].linearAttenuation * d + gl_LightSource[i].quadraticAttenuation * d * d);\n"
    "    spec += lc * pow(max(dot(reflect(-L, Ne), Ve), 0.0), 90.0) * 1.6; glow += lc * max(dot(Ne, L), 0.0); }\n"
    "  vec3 body = vec3(0.020, 0.045, 0.045) * (gl_LightModel.ambient.rgb * 1.5 + mc * 0.6 + glow);\n"
    "  float foam = smoothstep(0.62, 0.80, c + sp * 0.10) * sp * 0.35\n"
    "             + (1.0 - smoothstep(0.0, 0.07, dep)) * smoothstep(0.35, 0.6, c) * 0.25;\n"
    "  vec3 col = mix(body, refl, clamp(F * 1.5 + 0.24, 0.0, 1.0)) + spec\n"
    "           + foam * (gl_LightModel.ambient.rgb + mc * 0.5 + glow) * 0.5;\n"
    "  float a = clamp(0.35 + dep * 1.1 + F + foam, 0.0, 0.94) * smoothstep(0.0, 0.05, dep);\n"
    "  float f = clamp((gl_Fog.end - dist) * gl_Fog.scale, 0.0, 1.0);\n"
    /* the scene under the water, already fogged; no bend at the banks */
    "  vec2 bend = (gl_NormalMatrix * (N - vec3(0.0, 1.0, 0.0))).xy * clamp(dep * 2.0, 0.0, 1.0);\n"
    "  vec3 bed = texture2D(bTex, clamp(gl_FragCoord.xy / scr + bend * 0.12, 0.002, 0.998)).rgb;\n"
    "  gl_FragColor = vec4(mix(bed, mix(gl_Fog.color.rgb, col, f), a), 1.0);\n"
    "}\n";

/* Sky: gradient, moon glow, pulsing procedural stars,
 * drifting fbm clouds lit by the moon and lightning.
 * cloudOnly = 1: clouds only, translucent (they pass in front of the moon). */
static const char *SKY_VS =
    "#version 120\n"
    "varying vec3 vD;\n"
    "void main() { vD = gl_Vertex.xyz; gl_Position = ftransform(); }\n";
static const char *SKY_FS =
    "#version 120\n"
    "uniform vec3 fogC, zenC, moonD, moonC; uniform float time, flash, cloudOnly, cover; uniform vec2 cloudOff;\n"
    "varying vec3 vD;\n"
    "float h3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }\n"
    "float h2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
    "float n2(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(h2(i), h2(i + vec2(1, 0)), f.x), mix(h2(i + vec2(0, 1)), h2(i + vec2(1, 1)), f.x), f.y); }\n"
    "float fbm(vec2 p) { float s = 0.0, a = 0.5; for (int i = 0; i < 5; i++) { s += a * n2(p); p = p * 2.03 + 17.0; a *= 0.5; } return s; }\n"
    "void main() {\n"
    "  vec3 d = normalize(vD);\n"
    "  float md = max(dot(d, moonD), 0.0);\n"
    "  float dens = 0.0; vec3 cc = vec3(0.0);\n"
    "  if (d.y > 0.0) {\n"
    "    vec2 uv = d.xz / (d.y + 0.15) * 1.2 + cloudOff;\n"     /* carried by the wind */
    "    float c = fbm(uv) * 0.75 + fbm(uv * 3.1 - time * 0.01) * 0.25;\n"
    "    dens = smoothstep(0.42 - 0.3 * cover, 0.78 - 0.3 * cover, c);\n"
    "    dens = mix(dens, 1.0, cover * cover * 0.6) * smoothstep(0.0, 0.25, d.y);\n"
    "    float edge = smoothstep(0.78, 0.42, c);\n"
    "    cc = fogC * 0.55 + moonC * (0.05 + pow(md, 4.0) * 0.55 * (0.5 + edge)) + vec3(flash * 0.9);\n"
    "  }\n"
    "  if (cloudOnly > 0.5) { gl_FragColor = vec4(cc, dens * (0.75 + 0.2 * cover)); return; }\n"
    "  vec3 sky = mix(fogC, zenC, sqrt(clamp(d.y, 0.0, 1.0))) + vec3(flash * 0.35);\n"
    "  sky += moonC * (pow(md, 5.0) * 0.09 + pow(md, 60.0) * 0.30);\n"
    "  vec3 q = d * 160.0, cell = floor(q);\n"
    "  float hs = h3(cell);\n"
    "  if (hs > 0.975) {\n"
    "    float s = 1.0 - smoothstep(0.05, 0.32, length(fract(q) - 0.5));\n"
    "    float tw = 0.55 + 0.45 * sin(time * (1.0 + hs * 4.0) + hs * 90.0);\n"
    "    sky += vec3(0.8, 0.85, 1.0) * s * tw * (hs - 0.975) * 40.0 * smoothstep(0.03, 0.3, d.y) * (1.0 - cover);\n"
    "  }\n"
    "  gl_FragColor = vec4(mix(sky, cc, dens * 0.85), 1.0);\n"
    "}\n";

static GLuint progWorld, progSky, progWater;
static int shadersTried;
static GLint uWorldTex, uWorldUp, uWorldInvV, uWorldTexGen, uWorldUnlit, uWorldTime, uWorldMist, uWorldObj, uWorldHTex, uWorldHMap, uWorldTri, uWorldWet, uWorldSnow, uWorldMistOff, uWorldSway, uWorldEnv, uWorldWind, uWorldPress[NPRESS], uSky[9];
static GLuint hTexId;
static float hMin, hRange;
static GLfloat viewInv[16], viewUp[3];

static void initShaders(void) {
    if (shadersTried) return;
    shadersTried = 1;
    progWorld = glslProgram("world", WORLD_VS, WORLD_FS);
    progSky = glslProgram("sky", SKY_VS, SKY_FS);
    progWater = glslProgram("water", WATER_VS, WATER_FS);
    if (progWorld) {
        uWorldTex = glGetUniformLocation(progWorld, "tex");
        uWorldUp = glGetUniformLocation(progWorld, "upE");
        uWorldInvV = glGetUniformLocation(progWorld, "invV");
        uWorldTexGen = glGetUniformLocation(progWorld, "texGen");
        uWorldUnlit = glGetUniformLocation(progWorld, "unlit");
        uWorldObj = glGetUniformLocation(progWorld, "obj");
        uWorldTri = glGetUniformLocation(progWorld, "tri");
        uWorldHTex = glGetUniformLocation(progWorld, "hTex");
        uWorldHMap = glGetUniformLocation(progWorld, "hMap");
        uWorldTime = glGetUniformLocation(progWorld, "time");
        uWorldMist = glGetUniformLocation(progWorld, "mistK");
        uWorldWet = glGetUniformLocation(progWorld, "wet");
        uWorldSnow = glGetUniformLocation(progWorld, "snow");
        uWorldMistOff = glGetUniformLocation(progWorld, "mistOff");
        uWorldSway = glGetUniformLocation(progWorld, "sway");
        uWorldEnv = glGetUniformLocation(progWorld, "env");
        uWorldWind = glGetUniformLocation(progWorld, "wind");
        for (int k = 0; k < NPRESS; k++) {
            char name[16];
            snprintf(name, sizeof(name), "press[%d]", k);
            uWorldPress[k] = glGetUniformLocation(progWorld, name);
        }
    }
    if (progSky) {
        static const char *nm[9] = {"fogC", "zenC", "moonD", "moonC", "time", "flash", "cloudOnly", "cover", "cloudOff"};
        for (int k = 0; k < 9; k++) uSky[k] = glGetUniformLocation(progSky, nm[k]);
    }
}

/* save the current view (pure, no model): inverse and "up" in eye space */
static void captureView(void) {
    GLfloat m[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    for (int k = 0; k < 16; k++) viewInv[k] = 0;
    for (int r = 0; r < 3; r++)                         /* transposed rotation */
        for (int c = 0; c < 3; c++) viewInv[c * 4 + r] = m[r * 4 + c];
    for (int r = 0; r < 3; r++)
        viewInv[12 + r] = -(m[r * 4 + 0] * m[12] + m[r * 4 + 1] * m[13] + m[r * 4 + 2] * m[14]);
    viewInv[15] = 1;
    viewUp[0] = m[4]; viewUp[1] = m[5]; viewUp[2] = m[6];
}

/* height map as a texture (unit 1): the haze is measured from the ground */
static void uploadHeights(void) {
    static unsigned short buf[HN * HN];
    hMin = 1e9f; float mx = -1e9f;
    for (int j = 0; j < HN; j++)
        for (int i = 0; i < HN; i++) { hMin = fminf(hMin, hgt[j][i]); mx = fmaxf(mx, hgt[j][i]); }
    hRange = fmaxf(mx - hMin, 0.01f);
    for (int j = 0; j < HN; j++)
        for (int i = 0; i < HN; i++)
            buf[j * HN + i] = (unsigned short)((hgt[j][i] - hMin) / hRange * 65535.0f + 0.5f);
    if (!hTexId) glGenTextures(1, &hTexId);
    glBindTexture(GL_TEXTURE_2D, hTexId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE16, HN, HN, 0, GL_LUMINANCE, GL_UNSIGNED_SHORT, buf);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

/* World shader for other objects too. mode 0 world, 1 texture
 * coordinates from glTexGen OBJECT_LINEAR (monsters), 2 untextured object
 * (weapons, hands, wraith): no patches, specular from the material.
 * Returns 0 if not available. */
int worldShaderBegin(int mode) {
    if (!progWorld || !cfg.shaders) return 0;
    int texGen = mode == 1;
    glUseProgram(progWorld);
    glUniform1i(uWorldTex, 0);
    glUniform1i(uWorldHTex, 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hTexId);
    glActiveTexture(GL_TEXTURE0);
    if (mode == 2) glBindTexture(GL_TEXTURE_2D, texGet("white"));
    glUniform1f(uWorldObj, mode == 2 ? 1.0f : 0.0f);
    glUniform1f(uWorldTri, 0);
    /* texel i ↔ world i - HM, texel center at (i + 0.5) / HN */
    glUniform4f(uWorldHMap, HM + 0.5f, 1.0f / HN, hRange, hMin);
    glUniform3f(uWorldUp, viewUp[0], viewUp[1], viewUp[2]);
    glUniformMatrix4fv(uWorldInvV, 1, GL_FALSE, viewInv);
    glUniform1f(uWorldTexGen, texGen ? 1.0f : 0.0f);
    glUniform1f(uWorldUnlit, 0);
    glUniform1f(uWorldTime, wt);
    glUniform1f(uWorldMist, cfg.fog ? 0.35f + 0.55f * wx.fog + 0.15f * wx.rain : 0);
    glUniform2f(uWorldMistOff, wx.mistX, wx.mistZ);
    glUniform1f(uWorldWet, mode == 0 ? wx.wet : 0);           /* world only: monsters stay dry */
    glUniform1f(uWorldSnow, mode == 0 ? wx.snowCover : 0);
    glUniform1f(uWorldSway, 0);
    glUniform1f(uWorldEnv, 0);
    return 1;
}
/* after worldShaderBegin(1): the caller gives texture coordinates instead of the object planes */
void worldShaderTexcoords(void) { if (progWorld) glUniform1f(uWorldTexGen, 0); }
void worldShaderUnlit(int mode) { if (progWorld) glUniform1f(uWorldUnlit, (float)mode); }
/* detail texture in object space (weapons): tex 0 = none; rep = repeats per meter */
void worldShaderDetail(GLuint tex, float rep) {
    if (!progWorld) return;
    glBindTexture(GL_TEXTURE_2D, tex ? tex : texGet("white"));
    glUniform1f(uWorldTri, tex ? rep : 0.0f);
}
/* how much the object mirrors its surroundings, 0 = not at all */
void worldShaderEnv(float k) { if (progWorld) glUniform1f(uWorldEnv, k); }
void worldShaderEnd(void) { if (progWorld) glUseProgram(0); }

/* additive + fog: fog would add its color → black */
static void fogAdditive(int on) {
    const LvP *P = lp();
    GLfloat black[4] = {0, 0, 0, 1};
    GLfloat fc[4] = {P->fog[0] + flashLv * 0.25f, P->fog[1] + flashLv * 0.25f,
                     P->fog[2] + flashLv * 0.3f, 1};
    glFogfv(GL_FOG_COLOR, on ? black : fc);
}

/* ------------------------------------------------------------------ */
/* SKY                                                                 */

void drawSky(void) {
    const LvP *P = lp();
    fogAdditive(0);
    glFogf(GL_FOG_START, 3);
    glFogf(GL_FOG_END, P->fogEnd + flashLv * 20);

    glPushMatrix();
    glTranslatef(playerX, camY, playerZ);
    glDisable(GL_FOG);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glShadeModel(GL_SMOOTH);

    /* dome: fog at the horizon → blue-black at the zenith */
    float fl = flashLv * 0.35f;
    initShaders();
    if (progSky && cfg.shaders) {
        V3 md = vnorm(v3(MOON[0], MOON[1], MOON[2]));
        glUseProgram(progSky);
        glUniform3f(uSky[0], P->fog[0], P->fog[1], P->fog[2]);
        glUniform3f(uSky[1], P->zen[0], P->zen[1], P->zen[2]);
        glUniform3f(uSky[2], md.x, md.y, md.z);
        glUniform3f(uSky[3], P->moon[0], P->moon[1], P->moon[2]);
        glUniform1f(uSky[4], wt);
        glUniform1f(uSky[5], flashLv);
        glUniform1f(uSky[6], 0);
        glUniform1f(uSky[7], wx.cover);
        glUniform2f(uSky[8], wx.cloudX, wx.cloudZ);
    }
    for (int a = -2; a < 8; a++) {
        glBegin(GL_QUAD_STRIP);
        for (int b = 0; b <= 16; b++)
            for (int s = 1; s >= 0; s--) {
                float el = (a + s) * (3.14159265f / 16), az = b * 6.2831853f / 16;
                float t = el < 0 ? 0 : sinf(el);
                t = sqrtf(t);
                glColor3f(P->fog[0] + (P->zen[0] - P->fog[0]) * t + fl,
                          P->fog[1] + (P->zen[1] - P->fog[1]) * t + fl,
                          P->fog[2] + (P->zen[2] - P->fog[2]) * t + fl * 1.2f);
                glVertex3f(cosf(el) * cosf(az) * 60, sinf(el) * 60, cosf(el) * sinf(az) * 60);
            }
        glEnd();
    }

    if (progSky) glUseProgram(0);

    /* stars (with the shader they are in the sky itself) */
    if (!progSky || !cfg.shaders) {
    glPointSize(1.6f);
    glBegin(GL_POINTS);
    for (int k = 0; k < 260; k++) {
        float az = hash2(k, 1, 3) * 6.2831853f, el = 0.15f + hash2(k, 2, 3) * 1.35f;
        float tw = 0.4f + 0.6f * fabsf(sinf(wt * (1 + hash2(k, 3, 3) * 3) + k));
        float b = (0.3f + 0.7f * hash2(k, 4, 3)) * tw;
        glColor3f(b * 0.8f, b * 0.85f, b);
        glVertex3f(cosf(el) * cosf(az) * 58, sinf(el) * 58, cosf(el) * sinf(az) * 58);
    }
    glEnd();
    }

    /* moon + halo; screen position for the post-processing rays */
    {
        V3 m0 = vscl(vnorm(v3(MOON[0], MOON[1], MOON[2])), 55);
        GLfloat mv[16], pr[16], e[4], c[4];
        glGetFloatv(GL_MODELVIEW_MATRIX, mv);
        glGetFloatv(GL_PROJECTION_MATRIX, pr);
        for (int r = 0; r < 4; r++) e[r] = mv[r] * m0.x + mv[4 + r] * m0.y + mv[8 + r] * m0.z + mv[12 + r];
        for (int r = 0; r < 4; r++) c[r] = pr[r] * e[0] + pr[4 + r] * e[1] + pr[8 + r] * e[2] + pr[12 + r] * e[3];
        moonVis = 0;
        if (c[3] > 0.01f) {
            moonSX = 0.5f + 0.5f * c[0] / c[3];
            moonSY = 0.5f + 0.5f * c[1] / c[3];
            float ex = fmaxf(fabsf(moonSX - 0.5f) - 0.5f, 0), ey = fmaxf(fabsf(moonSY - 0.5f) - 0.5f, 0);
            moonVis = fmaxf(0, 1 - (ex + ey) * 3) * (1 - 0.85f * wx.cover);   /* fades out leaving the screen or among clouds */
        }
    }
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    V3 md = vnorm(v3(MOON[0], MOON[1], MOON[2]));
    V3 mu = vnorm(vcross(md, v3(0, 1, 0))), mv = vcross(mu, md);
    V3 c = vscl(md, 55);
    for (int pass = 0; pass < 2; pass++) {
        float sz = pass ? 4.5f : 16.0f;
        if (pass == 0) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glBindTexture(GL_TEXTURE_2D, texGet("mist"));
            glColor4f(P->moon[0] * 0.5f, P->moon[1] * 0.5f, P->moon[2] * 0.5f, 0.6f * (1 - 0.7f * wx.cover));
        } else {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBindTexture(GL_TEXTURE_2D, texGet("moon"));
            glColor4f(0.74f, 0.76f, 0.72f, 1);   /* below the glow threshold: craters readable */
        }
        glBegin(GL_QUADS);
        for (int k = 0; k < 4; k++) {
            float su = (k == 1 || k == 2) ? 1 : -1, sv = (k >= 2) ? 1 : -1;
            glTexCoord2f(su * 0.5f + 0.5f, sv * 0.5f + 0.5f);
            V3 p = vadd(c, vadd(vscl(mu, su * sz), vscl(mv, sv * sz)));
            glVertex3f(p.x, p.y, p.z);
        }
        glEnd();
    }

    /* drifting clouds, lit by lightning */
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (progSky && cfg.shaders) {        /* procedural clouds in front of the moon */
        glDisable(GL_TEXTURE_2D);
        glUseProgram(progSky);
        glUniform1f(uSky[6], 1);
        for (int a = 0; a < 6; a++) {
            glBegin(GL_QUAD_STRIP);
            for (int b = 0; b <= 16; b++)
                for (int s = 1; s >= 0; s--) {
                    float el = (a + s) * (3.14159265f / 16), az = b * 6.2831853f / 16;
                    glVertex3f(cosf(el) * cosf(az) * 50, sinf(el) * 50, cosf(el) * sinf(az) * 50);
                }
            glEnd();
        }
        glUseProgram(0);
    } else {
    glBindTexture(GL_TEXTURE_2D, texGet("clouds"));
    float off = wt * 0.004f, cb = 0.35f + flashLv * 1.5f;
    for (int a = 0; a < 3; a++) {
        glBegin(GL_QUAD_STRIP);
        for (int b = 0; b <= 24; b++)
            for (int s = 0; s < 2; s++) {
                float r = (a + s) * 30.0f, az = b * 6.2831853f / 24;
                float x = cosf(az) * r, z = sinf(az) * r;
                float al = (a + s) == 3 ? 0 : 0.85f * (1 - (a + s) / 3.0f);
                glColor4f(cb * 0.8f, cb * 0.85f, cb, al);
                glTexCoord2f((x + playerX) / 70.0f + off, (z + playerZ) / 70.0f + off * 0.5f);
                glVertex3f(x, 22.0f - (a + s) * 5.0f, z);
            }
        glEnd();
    }
    }
    /* bolt: broken line from the clouds to the horizon, while the flash lasts */
    if (boltT > 0) {
        glDisable(GL_TEXTURE_2D);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        for (int pass = 0; pass < 2; pass++) {
            glLineWidth(pass ? 1.5f : 5.0f);
            glColor4f(0.75f, 0.82f, 1.0f, (pass ? 1.0f : 0.25f) * fminf(1, boltT * 6) * (0.5f + 0.5f * flashLv));
            glBegin(GL_LINE_STRIP);
            for (int k = 0; k < NBOLT; k++) glVertex3f(bolt[k][0], bolt[k][1], bolt[k][2]);
            glEnd();
        }
        glLineWidth(1);
        glEnable(GL_TEXTURE_2D);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FOG);
    glPopMatrix();
    glColor4f(1, 1, 1, 1);
}

/* ------------------------------------------------------------------ */
/* WORLD                                                               */

static void billboardQuad(float x, float y, float z, float w, float h) {
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    glTexCoord2f(0, 1); glVertex3f(x - rx * w, y - h, z - rz * w);
    glTexCoord2f(1, 1); glVertex3f(x + rx * w, y - h, z + rz * w);
    glTexCoord2f(1, 0); glVertex3f(x + rx * w, y + h, z + rz * w);
    glTexCoord2f(0, 0); glVertex3f(x - rx * w, y + h, z - rz * w);
}

static void drawGates(void) {
    for (int k = 0; k < ndoor; k++) {
        Door *d = &doors[k];
        int i = (int)(d->x / T), j = (int)(d->z / T);
        int alongX = cellChar(i - 1, j) == 'C' || cellChar(i + 1, j) == 'C';
        float g = groundH(d->x, d->z), lift = d->open * 2.8f;
        glPushMatrix();
        glTranslatef(d->x, g + lift, d->z);
        if (!alongX) glRotatef(90, 0, 1, 0);
        glCallList(L_gate);                             /* props/gate.obj: spiked bars and crossbars */
        glPopMatrix();
    }
}

static void drawPortal(void) {
    float g = groundH(portalX, portalZ);
    float t = wt;
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    fogAdditive(1);
    glShadeModel(GL_SMOOTH);
    float on = portalOpen ? 1.0f : 0.25f;
    float r0 = portalOpen ? 0.3f : 1.0f, g0 = portalOpen ? 1.0f : 0.25f, b0 = portalOpen ? 0.7f : 0.2f;
    /* rune circle on the ground */
    glBegin(GL_QUAD_STRIP);
    for (int k = 0; k <= 48; k++) {
        float a = k * 6.2831853f / 48;
        float al = on * (0.5f + 0.5f * sinf(a * 12 + t * 3));
        glColor4f(r0, g0, b0, al);
        glVertex3f(portalX + cosf(a) * 2.2f, g + 0.06f, portalZ + sinf(a) * 2.2f);
        glColor4f(r0, g0, b0, 0);
        glVertex3f(portalX + cosf(a) * 2.7f, g + 0.06f, portalZ + sinf(a) * 2.7f);
    }
    glEnd();
    if (portalOpen) {
        /* vertical vortex facing the camera */
        float rx = cosf(playerYaw), rz = -sinf(playerYaw), cy = g + 1.7f;
        for (int ring = 0; ring < 6; ring++) {
            float ra = ring * 0.25f, rb = (ring + 1) * 0.25f;
            glBegin(GL_QUAD_STRIP);
            for (int k = 0; k <= 48; k++) {
                float a = k * 6.2831853f / 48;
                for (int s = 0; s < 2; s++) {
                    float r = s ? rb : ra;
                    float sp = 0.5f + 0.5f * sinf(a * 5 - t * 4 + r * 9);
                    float al = (1 - r / 1.5f) * (0.25f + 0.75f * sp);
                    glColor4f(0.3f + sp * 0.4f, 1.0f, 0.75f, al * 0.8f);
                    glVertex3f(portalX + rx * cosf(a) * r, cy + sinf(a) * r * 1.3f,
                               portalZ + rz * cosf(a) * r);
                }
            }
            glEnd();
        }
        /* column of light */
        glBegin(GL_QUADS);
        glColor4f(0.3f, 1.0f, 0.7f, 0.25f);
        glVertex3f(portalX - rx * 0.8f, g, portalZ - rz * 0.8f);
        glVertex3f(portalX + rx * 0.8f, g, portalZ + rz * 0.8f);
        glColor4f(0.3f, 1.0f, 0.7f, 0);
        glVertex3f(portalX + rx * 0.3f, g + 14, portalZ + rz * 0.3f);
        glVertex3f(portalX - rx * 0.3f, g + 14, portalZ - rz * 0.3f);
        glEnd();
    }
    fogAdditive(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
}

static void drawFlames(void) {
    const LvP *P = lp();
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    fogAdditive(1);
    glBindTexture(GL_TEXTURE_2D, texGet("mist"));
    glBegin(GL_QUADS);
    for (int k = 0; k < nprop; k++) {
        Prop *p = &props[k];
        if (p->type != PR_LANTERN) continue;
        float f = lanternFlick(p), y = groundH(p->x, p->z) + 2.22f;
        glColor4f(P->lant[0], P->lant[1], P->lant[2], 0.30f * f);
        billboardQuad(p->x, y, p->z, 2.6f, 2.6f);              /* wide halo */
        glColor4f(P->lant[0] * 1.2f, P->lant[1], P->lant[2] * 0.8f, 0.75f * f);
        billboardQuad(p->x, y, p->z, 0.7f, 0.7f);              /* lit glass */
        glColor4f(1.0f, 0.97f, 0.85f, 1.0f);
        billboardQuad(p->x, y, p->z, 0.22f, 0.30f * f);        /* flame */
        billboardQuad(p->x, y, p->z, 0.12f, 0.20f * f);        /* core: saturates, drives the bloom */
    }
    glEnd();
    fogAdditive(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
}

static int mirrorPass;                          /* 1 while drawing the reflection in water */

/* on a slope a tree stands on the lowest ground under its foot, or its downhill side hangs in the air */
static float footH(float x, float z, float r) {
    float h = groundH(x, z);
    for (int k = 0; k < 4; k++)
        h = fminf(h, groundH(x + (k < 2 ? r : 0) * (k & 1 ? -1 : 1), z + (k < 2 ? 0 : r) * (k & 1 ? -1 : 1)));
    return h;
}

/* chunks within the fog and not behind the camera */
static void drawPlants(float viewCos, float viewSin) {
    if (progWorld && cfg.shaders) {
        glUniform1f(uWorldSway, 1);
        glUniform2f(uWorldWind, wx.windX, wx.windZ);
        for (int k = 0; k < NPRESS; k++) glUniform4f(uWorldPress[k], press[k].x, press[k].z, press[k].r, press[k].k);
    }
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw), R = CHUNK * T * 0.71f, far = lp()->fogEnd + R;
    glEnable(GL_ALPHA_TEST);                     /* the outline of the leaves is in the texture */
    glAlphaFunc(GL_GREATER, 0.4f);
    for (int cy = 0; cy < NCHUNK; cy++)
        for (int cx = 0; cx < NCHUNK; cx++) {
            float dx = (cx * CHUNK - 1 + CHUNK * 0.5f) * T - playerX, dz = (cy * CHUNK - 1 + CHUNK * 0.5f) * T - playerZ;
            float d2 = dx * dx + dz * dz;
            if (d2 > far * far) continue;                              /* lost in the fog */
            if (d2 > R * R && fabsf(dx * fz - dz * fx) * viewCos - (dx * fx + dz * fz) * viewSin > R) continue;
            glCallList(plantList[cy][cx][1]);
            if (!mirrorPass) glCallList(plantList[cy][cx][0]);       /* far from water: not reflected in it */
        }
    glDisable(GL_ALPHA_TEST);
    if (progWorld && cfg.shaders) glUniform1f(uWorldSway, 0);
}

void drawWorld(void) {
    setupLights();
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_TEXTURE_2D);
    glColor3f(1, 1, 1);
    initShaders();
    captureView();
    worldShaderBegin(0);

    glCallList(terrList);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glCallList(decorList);
    glCallList(shoreList);
    if (!mirrorPass) glCallList(grassList);      /* far from water: expensive and not reflected in it */
    glDisable(GL_ALPHA_TEST);

    /* half horizontal angle in view (the screen corners
     * widen looking up or down) */
    float tv = viewTan, hf = atan2f(tv * screenW / screenH, cosf(pitch) - tv * fabsf(sinf(pitch)));
    float ch = cosf(hf), sh = sinf(hf);
    drawPlants(ch, sh);
    /* looking down you only see nearby: distance at which the highest ray
     * (a screen corner) drops below the base of the trees, or in the
     * reflection passes above their top */
    float dn = sinf(pitch) - tv * cosf(pitch), fw = cosf(pitch) + tv * sinf(pitch), lat = tv * screenW / screenH;
    float near2 = dn > 0.05f ? (mirrorPass ? 22 : 6) * sqrtf(fw * fw + lat * lat) / dn + 8 : 1e6f;
    near2 *= near2;

    /* trees: sway in the wind, culled if out of view or beyond the fog */
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw), far2 = (lp()->fogEnd + 8) * (lp()->fogEnd + 8);
    glEnable(GL_ALPHA_TEST);                     /* foliage is cut out; low threshold: mipmaps thin it far away */
    glAlphaFunc(GL_GREATER, 0.3f);
    for (int k = 0; k < nprop; k++) {
        Prop *p = &props[k];
        if (p->type != PR_PINE && p->type != PR_DEAD) continue;
        float dx = p->x - playerX, dz = p->z - playerZ, d2 = dx * dx + dz * dz;
        if (d2 > far2 || d2 > near2) continue;
        if (d2 > 64 && hf < 1.5f && fabsf(dx * fz - dz * fx) * ch - (dx * fx + dz * fz) * sh > 6 * p->s) continue;
        glPushMatrix();
        glTranslatef(p->x, footH(p->x, p->z, 0.7f * p->s), p->z);
        /* they bend downwind and sway more with gusts */
        float lean = wx.windS * 0.25f + sinf(wt * (0.7f + wx.windS * 0.12f) + p->x * 0.3f + p->z * 0.2f)
                                        * (0.6f + wx.windS * 0.25f);
        glRotatef(lean, wx.windZ + 1e-4f, 0, -wx.windX);
        glRotatef(p->rot, 0, 1, 0);
        glScalef(p->s, p->s, p->s);
        glCallList(p->type == PR_PINE ? L_pine[p->var] : L_dead[p->var]);
        glPopMatrix();
    }
    glDisable(GL_ALPHA_TEST);
    drawGates();
    if (progWorld) glUseProgram(0);

    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_LIGHTING);
    drawFlames();
    drawPortal();
    glShadeModel(GL_FLAT);
    glColor4f(1, 1, 1, 1);
}

/* ---- reflection ----
 * The forest redrawn upside down around the nearest water level,
 * at half resolution in the back buffer, then copied into a texture. */
static GLuint reflTex;
static float reflY = -1e9f;                     /* level reflected in this frame */

/* nearest water level that can be in view, -1e9 = none */
static void drawMist(void);
static void drawGlow(void);
static void drawBits(void);
static float visibleWater(void) {
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw), far = lp()->fogEnd + T, best = far * far, y = -1e9f;
    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++) {
            if (levelMap[j][i] != '~') continue;
            float dx = (i + 0.5f) * T - playerX, dz = (j + 0.5f) * T - playerZ, d2 = dx * dx + dz * dz;
            if (d2 >= best || dx * fx + dz * fz < 0.3f * sqrtf(d2) - 2 * T) continue;
            best = d2; y = watL[j * 4 + 2 + HM][i * 4 + 2 + HM];
        }
    return y;
}

void drawReflection(int w, int h) {
    static int tw, th;
    reflY = -1e9f;
    if (!hasWater || !progWater || !cfg.shaders || !cfg.reflections) return;
    float y = visibleWater();
    if (y < -1e8f || camY < y) return;
    reflY = y;
    int rw = w / 2 > 1 ? w / 2 : 1, rh = h / 2 > 1 ? h / 2 : 1;

    glViewport(0, 0, rw, rh);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glTranslatef(0, 2 * y, 0);
    glScalef(1, -1, 1);
    /* oblique near plane (Lengyel): cuts everything below the water */
    GLfloat m[16], p[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    glGetFloatv(GL_PROJECTION_MATRIX, p);
    float c[4] = {m[4], m[5], m[6], 0};
    c[3] = -(y - 0.02f) - (c[0] * m[12] + c[1] * m[13] + c[2] * m[14]);
    float qx = ((c[0] > 0) - (c[0] < 0) + p[8]) / p[0], qy = ((c[1] > 0) - (c[1] < 0) + p[9]) / p[5];
    float k = 2 / (c[0] * qx + c[1] * qy - c[2] + c[3] * (1 + p[10]) / p[14]);
    p[2] = c[0] * k; p[6] = c[1] * k; p[10] = c[2] * k + 1; p[14] = c[3] * k;
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadMatrixf(p);
    glMatrixMode(GL_MODELVIEW);

    float cy = camY;
    camY = 2 * y - cy;                          /* the sky is centered on the eye, mirrored here */
    drawSky();
    camY = cy;
    mirrorPass = 1;
    drawWorld();
    mirrorPass = 0;
    drawPickups();
    drawMons();
    if (pitch > 0.35f) drawPlayerBody(1);       /* the reflection is almost under your feet: before that it is out of view */
    drawGhosts();
    drawMist();
    drawGlow();
    drawBits();

    texFit(&reflTex, &tw, &th, rw, rh);
    glBindTexture(GL_TEXTURE_2D, reflTex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, rw, rh);
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glViewport(0, 0, w, h);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void drawWater(void) {
    if (!waterList) return;
    const LvP *P = lp();
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (progWater && cfg.shaders) {
        glUseProgram(progWater);
        /* refraction: copy of what is drawn so far, sampled with an offset.
         * shortcut: whatever stands in front of the water can smear into the
         * ripples; needs a depth copy if it shows. */
        static GLuint bedTex;
        static int bw, bh;
        GLint vp[4];
        glGetIntegerv(GL_VIEWPORT, vp);
        glActiveTexture(GL_TEXTURE2);
        texFit(&bedTex, &bw, &bh, vp[2], vp[3]);
        glBindTexture(GL_TEXTURE_2D, bedTex);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, vp[0], vp[1], vp[2], vp[3]);
#define UW(n) glGetUniformLocation(progWater, n)
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hTexId);
        glUniform1i(UW("hTex"), 0);
        glUniform1i(UW("rTex"), 1);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, reflTex ? reflTex : hTexId);   /* never empty: the driver complains */
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(UW("bTex"), 2);
        glUniform2f(UW("scr"), (float)vp[2], (float)vp[3]);
        glUniform1f(UW("planeY"), reflY);
        glUniform4f(UW("hMap"), HM + 0.5f, 1.0f / HN, hRange, hMin);
        glUniform3f(UW("eye"), viewInv[12], viewInv[13], viewInv[14]);
        glUniform3f(UW("zenC"), P->zen[0], P->zen[1], P->zen[2]);
        glUniform3f(UW("moonD"), MOON[0], MOON[1], MOON[2]);
        glUniform1f(UW("time"), wt);
        glUniform1f(UW("rain"), wx.rain);
#undef UW
    }
    glColor4f(P->fog[0] * 0.6f, P->fog[1] * 0.7f, P->fog[2] * 0.8f, 0.7f);   /* without shader: dark veil */
    glCallList(waterList);
    if (progWater) glUseProgram(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
}

/* ------------------------------------------------------------------ */
/* PARTICLES                                                           */

typedef struct { float x, y, z, vx, vy, vz, life, max, size; int kind; } Part;
#define MAXPART 512
static Part parts[MAXPART];
static int npart;

void fxBurst(int kind, float x, float y, float z, int n) {
    for (int k = 0; k < n && npart < MAXPART; k++) {
        Part *p = &parts[npart++];
        p->kind = kind; p->x = x; p->y = y; p->z = z;
        float a = rndf() * 6.2831853f, s = rndf();
        switch (kind) {
        case FX_ICHOR: p->vx = cosf(a) * 2.5f * s; p->vz = sinf(a) * 2.5f * s;
                       p->vy = 1 + rndf() * 2.5f; p->max = 0.7f; p->size = 0.06f + rndf() * 0.05f; break;
        case FX_SOUL:  p->vx = cosf(a) * 0.6f * s; p->vz = sinf(a) * 0.6f * s;
                       p->vy = 0.8f + rndf() * 1.6f; p->max = 1.2f + rndf(); p->size = 0.2f + rndf() * 0.25f;
                       p->y += rndf() * 1.6f; break;
        case FX_DIRT:  p->vx = cosf(a) * 2.0f * s; p->vz = sinf(a) * 2.0f * s;
                       p->vy = 2 + rndf() * 3; p->max = 1.0f; p->size = 0.06f + rndf() * 0.08f; break;
        case FX_SPLASH: p->vx = cosf(a) * 1.4f * s; p->vz = sinf(a) * 1.4f * s;
                       p->vy = 1 + rndf() * 1.5f; p->max = 0.4f; p->size = 0.02f + rndf() * 0.025f; break;
        default:       p->vx = cosf(a) * 1.5f * s; p->vz = sinf(a) * 1.5f * s;
                       p->vy = rndf() * 2; p->max = 0.35f; p->size = 0.05f; break;
        }
        p->life = p->max;
    }
}

/* ambient: low fog, fireflies, leaves; weather: drops and flakes in a
 * 2*WXR box around the player that wraps at the sides (the wind
 * does not empty it). Only as many as the intensity asks are moved and drawn. */
#define NMIST 60
#define NFLY 50
#define NLEAF 40
#define NRAIN 1400
#define NSNOW 1600
#define WXR 14.0f
static float mist[NMIST][3], fly[NFLY][4], leaf[NLEAF][4], drop[NRAIN][3], flake[NSNOW][3];
static int ambInit;

static void wrapBox(float *p) {
    if (p[0] - playerX > WXR) p[0] -= 2 * WXR; else if (p[0] - playerX < -WXR) p[0] += 2 * WXR;
    if (p[2] - playerZ > WXR) p[2] -= 2 * WXR; else if (p[2] - playerZ < -WXR) p[2] += 2 * WXR;
}
static void dropTop(float *p) {
    p[0] = playerX + (rndf() * 2 - 1) * WXR; p[2] = playerZ + (rndf() * 2 - 1) * WXR;
    p[1] = camY + 4 + rndf() * 9;
}
/* footprints in the snow: ring buffer of prints that fill with falling snow
 * (in 2 minutes, sooner if snowing hard) and vanish with the thaw */

void footprint(float x, float z, float fx, float fz, int side, float size, int paw) {
    float l = sqrtf(fx * fx + fz * fz), o = (side ? 1 : -1) * (paw == 2 ? 0.03f : paw ? 0.08f : 0.11f) * size;
    if (wx.snowCover < 0.2f || l < 1e-4f || waterDepth(x, z) > 0) return;
    fx /= l; fz /= l;
    int k = printNext++ % NPRINT;
    prints[k].x = x - fz * o; prints[k].z = z + fx * o;
    prints[k].fx = fx; prints[k].fz = fz; prints[k].s = size; prints[k].age = 0; prints[k].paw = paw;
}

static void printQuad(float x, float z, float fx, float fz, float w, float l) {
    static const float U[4] = {-1, 1, 1, -1}, V[4] = {-1, -1, 1, 1};
    for (int c = 0; c < 4; c++) {
        float px = x + fx * l * U[c] + fz * w * V[c], pz = z + fz * l * U[c] - fx * w * V[c];
        glTexCoord2f(U[c] * 0.5f + 0.5f, V[c] * 0.5f + 0.5f);
        glVertex3f(px, groundH(px, pz) + 0.01f, pz);
    }
}

/* darken the snow below (dst * (1 - alpha)): sole and heel, two soft patches */
static void drawPrints(void) {
    if (wx.snowCover < 0.05f) return;
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texGet("mist"));
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1, -2);
    glBegin(GL_QUADS);
    for (int k = 0; k < NPRINT; k++) {
        float s = prints[k].s, fx = prints[k].fx, fz = prints[k].fz, x = prints[k].x, z = prints[k].z;
        float dx = x - playerX, dz = z - playerZ, d = sqrtf(dx * dx + dz * dz);
        float a = (1 - prints[k].age / 120) * wx.snowCover * fminf(1, (30 - d) / 8) * 0.8f;
        if (s <= 0 || a <= 0) continue;
        glColor4f(1, 1, 1, a);
        if (prints[k].paw == 2) {                  /* bird: three thin toes fanned out and one behind */
            for (int t = -1; t <= 2; t++) {
                float an = t == 2 ? 3.14159265f : t * 0.45f, c = cosf(an), sn = sinf(an);
                float ux = fx * c + fz * sn, uz = fz * c - fx * sn, l = (t == 2 ? 0.022f : t ? 0.03f : 0.036f) * s;
                printQuad(x + ux * l, z + uz * l, ux, uz, 0.007f * s, l);
            }
            continue;
        }
        if (prints[k].paw) {                       /* paw: pad and four toes in an arc */
            printQuad(x, z, fx, fz, 0.05f * s, 0.045f * s);
            for (int t = 0; t < 4; t++) {
                float lat = (t - 1.5f) * 0.032f * s, fw = (0.065f - fabsf(t - 1.5f) * 0.012f) * s;
                printQuad(x + fx * fw + fz * lat, z + fz * fw - fx * lat, fx, fz, 0.02f * s, 0.024f * s);
            }
            continue;
        }
        printQuad(x + fx * 0.05f * s, z + fz * 0.05f * s, fx, fz, 0.10f * s, 0.16f * s);
        printQuad(x - fx * 0.13f * s, z - fz * 0.13f * s, fx, fz, 0.08f * s, 0.09f * s);
    }
    glEnd();
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glEnable(GL_FOG);
    glColor4f(1, 1, 1, 1);
}

static int nMist(void) { return (int)(NMIST * (0.35f + 0.65f * wx.fog)); }

static void respawnAround(float *p, float rad, float y0, float y1) {
    float a = rndf() * 6.2831853f, r = sqrtf(rndf()) * rad;
    p[0] = playerX + cosf(a) * r; p[2] = playerZ + sinf(a) * r;
    p[1] = groundH(p[0], p[2]) + y0 + rndf() * (y1 - y0);
}

/* murmur: volume from the nearest stream cell, direction from the average
 * of those around. Ponds are still and silent. */
static void updateStream(void) {
    float best = 1e9f, sw = 0, sp = 0, rx = cosf(playerYaw), rz = -sinf(playerYaw);
    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++) {
            if (watF[j][i][0] == 0 && watF[j][i][1] == 0) continue;
            float dx = (i + 0.5f) * T - playerX, dz = (j + 0.5f) * T - playerZ, d2 = dx * dx + dz * dz;
            float w = 1 / (4 + d2);
            best = fminf(best, d2);
            sw += w; sp += w * (dx * rx + dz * rz) / sqrtf(d2 + 4);
        }
    float v = fmaxf(0, 1 - sqrtf(best) / 24);
    streamVol = v * v;
    streamPan = sw > 0 ? 0.85f * sp / sw : 0;
}

/* how enclosed by stones you are: 16 rays up to 10 m, share that hits
 * ruins or closed gates (thick forest does not echo) */
static float roomAround(void) {
    int hit = 0;
    for (int r = 0; r < 16; r++)
        for (float d = 0.5f; d < 10; d += 0.5f) {
            int i = (int)floorf((playerX + cosf(r * 0.3926991f) * d) / T), j = (int)floorf((playerZ + sinf(r * 0.3926991f) * d) / T);
            if (cellWall(i, j)) { hit += cellChar(i, j) != '#'; break; }
        }
    return hit / 16.0f;
}

/* who treads on the plants: each step leaves a press that fades, so they spring back behind */
static void tread(float x, float z, float r) {
    int best = -1;
    for (int k = 0; k < NPRESS; k++) {
        float dx = press[k].x - x, dz = press[k].z - z;
        if (press[k].k > 0 && dx * dx + dz * dz < 0.45f * 0.45f) { press[k].on = 1; return; }
        if (!press[k].on && (best < 0 || press[k].k < press[best].k)) best = k;
    }
    if (best >= 0) { press[best].x = x; press[best].z = z; press[best].r = r; press[best].k = 0.01f; press[best].on = 1; }
}

static void updatePress(float dt) {
    for (int k = 0; k < NPRESS; k++) press[k].on = 0;
    if (playerBody.y - groundH(playerX, playerZ) < 0.5f) tread(playerX, playerZ, 1.2f);
    for (int k = 0; k < nmon; k++) {
        const Mon *m = &mons[k];
        float dx = m->x - playerX, dz = m->z - playerZ;
        if (m->rise < 0.5f && dx * dx + dz * dz < 20 * 20 && m->y - groundH(m->x, m->z) < 0.3f) tread(m->x, m->z, 1.1f);
    }
    for (int k = 0; k < NPRESS; k++)
        press[k].k = press[k].on ? fminf(1, press[k].k + dt * 7) : fmaxf(0, press[k].k - dt / 1.4f);
}

void updateFx(float dt) {
    wt += dt;
    updatePress(dt);
    updateStream();
    weatherUpdate(dt);
    windVol = fminf(1, wx.windS / 10);
    rainVol = wx.rain;
    roomVol = roomAround();
    /* lightning with storms (some far off even in rain): flickering
     * flash, thunder delayed by distance (sound travels 340 m/s) */
    strikeT -= dt * (wx.storm + wx.rain * 0.15f);
    if (strikeT <= 0) {
        strikeT = 5 + rndf() * 12;
        float nearK = rndf() * wx.storm;
        flashLv = 0.35f + 0.65f * nearK;
        thunderT = 0.3f + (1 - nearK) * 4;
        thunderVol = 0.3f + 0.7f * nearK;
        if (nearK > 0.35f) {                       /* close: the bolt is visible */
            float a = rndf() * 6.2831853f, el = 0.55f, x = 0;
            boltT = 0.35f;
            for (int k = 0; k < NBOLT; k++) {
                float t = (float)k / (NBOLT - 1), e = el * (1 - t) - 0.03f;
                x += (rndf() - 0.5f) * 0.09f;
                bolt[k][0] = cosf(e) * cosf(a + x) * 48;
                bolt[k][1] = sinf(e) * 48;
                bolt[k][2] = cosf(e) * sinf(a + x) * 48;
            }
        }
    }
    if (boltT > 0) boltT -= dt;
    for (int k = 0; k < NPRINT; k++) prints[k].age += dt * (1 + 4 * wx.snow);

    /* breath condensing in the cold: a puff at each exhale, more
     * frequent when sprinting or out of breath. The dead do not breathe. */
    static float breathT = 1;
    float cold = fmaxf(wx.snow, wx.snowCover);
    if (state == ST_PLAY && cold > 0.15f && (breathT -= dt) <= 0) {
        breathT = sprinting ? 1.1f : 3.2f - 1.8f * (1 - stamina);
        float cp = cosf(pitch), fx = -sinf(playerYaw) * cp, fz = -cosf(playerYaw) * cp, fy = -sinf(pitch);
        for (int k = 0; k < 10 && npart < MAXPART; k++) {
            Part *p = &parts[npart++];
            float s = 0.4f + rndf() * 0.5f;
            p->kind = FX_BREATH;
            p->x = playerX + fx * 0.3f; p->y = camY - 0.12f + fy * 0.3f; p->z = playerZ + fz * 0.3f;
            p->vx = fx * (s + speedNow * 0.8f) + (rndf() - 0.5f) * 0.15f;
            p->vy = fy * s + rndf() * 0.05f;
            p->vz = fz * (s + speedNow * 0.8f) + (rndf() - 0.5f) * 0.15f;
            p->max = p->life = (1.2f + rndf() * 0.6f) * (0.5f + 0.5f * cold);
            p->size = 0.07f + rndf() * 0.04f;
        }
    }
    if (flashLv > 0) {
        flashLv -= dt * 1.6f;
        if (flashLv < 0) flashLv = 0;
    }
    if (thunderT >= 0) {
        thunderT -= dt;
        if (thunderT < 0) sfxThunder(thunderVol);
    }

    if (!ambInit) {
        for (int k = 0; k < NMIST; k++) respawnAround(mist[k], 26, 0.2f, 1.4f);
        for (int k = 0; k < NFLY; k++) { respawnAround(fly[k], 22, 0.4f, 2.5f); fly[k][3] = rndf() * 6; }
        for (int k = 0; k < NLEAF; k++) { respawnAround(leaf[k], 16, 0, 7); leaf[k][3] = rndf() * 6; }
        for (int k = 0; k < NRAIN; k++) { dropTop(drop[k]); drop[k][1] -= rndf() * 12; }
        for (int k = 0; k < NSNOW; k++) { dropTop(flake[k]); flake[k][1] -= rndf() * 12; }
        ambInit = 1;
    }
    for (int k = 0, n = nMist(); k < n; k++) {             /* the haze goes with the wind */
        mist[k][0] += (0.1f + wx.windX * 0.45f) * dt; mist[k][2] += (0.05f + wx.windZ * 0.45f) * dt;
        float dx = mist[k][0] - playerX, dz = mist[k][2] - playerZ;
        if (dx * dx + dz * dz > 28 * 28) respawnAround(mist[k], 26, 0.2f, 1.4f);
    }
    for (int k = 0; k < NFLY; k++) {
        float *f = fly[k];
        f[3] += dt;
        f[0] += sinf(f[3] * 0.9f + k) * 0.6f * dt;
        f[2] += cosf(f[3] * 0.7f + k * 2) * 0.6f * dt;
        f[1] += sinf(f[3] * 1.3f + k) * 0.25f * dt;
        float dx = f[0] - playerX, dz = f[2] - playerZ;
        if (dx * dx + dz * dz > 24 * 24) respawnAround(f, 22, 0.4f, 2.5f);
    }
    for (int k = 0; k < NLEAF; k++) {
        float *l = leaf[k];
        l[3] += dt;
        l[1] -= 0.7f * dt;
        l[0] += (wx.windX * 0.6f + sinf(l[3] * 2 + k) * 0.8f) * dt;
        l[2] += (wx.windZ * 0.6f + cosf(l[3] * 1.7f + k) * 0.5f) * dt;
        if (l[1] < groundH(l[0], l[2])) { respawnAround(l, 16, 5, 9); }
    }
    /* rain: 11 m/s, slanted by the wind; where it lands, a splash now and then */
    for (int k = 0, n = (int)(wx.rain * NRAIN); k < n; k++) {
        float *d = drop[k];
        d[0] += wx.windX * 0.7f * dt; d[1] -= 11 * dt; d[2] += wx.windZ * 0.7f * dt;
        wrapBox(d);
        float g = groundH(d[0], d[2]);
        if (d[1] > g) continue;
        float dx = d[0] - playerX, dz = d[2] - playerZ;
        if (k % 5 == 0 && dx * dx + dz * dz < 100 && npart < MAXPART - 64)
            fxBurst(FX_SPLASH, d[0], g + waterDepth(d[0], d[2]) + 0.02f, d[2], 1);
        dropTop(d);
    }
    /* snow: falls slowly, flutters, carried by the wind */
    for (int k = 0, n = (int)(wx.snow * NSNOW); k < n; k++) {
        float *f = flake[k];
        f[0] += (wx.windX * 0.9f + sinf(wt * 1.3f + k) * 0.35f) * dt;
        f[1] -= (0.7f + (k % 5) * 0.12f) * dt;
        f[2] += (wx.windZ * 0.9f + cosf(wt * 1.1f + k * 1.7f) * 0.35f) * dt;
        wrapBox(f);
        if (f[1] < groundH(f[0], f[2])) dropTop(f);
    }

    for (int k = 0; k < npart; k++) {
        Part *p = &parts[k];
        p->life -= dt;
        if (p->kind == FX_SOUL) {
            p->vx += sinf(wt * 3 + k) * dt; p->vz += cosf(wt * 3 + k) * dt;
        } else if (p->kind == FX_BREATH) {           /* slows down, rises warm, carried by the wind, spreads */
            float damp = expf(-dt * 2.5f);
            p->vx = p->vx * damp + wx.windX * 0.3f * (1 - damp);
            p->vz = p->vz * damp + wx.windZ * 0.3f * (1 - damp);
            p->vy = p->vy * damp + 0.12f * (1 - damp);
            p->size += dt * 0.3f;
        } else p->vy -= 9.0f * dt;
        p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt;
        float g = groundH(p->x, p->z);
        if (p->kind != FX_SOUL && p->kind != FX_BREATH && p->y < g) { p->y = g; p->vy = 0; p->vx *= 0.5f; p->vz *= 0.5f; }
    }
    int w = 0;
    for (int k = 0; k < npart; k++) if (parts[k].life > 0) parts[w++] = parts[k];
    npart = w;
}

/* souls and fireflies, in the reflection too */
static void drawGlow(void) {
    glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glBindTexture(GL_TEXTURE_2D, texGet("mist"));
    /* souls (additive, soft) */
    fogAdditive(1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glBegin(GL_QUADS);
    for (int k = 0; k < npart; k++) {
        Part *p = &parts[k];
        if (p->kind != FX_SOUL) continue;
        float t = p->life / p->max, s = p->size * (1.5f - t);
        glColor4f(0.4f, 1.0f, 0.85f, t * 0.8f);
        billboardQuad(p->x, p->y, p->z, s, s);
    }
    /* fireflies / will-o'-the-wisps: hide in rain, snow and strong wind */
    float hide = (1 - fmaxf(wx.rain, wx.snow)) * fmaxf(0, 1 - wx.windS / 12);
    for (int k = 0; k < NFLY * hide; k++) {
        float b = 0.5f + 0.5f * sinf(fly[k][3] * 3 + k);
        b *= b;
        glColor4f(0.6f, 1.0f, 0.4f, b);
        billboardQuad(fly[k][0], fly[k][1], fly[k][2], 0.12f, 0.12f);
        glColor4f(1.0f, 1.0f, 0.8f, b);
        billboardQuad(fly[k][0], fly[k][1], fly[k][2], 0.03f, 0.03f);
    }
    glEnd();
    fogAdditive(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glColor4f(1, 1, 1, 1);
}

/* a soft round light facing the player: bright in the middle, gone at the rim */
static void orb(float x, float y, float z, float rad, float r, float g, float b, float a) {
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    glBegin(GL_TRIANGLE_FAN);
    glColor4f(r, g, b, a);
    glVertex3f(x, y, z);
    glColor4f(r, g, b, 0);
    for (int i = 0; i <= 16; i++) {
        float t = i * 6.2831853f / 16;
        glVertex3f(x + rx * cosf(t) * rad, y + sinf(t) * rad, z + rz * cosf(t) * rad);
    }
    glEnd();
}

/* H: a will-o'-the-wisp leaves from just in front of you and flies off the way to walk */
static void drawGuide(void) {
    static float born = -100, yaw0;
    float ang;
    if (!showGuide || state != ST_PLAY || !monArrow(&ang)) return;
    const float life = 3.0f;
    if (levelTime - born >= life || levelTime < born) { born = levelTime; yaw0 = playerYaw; }
    float u = (levelTime - born) / life, turn = remainderf(playerYaw - ang - yaw0, 6.2831853f);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glShadeModel(GL_SMOOTH);
    fogAdditive(1);
    for (int k = 14; k >= 0; k--) {                  /* itself and the sparks it leaves behind */
        float v = u - k * 0.012f;
        if (v < 0) continue;
        float e = fminf(1, v * 1.2f), r = 3.4f + 5 * v * v;
        float a = yaw0 + turn * e * e * (3 - 2 * e);     /* swings round you, never through your eyes */
        float x = playerX - sinf(a) * r, z = playerZ - cosf(a) * r;
        float y = groundH(x, z) + 1.6f + 0.12f * sinf(v * 19);
        float al = 0.6f * fminf(1, fminf(u * 8, (1 - u) * 4)) * (1 - k / 15.0f);
        if (k) { orb(x, y, z, 0.055f * (1 - k / 18.0f), 0.35f, 1.0f, 0.75f, al * 0.6f); continue; }
        orb(x, y, z, 0.32f, 0.25f, 0.9f, 0.7f, al * 0.25f);                /* halo */
        orb(x, y, z, 0.10f, 0.5f, 1.0f, 0.8f, al * 0.75f);
        orb(x, y, z, 0.038f, 0.9f, 1.0f, 0.95f, al * 0.9f);                        /* core: drives the bloom */
    }
    fogAdditive(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glShadeModel(GL_FLAT);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
}

/* The soul leaves a fresh corpse as a light on a thread of smoke: it climbs, the smoke thins away, the light implodes */
static void drawSouls(void) {
    /* seconds after death: starts to fall in on itself, is gone; it never stops climbing */
    const float LIGHT = 1.7f, GONE = 2.2f, FLASH = 0.18f;
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glShadeModel(GL_SMOOTH);
    for (int i = 0; i < nmon; i++) {
        const Mon *m = &mons[i];
        float age = DIE_TIME - m->die;
        if (m->alive || m->die <= 0 || age > GONE + FLASH) continue;
        float big = fminf(1.3f, 0.6f + 0.3f * m->h), up = fminf(1, age / GONE);
        /* from the chest, wherever the falling corpse has taken it, then straight up */
        float lean = sqrtf(m->tx * m->tx + m->tz * m->tz), off = lean > 1e-3f ? sinf(lean) / lean * m->h * 0.6f : 0;
        float x = m->x + m->tx * off, z = m->z + m->tz * off;
        float chest = fmaxf(m->y, groundH(m->x, m->z)) + fmaxf(0.12f, cosf(lean) * m->h * 0.6f);
        float y = chest + (1.0f + 0.25f * m->h) * up * up * (3 - 2 * up);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);                              /* light: additive, fades with the fog */
        fogAdditive(1);
        glDisable(GL_TEXTURE_2D);
        if (age >= GONE) {
            float f = (age - GONE) / FLASH;                              /* the last wink */
            orb(x, y, z, 0.2f * big * (1 - f), 0.85f, 0.97f, 1.0f, 1 - f);
            fogAdditive(0);
            continue;
        }
        float in = fminf(1, age * 1.4f);
        float thin = fminf(1, age / LIGHT), smoke = fminf(1, age * 3) * (1 - thin * thin);
        for (int k = 0; k < 18; k++) {                       /* the smoke it drags out of the body */
            float t = (k + 0.5f) / 18, sway = sinf(age * 4 - t * 8) * 0.09f * big * sinf(3.14159f * t);
            orb(x + sway, chest + (y - chest) * t, z + sway, big * (0.22f - 0.12f * t), 0.45f, 0.75f, 0.85f, 0.2f * smoke);
        }
        float c = fmaxf(0, (age - LIGHT) / (GONE - LIGHT)), squeeze = 1 - c * c * c * 0.85f;   /* caves in faster and faster */
        orb(x, y, z, 0.24f * big * squeeze, 0.4f, 0.8f, 1.0f, 0.45f * in);
        orb(x, y, z, 0.1f * big * squeeze, 0.8f, 0.97f, 1.0f, in);
        orb(x, y, z, 0.04f * big * squeeze, 1.0f, 1.0f, 1.0f, in);
        fogAdditive(0);
    }
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glShadeModel(GL_FLAT);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
}

/* round drop facing the camera, soft rim, with a tail opposite to its flight */
static void dropShape(const Part *p, float rx, float rz, const float c[4]) {
    float u = p->vx * rx + p->vz * rz, v = p->vy, sp = sqrtf(u * u + v * v);
    float du = sp > 0.01f ? u / sp : 0, dv = sp > 0.01f ? v / sp : 1, r = p->size * 0.5f, tail = fminf(2.5f, sp * 0.6f);
    float px[10], py[10];
    for (int i = 0; i < 10; i++) {
        float an = i * 0.6283185f, along = cosf(an) * r, side = sinf(an) * r;
        if (i == 5) along *= 1 + tail;                     /* the point opposite to the motion */
        px[i] = du * along - dv * side; py[i] = dv * along + du * side;
    }
    for (int i = 0; i < 10; i++) {
        int j = (i + 1) % 10;
        glColor4fv(c); glVertex3f(p->x, p->y, p->z);
        glColor4f(c[0], c[1], c[2], c[3] * 0.25f);
        glVertex3f(p->x + rx * px[i], p->y + py[i], p->z + rz * px[i]);
        glVertex3f(p->x + rx * px[j], p->y + py[j], p->z + rz * px[j]);
    }
}

/* leaves and solid particles, in the reflection too */
static void drawBits(void) {
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glDisable(GL_TEXTURE_2D);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    /* dry leaves: pointed outline folded on the midrib (one half lit), with a
     * stalk; they turn and tumble, showing now the face, now the edge */
    static const float EDGE[6][2] = {{-1, 0}, {-0.45f, -0.42f}, {0.15f, -0.48f}, {1, 0}, {0.15f, 0.48f}, {-0.45f, 0.42f}};
    static const float TONE[4][3] = {{0.34f, 0.21f, 0.08f}, {0.27f, 0.16f, 0.07f}, {0.40f, 0.29f, 0.09f}, {0.29f, 0.11f, 0.05f}};
    glBegin(GL_TRIANGLES);
    for (int k = 0; k < NLEAF; k++) {
        float *l = leaf[k], a = l[3] * 3 + k, len = 0.085f + 0.008f * (k % 5);
        float ca = cosf(a), sa = sinf(a), flat = 0.25f + 0.75f * fabsf(cosf(l[3] * 4 + k * 2));
        const float *c = TONE[k % 4];
#define LV(u, v) glVertex3f(l[0] + rx * len * ((u) * ca - (v) * flat * sa), l[1] + len * ((u) * sa + (v) * flat * ca), \
                            l[2] + rz * len * ((u) * ca - (v) * flat * sa))
        for (int i = 0; i < 6; i++) {
            const float *u = EDGE[i], *w = EDGE[(i + 1) % 6];
            float lit = i < 3 ? 0.75f : 1.15f;
            glColor4f(c[0] * lit, c[1] * lit, c[2] * lit, 0.95f);
            LV(0, 0); LV(u[0], u[1]); LV(w[0], w[1]);
        }
        glColor4f(c[0] * 0.6f, c[1] * 0.6f, c[2] * 0.6f, 0.95f);
        LV(-1, -0.07f); LV(-0.95f, 0.07f); LV(-1.5f, 0.12f);
#undef LV
    }
    glEnd();
    glShadeModel(GL_SMOOTH);
    glBegin(GL_TRIANGLES);
    for (int k = 0; k < npart; k++) {
        Part *p = &parts[k];
        float t = p->life / p->max;
        if (p->kind == FX_SOUL || p->kind == FX_BREATH) continue;
        float c[4] = {1.0f, 0.8f, 0.4f, t};          /* spark */
        if (p->kind == FX_ICHOR) { c[0] = 0.12f; c[1] = 0.22f; c[2] = 0.05f; }
        else if (p->kind == FX_DIRT) { c[0] = 0.22f; c[1] = 0.17f; c[2] = 0.12f; c[3] = fminf(1, t * 3); }
        else if (p->kind == FX_SPLASH) { c[0] = 0.45f; c[1] = 0.55f; c[2] = 0.60f; c[3] = t * 0.6f; }
        dropShape(p, rx, rz, c);
    }
    glEnd();
    glShadeModel(GL_FLAT);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
}

/* drifting low fog, in the reflection too */
static void drawMist(void) {
    const LvP *P = lp();
    glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, texGet("mist"));
    glBegin(GL_QUADS);
    float big = 1 + wx.fog * 0.6f;
    for (int k = 0, n = nMist(); k < n; k++) {
        float dx = mist[k][0] - playerX, dz = mist[k][2] - playerZ, d = sqrtf(dx * dx + dz * dz);
        float a = (0.13f + 0.17f * wx.fog) * fminf(1, d / 6.0f);          /* do not blind up close */
        glColor4f(P->fog[0] * 3 + 0.25f, P->fog[1] * 3 + 0.28f, P->fog[2] * 3 + 0.3f, a);
        billboardQuad(mist[k][0], mist[k][1], mist[k][2], 4.5f * big, 1.6f * big);
    }
    for (int k = 0; k < npart; k++) {                 /* breath: pale vapor fading away */
        Part *p = &parts[k];
        if (p->kind != FX_BREATH) continue;
        float t = p->life / p->max, li = 0.22f + flashLv * 0.6f;
        float a = t * fminf(1, (1 - t) * 8) * 0.38f;       /* appears at once, then fades slowly */
        glColor4f(P->fog[0] * 2 + li, P->fog[1] * 2 + li, P->fog[2] * 2 + li + 0.03f, a);
        billboardQuad(p->x, p->y, p->z, p->size, p->size);
    }
    glEnd();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glColor4f(1, 1, 1, 1);
}

/* rain (streaks) and snow (soft flakes), only in the real view */
static void drawWeather(void) {
    const LvP *P = lp();
    int nr = (int)(wx.rain * NRAIN), ns = (int)(wx.snow * NSNOW);
    if (!nr && !ns) return;
    float li = 0.25f + flashLv * 0.8f;              /* the flash lights them up */
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (nr) {
        float sx = wx.windX * 0.7f * 0.035f, sz = wx.windZ * 0.7f * 0.035f, sy = 11 * 0.035f;
        glDisable(GL_TEXTURE_2D);
        glBegin(GL_LINES);
        for (int k = 0; k < nr; k++) {
            float *d = drop[k], r = P->fog[0] * 2 + li, g = P->fog[1] * 2 + li, b = P->fog[2] * 2 + li + 0.05f;
            glColor4f(r, g, b, 0.05f);
            glVertex3f(d[0] - sx, d[1] + sy, d[2] - sz);
            glColor4f(r, g, b, 0.30f);
            glVertex3f(d[0], d[1], d[2]);
        }
        glEnd();
    }
    if (ns) {
        float w = 0.85f + li * 0.6f;
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, texGet("mist"));
        glColor4f(0.80f * w, 0.84f * w, 0.92f * w, 0.85f);
        glBegin(GL_QUADS);
        for (int k = 0; k < ns; k++) {
            float s = 0.05f + (k % 4) * 0.012f;
            billboardQuad(flake[k][0], flake[k][1], flake[k][2], s, s);
        }
        glEnd();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
}

void drawFx(void) {
    drawPrints();
    if (cfg.blending) {
        if (cfg.fog) drawMist();
        drawGlow();
        drawBits();
    }
    drawGuide();
    drawSouls();
    drawWeather();

    /* flash: white-blue veil over the whole screen */
    if (flashLv > 0.05f) {
        float f = flashLv * (0.6f + 0.4f * (sinf(wt * 70) > 0));
        glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
        glOrtho(0, 1, 0, 1, -1, 1);
        glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
        glDisable(GL_DEPTH_TEST); glDisable(GL_TEXTURE_2D); glDisable(GL_FOG);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glColor4f(0.7f, 0.8f, 1.0f, f * 0.28f);
        glRectf(0, 0, 1, 1);
        glDisable(GL_BLEND); glEnable(GL_FOG); glEnable(GL_DEPTH_TEST); glEnable(GL_TEXTURE_2D);
        glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glMatrixMode(GL_MODELVIEW);
        glColor4f(1, 1, 1, 1);
    }
}
