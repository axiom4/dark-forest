/* CHURCH — the inside of a level with a roof ("roof", "vault" and "hole" in the .map file).
 *
 * The map gives rectangles covered by pointed arches; everything else follows from them. The ceiling is
 * sampled every half meter, the walls ('C') go up to it, and where two ceilings of different height meet
 * the step between them is closed by a wall: that is how the arcades, the crossing arches and the tower
 * come out. Ribs run along the ends of every vault and over its pillars ('I').
 * 'W' cells have a stained-glass window on the inner face, 'M' the main door with a rose window above.
 * The moon (world.c MOON) comes in from the west and the north: shafts and coloured light on the floor. */
#include "forest.h"

#define H 2.0f                         /* half a cell: vaults start and end on this grid */
#define GN (MAPW * 2)
#define SEG 0.5f
#define DOOR_H 3.4f                    /* ceiling of a gate cell: the gate rises into it */
#define SILL 1.7f
#define GLASS_W 0.9f                   /* half width of a window */
enum { Z_WALL = -3, Z_DOOR = -2, Z_FLAT = -1 };     /* zones >= 0 are vaults */

static signed char zone[GN][GN];

static const LvP *par(void) { return levelParams(); }

int underHole(float x, float z, float grow) {
    const LvP *P = par();
    for (int k = 0; k < P->nhole; k++) {
        float dx = x - P->hole[k][0], dz = z - P->hole[k][1], a = atan2f(dz, dx);
        float r = P->hole[k][2] * (0.85f + 0.13f * sinf(3 * a + k) + 0.09f * sinf(7 * a + 2)) + grow;    /* ragged */
        if (dx * dx + dz * dz < r * r) return 1;
    }
    return 0;
}

static int zoneAt(int i, int j) { return i < 0 || j < 0 || i >= GN || j >= GN ? Z_WALL : zone[j][i]; }

static void buildZones(void) {
    const LvP *P = par();
    for (int j = 0; j < GN; j++)
        for (int i = 0; i < GN; i++) {
            int c = cellChar(i / 2, j / 2), z = c == 'C' || c == '#' ? Z_WALL : c == 'd' ? Z_DOOR : Z_FLAT;
            float x = (i + 0.5f) * H, y = (j + 0.5f) * H;
            for (int k = 0; z >= Z_FLAT && k < P->nvault; k++) {       /* the last one that covers it */
                const Vault *v = &P->vault[k];
                if (x > v->x0 && x < v->x1 && y > v->z0 && y < v->z1) z = k;
            }
            zone[j][i] = (signed char)z;
        }
}

/* pointed arch, 0 at the feet (s = 1) and 1 at the tip (s = 0): two arcs, each centred on the opposite foot */
static float arch(float s) { return sqrtf(fmaxf(0, 4 - (1 + s) * (1 + s))) / 1.7320508f; }

/* height of the arches of v at q meters along them */
static float archH(const Vault *v, float q) {
    float t = (v->alongZ ? (q - v->z0) / (v->z1 - v->z0) : (q - v->x0) / (v->x1 - v->x0)) * v->n;
    return v->spring + (v->crown - v->spring) * arch(fabsf(2 * (t - floorf(t)) - 1));
}
/* the arch across v from side to side, where one bay meets the next */
static Vault across(const Vault *v) { Vault c = *v; c.alongZ = !v->alongZ; c.n = 1; return c; }

/* ceiling of a zone: one arch is a barrel, a row of them groin vaults */
static float zoneH(int k, float x, float z) {
    if (k == Z_DOOR) return DOOR_H;
    if (k < 0) return par()->roof;
    const Vault *v = &par()->vault[k];
    float h = archH(v, v->alongZ ? z : x);
    if (v->n > 1) { Vault c = across(v); h = fmaxf(h, archH(&c, c.alongZ ? z : x)); }
    return h;
}

static void vtx(float x, float y, float z, float u, float v) { gfxTexCoord2f(u, v); gfxVertex3f(x, y, z); }

/* damp and candle soot: darker towards the floor and high up */
static void shade(float y, const float c[3]) {
    float k = fminf(1, 0.55f + y * 0.22f) * (1 - 0.35f * fminf(1, fmaxf(0, y - 6) / 10));
    gfxColor3f(c[0] * k, c[1] * k, c[2] * k);
}

/* ------------------------------------------------------------------ */
/* CEILING                                                             */

static const float STONE[3] = {0.92f, 0.90f, 0.86f}, VAULT[3] = {0.80f, 0.78f, 0.76f}, TRIM[3] = {1.15f, 1.10f, 1.02f};

static void ceilVtx(int k, float x, float z, int alongZ, float sign) {
    float y = zoneH(k, x, z), e = 0.1f, gx = 0, gz = 0;
    if (k >= 0) {
        const Vault *v = &par()->vault[k];                     /* slope, measured inside its own rectangle */
        float xa = fmaxf(v->x0, x - e), xb = fminf(v->x1, x + e), za = fmaxf(v->z0, z - e), zb = fminf(v->z1, z + e);
        gx = (zoneH(k, xb, z) - zoneH(k, xa, z)) / (xb - xa);
        gz = (zoneH(k, x, zb) - zoneH(k, x, za)) / (zb - za);
    }
    float l = sqrtf(gx * gx + gz * gz + 1);
    gfxNormal3f(gx / l, -1 / l, gz / l);
    shade(y, VAULT);
    if (alongZ) vtx(x, y, z, x / 3, (z + sign * y) / 3); else vtx(x, y, z, z / 3, (x + sign * y) / 3);
}

static void ceiling(void) {
    gfxBindTexture(GL_TEXTURE_2D, texGet("stone"));
    gfxBegin(GL_QUADS);
    for (int j = 0; j < GN * 4; j++)
        for (int i = 0; i < GN * 4; i++) {
            int k = zone[j / 4][i / 4];
            float x = i * SEG, z = j * SEG, c = SEG / 2;
            if (k == Z_WALL) continue;
            if (underHole(x + c, z + c, 0)) {                    /* the broken edge has a thickness */
                static const int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
                for (int d = 0; d < 4; d++) {
                    if (underHole(x + c + dx[d] * SEG, z + c + dz[d] * SEG, 0)) continue;
                    float mx = x + c + dx[d] * c, mz = z + c + dz[d] * c, ax = dz[d] * c, az = dx[d] * c;
                    float ya = zoneH(k, mx - ax, mz - az), yb = zoneH(k, mx + ax, mz + az);
                    gfxNormal3f((float)-dx[d], 0, (float)-dz[d]);
                    shade(4, VAULT);
                    vtx(mx - ax, ya, mz - az, 0, 0); vtx(mx + ax, yb, mz + az, 0.2f, 0);
                    vtx(mx + ax, yb + 0.6f, mz + az, 0.2f, 0.2f); vtx(mx - ax, ya + 0.6f, mz - az, 0, 0.2f);
                }
                continue;
            }
            /* the texture follows the way the vault climbs here */
            float gx = zoneH(k, x + c + 0.05f, z + c) - zoneH(k, x + c - 0.05f, z + c), gz = zoneH(k, x + c, z + c + 0.05f) - zoneH(k, x + c, z + c - 0.05f);
            int az = fabsf(gz) > fabsf(gx);
            float sg = (az ? gz : gx) > 0 ? 1 : -1;
            ceilVtx(k, x, z, az, sg); ceilVtx(k, x + SEG, z, az, sg); ceilVtx(k, x + SEG, z + SEG, az, sg); ceilVtx(k, x, z + SEG, az, sg);
        }
    gfxEnd();
}

/* where two ceilings meet at different heights */
static void steps(void) {
    gfxBindTexture(GL_TEXTURE_2D, texGet("ruin"));
    gfxBegin(GL_QUADS);
    for (int j = 0; j < GN; j++)
        for (int i = 0; i < GN; i++)
            for (int d = 0; d < 2; d++) {                         /* the edge towards +x, then +z */
                int a = zoneAt(i, j), b = zoneAt(i + !d, j + d);
                if (a == b || a == Z_WALL || b == Z_WALL) continue;
                for (int s = 0; s < 4; s++) {
                    float x0 = (i + !d) * H + d * s * SEG, z0 = (j + d) * H + !d * s * SEG;
                    float x1 = x0 + d * SEG, z1 = z0 + !d * SEG;
                    float a0 = zoneH(a, x0, z0), a1 = zoneH(a, x1, z1), b0 = zoneH(b, x0, z0), b1 = zoneH(b, x1, z1);
                    float n = a0 + a1 > b0 + b1 ? -1 : 1, u0 = (x0 + z0) / 2, u1 = (x1 + z1) / 2;       /* faces the higher side */
                    if (fabsf(a0 - b0) + fabsf(a1 - b1) < 0.02f) continue;
                    gfxNormal3f(d ? 0 : n, 0, d ? n : 0);
                    shade(a0, STONE); vtx(x0, a0, z0, u0, a0 / 2);
                    shade(a1, STONE); vtx(x1, a1, z1, u1, a1 / 2);
                    shade(b1, STONE); vtx(x1, b1, z1, u1, b1 / 2);
                    shade(b0, STONE); vtx(x0, b0, z0, u0, b0 / 2);
                }
            }
    gfxEnd();
}

/* point of the m-th arch of v, f = 0..1 from foot to foot, evenly along the curve and not along the span: the feet are steep */
static void archAt(const Vault *v, int m, float f, float *p, float *y) {
    float a = v->alongZ ? v->z0 : v->x0, w = ((v->alongZ ? v->z1 : v->x1) - a) / v->n, g = f < 0.5f ? 2 * f * f : 1 - 2 * (1 - f) * (1 - f);
    *p = a + (m + g) * w;
    *y = v->spring + (v->crown - v->spring) * arch(fabsf(2 * g - 1));
}

/* a stone band under the arches of v, in the plane at c across their sweep */
static void rib(const Vault *v, float c, float half, float deep) {
    enum { N = 20 };
    for (int m = 0; m < v->n; m++) {
        float p[N + 1], y[N + 1], np[N + 1], ny[N + 1], run[N + 1];
        for (int s = 0; s <= N; s++) {
            float f = (float)s / N, pa, ya, pb, yb;
            archAt(v, m, f, &p[s], &y[s]);
            archAt(v, m, fmaxf(0, f - 0.03f), &pa, &ya); archAt(v, m, fminf(1, f + 0.03f), &pb, &yb);
            float l = sqrtf((pb - pa) * (pb - pa) + (yb - ya) * (yb - ya));
            np[s] = (yb - ya) / l; ny[s] = -(pb - pa) / l;             /* under the curve, at right angles to it */
            run[s] = s ? run[s - 1] + hypotf(p[s] - p[s - 1], y[s] - y[s - 1]) : 0;
        }
#define P(e, side, in) do { float q = p[e] + (in) * deep * np[e], yy = y[e] + (in) * deep * ny[e], o = c + (side) * half; shade(yy, TRIM); \
        if (v->alongZ) vtx(o, yy, q, (o + (in) * deep) / 2, run[e] / 2); else vtx(q, yy, o, (o + (in) * deep) / 2, run[e] / 2); } while (0)
#define NRM(e) gfxNormal3f(v->alongZ ? 0 : np[e], ny[e], v->alongZ ? np[e] : 0)
        for (int s = 0; s < N; s++) {
            float q = (p[s] + p[s + 1]) / 2;
            if (underHole(v->alongZ ? c : q, v->alongZ ? q : c, 0)) continue;
            NRM(s); P(s, -1, 1); NRM(s + 1); P(s + 1, -1, 1); P(s + 1, 1, 1); NRM(s); P(s, 1, 1);
            for (int side = -1; side <= 1; side += 2) {
                gfxNormal3f(v->alongZ ? (float)side : 0, 0, v->alongZ ? 0 : (float)side);
                P(s, side, 0); P(s + 1, side, 0); P(s + 1, side, 1); P(s, side, 1);
            }
        }
        gfxNormal3f(0, -1, 0);                                 /* the feet, seen from below */
        for (int s = 0; s <= N; s += N) { P(s, -1, 0); P(s, 1, 0); P(s, 1, 1); P(s, -1, 1); }
#undef P
#undef NRM
    }
}

static void ribs(void) {
    const LvP *P = par();
    gfxBindTexture(GL_TEXTURE_2D, texGet("stone"));
    gfxBegin(GL_QUADS);
    for (int k = 0; k < P->nvault; k++) {
        const Vault *v = &P->vault[k];
        float a = v->alongZ ? v->x0 : v->z0, b = v->alongZ ? v->x1 : v->z1;
        rib(v, a, 0.45f, 0.45f); rib(v, b, 0.45f, 0.45f);
        for (int q = 1; q < v->n; q++) {
            Vault c = across(v);
            rib(&c, v->alongZ ? v->z0 + q * (v->z1 - v->z0) / v->n : v->x0 + q * (v->x1 - v->x0) / v->n, 0.3f, 0.3f);
        }
        for (int q = (int)(a / T); q < (int)(b / T + 0.99f); q++) {             /* over the pillars that carry it */
            float c = (q + 0.5f) * T;
            int held = 0;
            for (int r = (int)((v->alongZ ? v->z0 : v->x0) / T); r <= (int)((v->alongZ ? v->z1 : v->x1) / T); r++)
                held |= cellChar(v->alongZ ? q : r, v->alongZ ? r : q) == 'I';
            if (held && c > a + 0.5f && c < b - 0.5f) rib(v, c, 0.28f, 0.32f);
        }
    }
    gfxEnd();
}

/* ------------------------------------------------------------------ */
/* WALLS AND WINDOWS                                                   */

/* inner face of wall cell (i,j) towards dir: its left end, the way along it and the way into the room */
typedef struct { float x, z, ax, az, nx, nz; int i, j, ni, nj; } Face;
static int face(int i, int j, int dir, Face *f) {
    static const int NX[4] = {0, 1, 0, -1}, NZ[4] = {-1, 0, 1, 0};
    f->i = i; f->j = j; f->ni = NX[dir]; f->nj = NZ[dir];
    f->nx = (float)NX[dir]; f->nz = (float)NZ[dir]; f->ax = fabsf(f->nz); f->az = fabsf(f->nx);
    f->x = (i + (dir == 1)) * T; f->z = (j + (dir == 2)) * T;
    int c = cellChar(i + NX[dir], j + NZ[dir]);
    return cellChar(i, j) == 'C' && c != 'C' && c != '#';
}
/* height of the ceiling along the face at u meters; side: which half-cell to believe on the border */
static float faceH(const Face *f, float u, float side) {
    float x = f->x + f->ax * u, z = f->z + f->az * u;
    float qx = x + f->ax * side + f->nx * 0.5f, qz = z + f->az * side + f->nz * 0.5f;
    return zoneH(zoneAt((int)floorf(qx / H), (int)floorf(qz / H)), x, z);
}

/* tip of the window on the face; < 0 = no room for one */
static float windowTip(const Face *f) {
    if (wallKind(f->i, f->j) != 'W') return -1;
    float tip = fminf(9.8f, fminf(faceH(f, 2, 0.01f), fminf(faceH(f, 1, 0.01f), faceH(f, 3, -0.01f))) - 0.8f);
    return tip > SILL + 1.8f ? tip : -1;
}
#define HEAD 1.55f                     /* height of the pointed head */
static float glassTop(float tip, float u) { return tip - HEAD + HEAD * arch(fminf(1, fabsf(u - 2) / GLASS_W)); }

static void fv(const Face *f, float u, float y, float in, const float c[3]) {       /* in > 0: into the room */
    float x = f->x + f->ax * u + f->nx * in, z = f->z + f->az * u + f->nz * in;
    shade(y, c); vtx(x, y, z, (x + z) / 2, y / 2);
}
static void fquad(const Face *f, float u0, float u1, float a0, float a1, float b0, float b1, float in, const float c[3]) {
    fv(f, u0, a0, in, c); fv(f, u1, a1, in, c); fv(f, u1, b1, in, c); fv(f, u0, b0, in, c);
}

static const float WU[] = {0, 0.5f, 0.92f, 1.1f, 1.25f, 1.45f, 1.7f, 2, 2.3f, 2.55f, 2.75f, 2.9f, 3.08f, 3.5f, 4};
#define NWU ((int)(sizeof(WU) / sizeof(*WU)) - 1)

static void walls(void) {
    gfxBindTexture(GL_TEXTURE_2D, texGet("ruin"));
    gfxBegin(GL_QUADS);
    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++)
            for (int dir = 0; dir < 4; dir++) {
                Face f;
                if (!face(i, j, dir, &f)) continue;
                float tip = windowTip(&f);
                for (int s = 0; s < NWU; s++) {
                    float u0 = WU[s], u1 = WU[s + 1], h0 = faceH(&f, u0, 0.01f), h1 = faceH(&f, u1, -0.01f);
                    gfxNormal3f(f.nx, 0, f.nz);
                    if (tip < 0 || u1 < 1.11f || u0 > 2.89f) {
                        fquad(&f, u0, u1, -0.3f, -0.3f, 1.2f, 1.2f, 0, STONE);
                        fquad(&f, u0, u1, 1.2f, 1.2f, h0, h1, 0, STONE);
                        continue;
                    }
                    float t0 = glassTop(tip, u0), t1 = glassTop(tip, u1);
                    fquad(&f, u0, u1, -0.3f, -0.3f, SILL, SILL, 0, STONE);
                    fquad(&f, u0, u1, t0, t1, h0, h1, 0, STONE);
                    gfxNormal3f(0, -1, 0);                             /* the splay of the opening: head, sill, sides */
                    fv(&f, u0, t0, 0, TRIM); fv(&f, u1, t1, 0, TRIM); fv(&f, u1, t1, -0.45f, TRIM); fv(&f, u0, t0, -0.45f, TRIM);
                    gfxNormal3f(0, 1, 0);
                    fv(&f, u0, SILL, 0.12f, TRIM); fv(&f, u1, SILL, 0.12f, TRIM); fv(&f, u1, SILL, -0.45f, TRIM); fv(&f, u0, SILL, -0.45f, TRIM);
                    gfxNormal3f(f.nx, 0, f.nz);
                    fquad(&f, u0, u1, SILL - 0.18f, SILL - 0.18f, SILL, SILL, 0.12f, TRIM);
                    fquad(&f, u0, u1, t0, t1, t0 + 0.22f, t1 + 0.22f, 0.06f, TRIM);
                }
                if (tip > 0)
                    for (int e = 0; e < 2; e++) {
                        float u = e ? 2 + GLASS_W : 2 - GLASS_W, o = e ? 1.0f : -1.0f, y = tip - HEAD;
                        gfxNormal3f(-o * f.ax, 0, -o * f.az);
                        fv(&f, u, SILL, 0, TRIM); fv(&f, u, y, 0, TRIM); fv(&f, u, y, -0.45f, TRIM); fv(&f, u, SILL, -0.45f, TRIM);
                        gfxNormal3f(f.nx, 0, f.nz);
                        fquad(&f, u, u + o * 0.18f, SILL, SILL, y + 0.22f, y, 0.06f, TRIM);
                    }
            }
    gfxEnd();
}

/* the main door, where you came in */
static void mainDoor(void) {
    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++)
            for (int dir = 0; dir < 4; dir++) {
                Face f;
                if (wallKind(i, j) != 'M' || !face(i, j, dir, &f)) continue;
                gfxPushMatrix();
                gfxTranslatef(f.x + f.ax * 2, 0, f.z + f.az * 2);
                gfxRotatef(atan2f(f.nx, f.nz) * 57.29578f, 0, 1, 0);
                gfxMeshDraw(objList("props/church_door"));
                gfxPopMatrix();
            }
}

void churchBuild(void) {
    buildZones();
    ceiling();
    steps();
    ribs();
    walls();
    mainDoor();
}

/* ------------------------------------------------------------------ */
/* GLASS AND MOONLIGHT                                                 */

#define MAXGV 24000
typedef struct { float x, y, z, r, g, b, a; } GV;
static GV beam[MAXGV];                 /* quads: shafts, then the coloured light on the floor */
static int nbeam;
static GLuint glassList;
static const float DX = 0.42f / 0.55f, DZ = 0.72f / 0.55f;          /* how far moonlight moves per meter it falls (world.c MOON) */
#define PALE 0.55f, 0.72f, 1.0f

static void bv(float x, float y, float z, const float c[3], float a) {
    if (nbeam < MAXGV) beam[nbeam++] = (GV){x, y, z, c[0], c[1], c[2], a};
}

static float rnd1(int a, int b, int c) {
    unsigned h = (unsigned)a * 374761393u + (unsigned)b * 668265263u + (unsigned)c * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}

static const float PANE[6][3] = {{0.07f, 0.16f, 0.62f}, {0.62f, 0.05f, 0.05f}, {0.78f, 0.47f, 0.08f}, {0.05f, 0.42f, 0.24f}, {0.36f, 0.10f, 0.52f}, {0.55f, 0.66f, 0.80f}};
static const float NIGHT[3] = {0.012f, 0.018f, 0.032f};

/* one pane, u and y in the plane of the face: the glass, and where the moon throws its colour */
static void pane(const Face *f, const float q[4][2], const float c[3], int lit) {
    for (int k = 0; k < 4; k++) {
        gfxColor3f(c[0], c[1], c[2]);
        gfxVertex3f(f->x + f->ax * q[k][0] - f->nx * 0.38f, q[k][1], f->z + f->az * q[k][0] - f->nz * 0.38f);
    }
    if (lit)
        for (int k = 0; k < 4; k++)
            bv(f->x + f->ax * q[k][0] + DX * q[k][1], 0.035f, f->z + f->az * q[k][0] + DZ * q[k][1], c, 0.55f);
}

static void lancet(const Face *f, float tip, int lit) {
    const float d = 0.018f, w = GLASS_W / 3;                           /* six panes across, set in lead */
    int rows = (int)((tip - SILL) / 0.34f);
    float h = (tip - SILL) / rows;
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < 6; c++) {
            float u0 = 2 - GLASS_W + c * w, u1 = u0 + w, y0 = SILL + r * h, y1 = y0 + h;
            float t0 = glassTop(tip, u0) - d, t1 = glassTop(tip, u1) - d;
            float q[4][2] = {{u0 + d, fminf(y0 + d, t0)}, {u1 - d, fminf(y0 + d, t1)}, {u1 - d, fminf(y1 - d, t1)}, {u0 + d, fminf(y1 - d, t0)}};
            if (q[2][1] <= q[1][1] && q[3][1] <= q[0][1]) continue;
            /* blue ground in a red and gold border, a pale figure with a halo in the middle */
            int in = c > 0 && c < 5, mid = c == 2 || c == 3, up = r * 10 / rows;
            int k = !in ? (r + c) % 2 + 1 : mid && up == 7 ? 2 : mid && up >= 2 && up < 7 ? (up % 2 ? 4 : 5) : (r + c) % 5 == 0 ? 3 : 0;
            float g = 0.55f + 0.6f * rnd1(f->i * 64 + f->j, r * 8 + c, 3), col[3];
            int gone = rnd1(f->i * 64 + f->j, r * 8 + c, 5) < 0.09f;     /* broken: the night, and plain moonlight */
            for (int e = 0; e < 3; e++) col[e] = gone ? NIGHT[e] : PANE[k][e] * g;
            pane(f, (const float (*)[2])q, col, lit && !gone);
        }
}

/* the rose over the main door: rings of petals */
static void rose(const Face *f, float cy, float R, int lit) {
    static const float RING[4] = {0.0f, 0.24f, 0.62f, 0.97f};
    for (int r = 0; r < 3; r++) {
        int n = r ? 12 : 6;
        for (int k = 0; k < n; k++) {
            float a0 = (k + 0.06f) * 6.2831853f / n, a1 = (k + 0.94f) * 6.2831853f / n, r0 = (RING[r] + 0.02f) * R, r1 = (RING[r + 1] - 0.02f) * R;
            float q[4][2] = {{2 + cosf(a0) * r0, cy + sinf(a0) * r0}, {2 + cosf(a1) * r0, cy + sinf(a1) * r0},
                             {2 + cosf(a1) * r1, cy + sinf(a1) * r1}, {2 + cosf(a0) * r1, cy + sinf(a0) * r1}};
            float g = 0.7f + 0.5f * rnd1(k, r, 9), col[3];
            int gone = rnd1(k, r, 11) < 0.1f, p = r == 0 ? 2 : r == 1 ? (k % 2 ? 0 : 1) : (k % 3 == 0 ? 4 : k % 2 ? 0 : 1);
            for (int e = 0; e < 3; e++) col[e] = gone ? NIGHT[e] : PANE[p][e] * g;
            pane(f, (const float (*)[2])q, col, lit && !gone);
        }
    }
}

/* sheet of light from a vertical edge of a window to the floor */
static void sheet(const Face *f, float u, float y0, float y1, float a) {
    static const float C[3] = {PALE};
    float x = f->x + f->ax * u, z = f->z + f->az * u;
    bv(x, y1, z, C, a); bv(x, y0, z, C, a);
    bv(x + DX * y0, 0.03f, z + DZ * y0, C, a * 0.12f); bv(x + DX * y1, 0.03f, z + DZ * y1, C, a * 0.12f);
}

void churchGlassBuild(void) {
    static const float C[3] = {PALE};
    const LvP *P = par();
    nbeam = 0;
    if (!glassList) glassList = gfxMeshNew();
    gfxMeshBegin(glassList);
    gfxBegin(GL_QUADS);
    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++)
            for (int dir = 0; dir < 4; dir++) {
                Face f;
                if (!wallKind(i, j) || !face(i, j, dir, &f)) continue;
                int lit = f.nx * DX + f.nz * DZ > 0;
                float tip = windowTip(&f), top = faceH(&f, 2, 0.01f), in = -0.44f;
                gfxColor3f(0.004f, 0.004f, 0.006f);                     /* the lead behind the panes */
                if (tip > 0) {
                    for (int s = 0; s < NWU; s++) {
                        float u[2] = {WU[s], WU[s + 1]};
                        if (u[1] < 1.11f || u[0] > 2.89f) continue;
                        for (int k = 0; k < 4; k++) {
                            float uu = u[k == 1 || k == 2], y = k < 2 ? SILL : glassTop(tip, uu);
                            gfxVertex3f(f.x + f.ax * uu + f.nx * in, y, f.z + f.az * uu + f.nz * in);
                        }
                    }
                    lancet(&f, tip, lit);
                    if (lit) for (int s = 0; s < 6; s++) { float u = 1.25f + s * 0.3f; sheet(&f, u, SILL, glassTop(tip, u), 0.032f); }
                } else if (wallKind(i, j) == 'M' && top > 10) {
                    /* over the wall instead of through it: a stone ring hides the edge */
                    float cy = top * 0.64f, R = 1.8f;
                    Face o = f;
                    o.x += f.nx * 0.44f; o.z += f.nz * 0.44f;
                    for (int k = 0; k < 24; k++)
                        for (int band = 0; band < 2; band++) {
                            float a0 = k * 6.2831853f / 24, a1 = a0 + 6.2831853f / 24, r0 = band ? R : 0, r1 = band ? R * 1.14f : R, d = band ? 0.10f : 0.03f;
                            float c = band ? 0.075f : 0.004f;
                            gfxColor3f(c, c, c * 1.1f);
                            const float q[4][2] = {{a0, r0}, {a1, r0}, {a1, r1}, {a0, r1}};
                            for (int e = 0; e < 4; e++) {
                                float u = 2 + cosf(q[e][0]) * q[e][1];
                                gfxVertex3f(f.x + f.ax * u + f.nx * d, cy + sinf(q[e][0]) * q[e][1], f.z + f.az * u + f.nz * d);
                            }
                        }
                    rose(&o, cy, R, lit);
                    if (lit) for (int s = 0; s < 7; s++) { float q = (s - 3) * 0.5f, e = sqrtf(R * R - q * q); sheet(&f, 2 + q, cy - e, cy + e, 0.04f); }
                }
            }
    gfxEnd();
    gfxMeshEnd();
    for (int k = 0; k < P->nhole; k++) {                       /* a slanting column through each hole */
        float hx = P->hole[k][0], hz = P->hole[k][1], r = P->hole[k][2] * 0.8f;
        float y = zoneH(zoneAt((int)(hx / H), (int)(hz / H)), hx, hz);
        for (int s = 0; s < 16; s++) {
            float a0 = s * 6.2831853f / 16, a1 = a0 + 6.2831853f / 16, x0 = hx + cosf(a0) * r, z0 = hz + sinf(a0) * r, x1 = hx + cosf(a1) * r, z1 = hz + sinf(a1) * r;
            bv(x0, y, z0, C, 0.07f); bv(x1, y, z1, C, 0.07f);
            bv(x1 + DX * y, 0.03f, z1 + DZ * y, C, 0.012f); bv(x0 + DX * y, 0.03f, z0 + DZ * y, C, 0.012f);
            float cx = hx + DX * y, cz = hz + DZ * y;           /* the pool on the floor, bright in the middle */
            bv(cx, 0.03f, cz, C, 0.30f); bv(cx, 0.03f, cz, C, 0.30f); bv(x1 + DX * y, 0.03f, z1 + DZ * y, C, 0.05f); bv(x0 + DX * y, 0.03f, z0 + DZ * y, C, 0.05f);
        }
    }
}

void churchGlass(float flash) {
    gfxDisable(GL_TEXTURE_2D);
    gfxShadeModel(GL_FLAT);
    gfxMeshDraw(glassList);
    if (flash > 0.05f) {                                       /* lightning outside: the saints light up */
        gfxEnable(GL_BLEND);
        gfxBlendFunc(GL_ONE, GL_ONE);
        gfxDepthMask(GL_FALSE);
        gfxEnable(GL_POLYGON_OFFSET_FILL);
        gfxPolygonOffset(-1, -1);
        gfxMeshDraw(glassList);
        gfxDisable(GL_POLYGON_OFFSET_FILL);
        gfxDepthMask(GL_TRUE);
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gfxDisable(GL_BLEND);
    }
    gfxEnable(GL_TEXTURE_2D);
    gfxShadeModel(GL_SMOOTH);
}

/* called with additive blending on and depth writes off */
void churchBeams(float k) {
    gfxDisable(GL_TEXTURE_2D);
    gfxShadeModel(GL_SMOOTH);
    gfxEnable(GL_POLYGON_OFFSET_FILL);
    gfxPolygonOffset(-1, -2);
    gfxBegin(GL_QUADS);
    for (int n = 0; n < nbeam; n++) {
        const GV *v = &beam[n];
        gfxColor4f(v->r, v->g, v->b, fminf(1, v->a * k));
        gfxVertex3f(v->x, v->y, v->z);
    }
    gfxEnd();
    gfxDisable(GL_POLYGON_OFFSET_FILL);
    gfxEnable(GL_TEXTURE_2D);
}
