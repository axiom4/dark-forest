/* DARK FOREST MAPS (loaded from assets/maps/, legend and format
 * in assets/maps/README.md), collisions, utilities and level reset.
 *
 * Trees/tombstones/boulders are Props with circular collision: they block
 * movement, line of sight and bullets → they work as cover. */
#include "forest.h"

/* Maps live in assets/maps/01.map, 02.map, ... (read at startup,
 * in order until a number is missing). Format in assets/maps/README.md. */
typedef struct {
    char name[64];
    LvP par;
    char grid[MAPH][MAPW + 1];
    const char *rows[MAPH];
    char wave[MAXWAVES][WAVELEN + 1];
    int nwave;
    char wall[MAPH][MAPW];        /* indoors: 'W' or 'M' */
} LevelDef;

static LevelDef lvls[MAXLEVELS];
int nlevels;

/* reads "key v1 v2 v3" into a vector of n floats (0..1, fogend 5..200) */
static int readVec(const char *s, float *v, int n, float lo, float hi) {
    char *e;
    for (int k = 0; k < n; k++) {
        v[k] = strtof(s, &e);
        if (e == s || !(v[k] >= lo && v[k] <= hi)) return 0;         /* the negation also stops nan */
        s = e;
    }
    return 1;
}

/* "weather fog rain storm": allowed types, the first is the starting one */
static int readWeather(char *s, LvP *p) {
    for (char *w = strtok(s, " \t"); w; w = strtok(NULL, " \t")) {
        int k = weatherKind(w);
        if (k < 0) return 0;
        if (!p->wxMask) p->wxFirst = k + 1;
        p->wxMask |= 1u << k;
    }
    return p->wxMask != 0;
}

/* "vault x0 z0 x1 z1 spring crown x|z arches", in cells and meters */
static int readVault(const char *s, LvP *p) {
    float v[6]; char dir; int n;
    if (p->nvault == MAXVAULT || sscanf(s, "%f %f %f %f %f %f %c %d", v, v + 1, v + 2, v + 3, v + 4, v + 5, &dir, &n) != 8) return 0;
    for (int k = 0; k < 4; k++) if (!(v[k] >= 0 && v[k] <= MAPW)) return 0;
    if (!(v[0] < v[2] && v[1] < v[3] && v[4] >= 2.5f && v[4] < v[5] && v[5] <= 40) || (dir != 'x' && dir != 'z') || n < 1 || n > MAPW) return 0;
    p->vault[p->nvault++] = (Vault){v[0] * T, v[1] * T, v[2] * T, v[3] * T, v[4], v[5], dir == 'z', n};
    return 1;
}

static int readHole(const char *s, LvP *p) {
    float *h = p->hole[p->nhole];
    if (p->nhole == MAXHOLE || sscanf(s, "%f %f %f", h, h + 1, h + 2) != 3 || !(h[0] >= 0 && h[0] <= MAPW && h[1] >= 0 && h[1] <= MAPH && h[2] > 0 && h[2] <= 8)) return 0;
    h[0] *= T; h[1] *= T;
    p->nhole++;
    return 1;
}

static int loadLevel(const char *path, LevelDef *L) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    static const LvP def = {{0.10f, 0.14f, 0.17f}, 46, {0.01f, 0.02f, 0.05f}, {0.80f, 0.86f, 0.80f},
                            {1.00f, 0.55f, 0.22f}, {0.50f, 0.62f, 0.82f}, .wxMask = 0};
    memset(L, 0, sizeof(*L));
    L->par = def;
    snprintf(L->name, sizeof(L->name), "%s", path);
    char line[256];
    int row = -1, ok = 1, start = 0, ln = 0;
    while (fgets(line, sizeof(line), f)) {
        ln++;
        line[strcspn(line, "\r\n")] = 0;
        if (row >= 0) {                                   /* grid rows */
            if (row >= MAPH) { if (line[0]) { fprintf(stderr, "%s:%d: more than %d rows\n", path, ln, MAPH); ok = 0; } continue; }
            int n = (int)strlen(line);
            if (n != MAPW) { fprintf(stderr, "%s:%d: the row has %d characters, %d needed\n", path, ln, n, MAPW); ok = 0; }
            for (int i = 0; i < MAPW; i++) {
                char c = i < n ? line[i] : '#';
                if (!strchr("#.~CdPxTtgOLEKDSRVhaqfwIbAWM", c)) {
                    fprintf(stderr, "%s:%d: unknown character '%c'\n", path, ln, c); ok = 0; c = '.';
                }
                if (row == 0 || row == MAPH - 1 || i == 0 || i == MAPW - 1) c = '#';   /* border always closed */
                if (c == 'P') start++;
                L->grid[row][i] = c;
            }
            row++;
            continue;
        }
        if (!line[0] || line[0] == '#') continue;
        char *v = strchr(line, ' ');
        if (v) *v++ = 0; else v = line + strlen(line);
        int good = 1;
        if (!strcmp(line, "name")) snprintf(L->name, sizeof(L->name), "%s", v);
        else if (!strcmp(line, "fog")) good = readVec(v, L->par.fog, 3, 0, 1);
        else if (!strcmp(line, "fogend")) good = readVec(v, &L->par.fogEnd, 1, 5, 200);
        else if (!strcmp(line, "zenith")) good = readVec(v, L->par.zen, 3, 0, 1);
        else if (!strcmp(line, "tint")) good = readVec(v, L->par.tint, 3, 0, 2);
        else if (!strcmp(line, "lantern")) good = readVec(v, L->par.lant, 3, 0, 2);
        else if (!strcmp(line, "moon")) good = readVec(v, L->par.moon, 3, 0, 2);
        else if (!strcmp(line, "weather")) good = readWeather(v, &L->par);
        else if (!strcmp(line, "roof")) good = readVec(v, &L->par.roof, 1, 2.5f, 40);
        else if (!strcmp(line, "vault")) good = readVault(v, &L->par);
        else if (!strcmp(line, "hole")) good = readHole(v, &L->par);
        else if (!strcmp(line, "wave")) {
            size_t n = strlen(v);
            good = L->nwave < MAXWAVES && n > 0 && n <= WAVELEN && strspn(v, "EKDSRV") == n;
            if (good) memcpy(L->wave[L->nwave++], v, n);
        }
        else if (!strcmp(line, "map")) row = 0;
        else { fprintf(stderr, "%s:%d: unknown key '%s'\n", path, ln, line); ok = 0; }
        if (!good) { fprintf(stderr, "%s:%d: invalid values for '%s'\n", path, ln, line); ok = 0; }
    }
    fclose(f);
    if (row < MAPH) { fprintf(stderr, "%s: the map has %d rows, %d needed\n", path, row < 0 ? 0 : row, MAPH); ok = 0; }
    if (start != 1) { fprintf(stderr, "%s: exactly one start 'P' is required (found %d)\n", path, start); ok = 0; }
    for (int j = 0; j < MAPH; j++) {
        L->rows[j] = L->grid[j];
        for (int i = 0; i < MAPW; i++) {
            char *c = &L->grid[j][i];
            if (*c == 'W' || *c == 'M') { L->wall[j][i] = *c; *c = 'C'; }
            if (*c == '#' && L->par.roof > 0) *c = 'C';       /* no forest indoors: solid stone up to the border */
        }
    }
    return ok ? 1 : -1;
}

int loadLevels(void) {
    nlevels = 0;
    for (int k = 1; k <= MAXLEVELS; k++) {
        char path[64];
        snprintf(path, sizeof(path), "assets/maps/%02d.map", k);
        int r = loadLevel(path, &lvls[nlevels]);
        if (r == 0) break;                                  /* missing number: end */
        if (r < 0) { fprintf(stderr, "%s: map discarded\n", path); continue; }
        nlevels++;
    }
    return nlevels;
}

const char *levelName(int l) { return nlevels ? lvls[(l < 0 ? 0 : l) % nlevels].name : ""; }
const char *levelWave(int l, int k) {
    const LevelDef *L = &lvls[nlevels ? l % nlevels : 0];
    return k >= 0 && k < L->nwave ? L->wave[k] : NULL;
}
const LvP *levelParams(void) { return &lvls[nlevels ? level % nlevels : 0].par; }

int wallKind(int i, int j) { return i < 0 || j < 0 || i >= MAPW || j >= MAPH || !nlevels ? 0 : lvls[level % nlevels].wall[j][i]; }

const char **levelMap;
int level, indoor;
Prop props[MAXPROP]; int nprop;
float portalX, portalZ;
int portalOpen;

/* spatial index: colliding props per cell */
#define CELLPROPS 12
static short cellProp[MAPH][MAPW][CELLPROPS];
static unsigned char cellNP[MAPH][MAPW];

/* ------------------------------------------------------------------ */
/* UTILITIES                                                           */

static unsigned long long rngS = 1;
void dfSrand(unsigned seed) { rngS = seed; }
int dfRand(void) { rngS = rngS * 6364136223846793005ULL + 1442695040888963407ULL; return (int)(rngS >> 33); }

float rndf(void) { return (float)rand() / 2147483647.0f; }

int cellChar(int i, int j) {
    if (i < 0 || i >= MAPW || j < 0 || j >= MAPH) return '#';
    return levelMap[j][i];
}

int doorAt(int i, int j) {
    for (int k = 0; k < ndoor; k++)
        if ((int)(doors[k].x / T) == i && (int)(doors[k].z / T) == j) return k;
    return -1;
}

int cellFree(float x, float z) { return cellFreeH(x, z, 0); }

/* like cellFree, but ignores props lower than footH (jump) */
int cellFreeH(float x, float z, float footH) {
    if (x < 0 || z < 0) return 0;
    int i = (int)(x / T), j = (int)(z / T);
    char c = cellChar(i, j);
    if (c == '#' || c == 'C') return 0;
    if (c == 'd') { int k = doorAt(i, j); return k >= 0 && doors[k].open > 0.7f; }
    for (int jj = j - 1; jj <= j + 1; jj++)
        for (int ii = i - 1; ii <= i + 1; ii++) {
            if (ii < 0 || jj < 0 || ii >= MAPW || jj >= MAPH) continue;
            for (int k = 0; k < cellNP[jj][ii]; k++) {
                Prop *p = &props[cellProp[jj][ii][k]];
                if (p->h <= footH) continue;
                float dx = x - p->x, dz = z - p->z;
                if (dx * dx + dz * dz < p->r * p->r) return 0;
            }
        }
    return 1;
}

int cellWall(int i, int j) {
    int c = cellChar(i, j);
    if (c == 'd') { int k = doorAt(i, j); return k < 0 || doors[k].open <= 0.7f; }
    return c == '#' || c == 'C';
}

int propsNear(float x, float z, Prop **out) {
    int i = (int)(x / T), j = (int)(z / T), n = 0;
    for (int jj = j - 1; jj <= j + 1; jj++)
        for (int ii = i - 1; ii <= i + 1; ii++) {
            if (ii < 0 || jj < 0 || ii >= MAPW || jj >= MAPH) continue;
            for (int k = 0; k < cellNP[jj][ii]; k++) out[n++] = &props[cellProp[jj][ii][k]];
        }
    return n;
}

int surfaceStone(float x, float z) {
    int i = (int)(x / T), j = (int)(z / T);
    char c = (char)cellChar(i, j);
    if (c == 'C' || c == 'd') return 1;
    float best = 1e9f; int stone = indoor;
    for (int jj = j - 1; jj <= j + 1; jj++)
        for (int ii = i - 1; ii <= i + 1; ii++) {
            if (ii < 0 || jj < 0 || ii >= MAPW || jj >= MAPH) continue;
            for (int k = 0; k < cellNP[jj][ii]; k++) {
                Prop *p = &props[cellProp[jj][ii][k]];
                float dx = x - p->x, dz = z - p->z, d = dx * dx + dz * dz;
                if (d < best) { best = d; stone = p->type == PR_GRAVE || p->type == PR_ROCK || p->type == PR_PILLAR || p->type == PR_ALTAR; }
            }
        }
    return stone;
}

int losFree(float x0, float z0, float x1, float z1) {
    float dx = x1 - x0, dz = z1 - z0;
    float d = sqrtf(dx * dx + dz * dz);
    if (d < 0.01f) return 1;
    dx /= d; dz /= d;
    for (float s = 0.4f; s < d - 0.4f; s += 0.4f)
        if (!cellFree(x0 + dx * s, z0 + dz * s)) return 0;
    return 1;
}

void setMsg(const char *m) { snprintf(hudMsg, sizeof(hudMsg), "%s", m); msgT = 2.2f; }

/* ------------------------------------------------------------------ */
/* OBJECTS                                                             */

static Prop *addProp(int type, float x, float z, float r, float s) {
    if (nprop >= MAXPROP) return 0;
    Prop *p = &props[nprop];
    p->type = type; p->var = rand() % (type == PR_PINE || type == PR_DEAD ? TREEVARS : 3);
    p->x = x; p->z = z; p->r = r * s; p->s = s;
    p->rot = rndf() * 360.0f;
    switch (type) {                  /* height that can be jumped over */
    case PR_GRAVE: p->h = p->var == 2 ? 1.75f : 1.15f; break;
    case PR_ROCK:  p->h = 0.5f * s; break;
    case PR_STUMP: p->h = 0.55f * s; break;
    case PR_LOG: case PR_COLL: p->h = 0.7f; break;
    default:       p->h = 99; break;  /* trees, lanterns */
    }
    int i = (int)(x / T), j = (int)(z / T);
    if (r > 0 && i >= 0 && j >= 0 && i < MAPW && j < MAPH &&
        cellNP[j][i] < CELLPROPS)
        cellProp[j][i][cellNP[j][i]++] = (short)nprop;
    nprop++;
    return p;
}

/* distance (in cells, max 4) to the nearest free cell */
static int edgeDist(int i, int j) {
    for (int r = 0; r <= 3; r++)
        for (int jj = j - r; jj <= j + r; jj++)
            for (int ii = i - r; ii <= i + r; ii++) {
                int c = cellChar(ii, jj);
                if (c != '#') return r;
            }
    return 4;
}

static void spawnProps(void) {
    nprop = 0;
    memset(cellNP, 0, sizeof(cellNP));
    for (int j = -3; j < MAPH + 3; j++)
        for (int i = -3; i < MAPW + 3; i++) {
            char c = (char)cellChar(i, j);
            float x0 = i * T, z0 = j * T;
            float jx = x0 + 0.6f + rndf() * (T - 1.2f), jz = z0 + 0.6f + rndf() * (T - 1.2f);
            if (c == 'w') c = '.';                    /* open ground: the forest is the same with or without it */
            if (c == '#') {
                if (indoor) continue;
                /* thick forest at the edge: more trees near the path */
                int ed = edgeDist(i, j);
                if (ed > 3) continue;
                int n = ed == 1 ? 3 : 1;
                for (int k = 0; k < n; k++) {
                    /* one draw per statement: the order of evaluation of arguments differs between compilers (Mac / Windows forests) */
                    int type = rndf() < 0.65f ? PR_PINE : PR_DEAD;
                    float px = x0 + rndf() * T, pz = z0 + rndf() * T, ps = 0.8f + rndf() * 0.6f;
                    addProp(type, px, pz, 0, ps);
                }
                continue;
            }
            switch (c) {
            case 'T': addProp(PR_PINE, jx, jz, 0.55f, 0.9f + rndf() * 0.4f); break;
            case 't': addProp(PR_DEAD, jx, jz, 0.45f, 0.8f + rndf() * 0.5f); break;
            case 'g': {
                float gx = x0 + T / 2 + (rndf() - 0.5f) * 0.8f, gz = z0 + T / 2 + (rndf() - 0.5f) * 0.8f;
                addProp(PR_GRAVE, gx, gz, 0.5f, 1.0f); break;
            }
            case 'O': addProp(PR_ROCK, jx, jz, 1.1f, 0.8f + rndf() * 0.5f); break;
            case 'L': addProp(PR_LANTERN, jx, jz, 0.25f, 1.0f); break;
            case 'x': portalX = x0 + T / 2; portalZ = z0 + T / 2; break;
            case 'I': { Prop *p = addProp(PR_PILLAR, x0 + T / 2, z0 + T / 2, 0.8f, 1.0f); if (p) p->rot = 0; break; }
            case 'A': {
                Prop *p = addProp(PR_ALTAR, x0 + T / 2, z0 + T / 2, 0, 1.0f);
                if (p) p->rot = 0;
                for (int k = -1; k <= 1; k++) if ((p = addProp(PR_COLL, x0 + T / 2 + k * 0.9f, z0 + T / 2, 0.7f, 1.0f))) p->h = 1.05f;
                break;
            }
            case 'b':                                 /* two pews, facing the altar (+z); some knocked askew */
                for (int q = -1; q <= 1; q += 2) {
                    float turn = rndf() < 0.2f ? 40.0f : 8.0f, a = (rndf() - 0.5f) * turn;
                    Prop *p = addProp(PR_PEW, x0 + T / 2 + (rndf() - 0.5f) * 0.3f, z0 + T / 2 + q, 0, 1.0f);
                    if (!p) break;
                    p->rot = a;
                    for (int k = -2; k <= 2; k++)      /* close together: feet caught in the dips between them */
                        addProp(PR_COLL, p->x + cosf(a / 57.29578f) * k * 0.65f, p->z - sinf(a / 57.29578f) * k * 0.65f, 0.38f, 1.0f);
                }
                break;
            default: break;
            }
            if (indoor) continue;
            /* decorations that also serve as cover: stumps and fallen logs */
            if (c == '.' && rndf() < 0.06f) {
                addProp(PR_STUMP, jx, jz, 0.4f, 0.8f + rndf() * 0.5f);
            } else if (c == '.' && rndf() < 0.05f) {
                Prop *p = addProp(PR_LOG, x0 + T / 2, z0 + T / 2, 0, 1.0f);
                if (p) {          /* 3.4m long log: 3 collision circles */
                    float a = p->rot * 3.14159265f / 180.0f;
                    for (int k = -1; k <= 1; k++)
                        addProp(PR_COLL, p->x + sinf(a) * k * 1.2f,
                                p->z + cosf(a) * k * 1.2f, 0.45f, 1.0f);
                }
            }
        }
}

/* monster of map letter c, in the slot of a sunk corpse or a new one; NULL = full */
int showGuide;

static int stone(int i, int j) {                 /* what the guide goes round: doors open, so they pass */
    int c = cellChar(i, j);
    return c == '#' || c == 'C';
}

/* can a body go straight from a to b without clipping a wall */
static int straight(float ax, float az, float bx, float bz) {
    float dx = bx - ax, dz = bz - az, d = hypotf(dx, dz);
    if (d < 1e-3f) return 1;
    float sx = -dz / d * 0.4f, sz = dx / d * 0.4f;
    for (int k = 0, n = (int)(d * 4) + 1; k <= n; k++) {
        float x = ax + dx * k / n, z = az + dz * k / n;
        for (int s = -1; s <= 1; s++)
            if (stone((int)((x + s * sx) / T), (int)((z + s * sz) / T))) return 0;
    }
    return 1;
}

int monArrow(float *ang) {
    static int q[MAPW * MAPH], prev[MAPW * MAPH], who[MAPW * MAPH];
    for (int c = 0; c < MAPW * MAPH; c++) prev[c] = who[c] = -1;
    Mon *m = 0;
    float best = 1e30f;
    for (int i = 0; i < nmon; i++) {                     /* a faded wraith or a buried ghoul counts too */
        if (!mons[i].alive) continue;
        int c = (int)(mons[i].z / T) * MAPW + (int)(mons[i].x / T);
        if (c >= 0 && c < MAPW * MAPH) who[c] = i;
        float d = hypotf(mons[i].x - playerX, mons[i].z - playerZ);
        if (d < best) { best = d; m = &mons[i]; }      /* as the crow flies, if none can be walked to */
    }
    if (!m && !portalOpen) return 0;                  /* between two hordes: nowhere to go */
    float tx = m ? m->x : portalX, tz = m ? m->z : portalZ;
    int way = m ? -1 : (int)(portalZ / T) * MAPW + (int)(portalX / T);   /* all freed: the exit */
    int start = (int)(playerZ / T) * MAPW + (int)(playerX / T);
    q[0] = prev[start] = start;
    for (int h = 0, n = 1; h < n; h++) {             /* flood from the player: the first monster met is the nearest on foot */
        int c = q[h];
        if (who[c] >= 0 || c == way) {
            if (who[c] >= 0) { tx = mons[who[c]].x; tz = mons[who[c]].z; }
            /* head for the farthest point of the path in a straight line */
            for (; c != start && !straight(playerX, playerZ, tx, tz); c = prev[c]) {
                tx = (c % MAPW + 0.5f) * T; tz = (c / MAPW + 0.5f) * T;
                if (prev[c] == start || straight(playerX, playerZ, tx, tz)) break;
            }
            break;
        }
        for (int d = 0; d < 4; d++) {
            int i = c % MAPW + (d == 0) - (d == 1), j = c / MAPW + (d == 2) - (d == 3);
            if (!stone(i, j) && prev[j * MAPW + i] < 0) { prev[j * MAPW + i] = c; q[n++] = j * MAPW + i; }
        }
    }
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw), dx = tx - playerX, dz = tz - playerZ;
    *ang = atan2f(dx * -fz + dz * fx, dx * fx + dz * fz);
    return 1;
}

Mon *addMon(char c, float x, float z) {
    int i = 0;
    while (i < nmon && (mons[i].alive || mons[i].die > 0)) i++;
    if (i == MAXMON) return NULL;
    if (i == nmon) nmon++;
    Mon *m = &mons[i];
    memset(m, 0, sizeof(*m));
    m->type = (int)(strchr("EKDSRV", c) - "EKDSRV");
    m->x = x; m->z = z; m->alive = 1;
    m->hp = m->maxhp = monStats[m->type].health;
    m->wanderA = rndf() * 6.28f;
    m->faceA = rndf() * 6.28f;
    m->rise = monStats[m->type].ghost || monStats[m->type].fly ? 0 : 1;   /* wraiths and winged beasts are not buried */
    const MonStats *st = &monStats[m->type];
    m->mode = st->ghost ? BODY_GHOST : st->fly ? BODY_FLY : BODY_WALK;
    m->mass = st->mass; m->r = st->radius; m->h = st->height;
    m->accel = st->accel; m->brake = fmaxf(st->accel, 7);   /* braking is easier than starting */
    m->quad = m->type == 2; m->ground = 1;
    m->phase = rndf() * 5.0f;
    m->groanT = 2 + rndf() * 6;
    m->roost = -rndf() * 20;             /* perchers do not all do it as a flock */
    return m;
}

/* souls still to free before the portal opens: the living ones and the hordes to come */
int soulsLeft(void) {
    int left = 0;
    for (int i = 0; i < nmon; i++) left += mons[i].alive;
    const char *w;
    for (int k = horde; (w = levelWave(level, k)); k++) left += (int)strlen(w);
    return left;
}

/* A horde: one monster per letter of w, on random free cells the player can
 * reach, 10 to 30 m away. They rise at once and already know where you are. */
void spawnHorde(const char *w) {
    static int q[MAPW * MAPH], cand[MAPW * MAPH];
    static char seen[MAPW * MAPH];
    memset(seen, 0, sizeof(seen));
    int n = 1, nc = 0;
    q[0] = (int)(playerZ / T) * MAPW + (int)(playerX / T);
    seen[q[0]] = 1;
    for (int h = 0; h < n; h++)                      /* flood from the player: the border is all wall */
        for (int d = 0; d < 4; d++) {
            int i = q[h] % MAPW + (d == 0) - (d == 1), j = q[h] / MAPW + (d == 2) - (d == 3);
            if (!cellWall(i, j) && !seen[j * MAPW + i]) { seen[j * MAPW + i] = 1; q[n++] = j * MAPW + i; }
        }
    for (float lo = 10, hi = 30; nc < (int)strlen(w) && lo >= 4; lo -= 6, hi += 200) {   /* cramped: anywhere not on top of you */
        nc = 0;
        for (int h = 0; h < n; h++) {
            float cx = (q[h] % MAPW + 0.5f) * T, cz = (q[h] / MAPW + 0.5f) * T, d = hypotf(cx - playerX, cz - playerZ);
            if (d > lo && d < hi && cellFree(cx, cz)) cand[nc++] = q[h];
        }
    }
    for (; *w && nc > 0; w++) {
        int k = rand() % nc, c = cand[k];
        cand[k] = cand[--nc];
        Mon *m = addMon(*w, (c % MAPW + 0.5f) * T, (c / MAPW + 0.5f) * T);
        if (!m) break;
        m->y = groundH(m->x, m->z) + monStats[m->type].altitude;
        m->seen = 1;
        if (m->rise > 0) {
            m->rising = 1;
            fxBurst(FX_DIRT, m->x, groundH(m->x, m->z), m->z, 30);
            sfxRise(m->x, m->z);
        }
    }
}

/* ------------------------------------------------------------------ */
/* LEVEL / RESET                                                       */

void resetLevel(void) {
    srand(1000 + level * 77);           /* same forest at every attempt */
    levelMap = lvls[level % nlevels].rows;
    indoor = levelParams()->roof > 0;
    nmon = npick = ndoor = nproj = 0;
    playerX = playerZ = playerYaw = pitch = 0;
    health = 100; bullets = 50; shells = 20;
    owned[0] = owned[1] = 1; owned[2] = level > 0;   /* shortcut: restarting from level 2+ you already have the shotgun */
    owned[3] = level > 0;                            /* and the Defender */
    curWeapon = 1; atkCd = atkAnim = flashT = hurtT = 0;
    levelTime = 0;
    portalOpen = 0;
    musicTension = 0;

    spawnProps();

    for (int j = 0; j < MAPH; j++)
        for (int i = 0; i < MAPW; i++) {
            char c = levelMap[j][i];
            float cx = (i + 0.5f) * T, cz = (j + 0.5f) * T;
            if (c == 'P') { playerX = cx; playerZ = cz; playerYaw = 3.14159f; }
            else if (c == 'd' && ndoor < MAXDOOR) {
                doors[ndoor].x = cx; doors[ndoor].z = cz; doors[ndoor].open = 0;
                ndoor++;
            } else if (c == 'h' && npick < MAXPICK) {
                picks[npick].type = 0; picks[npick].x = cx; picks[npick].z = cz;
                picks[npick].taken = 0; picks[npick].respawn = 0; npick++;
            } else if ((c == 'q' || c == 'f') && npick < MAXPICK) {
                picks[npick].type = c == 'q' ? 2 : 3; picks[npick].x = cx; picks[npick].z = cz;
                picks[npick].taken = 0; picks[npick].respawn = 0; npick++;
            } else if (c == 'a' && npick < MAXPICK) {
                picks[npick].type = 1; picks[npick].x = cx; picks[npick].z = cz;
                picks[npick].taken = 0; picks[npick].respawn = 0; npick++;
            } else if (c && strchr("EKDSRV", c)) addMon(c, cx, cz);
        }
    for (int k = 0; k < MAPW * MAPH && npick < MAXPICK; k++)     /* after the others: saves number the pickups in this order */
        if (levelMap[k / MAPW][k % MAPW] == 'w')
            picks[npick++] = (Pickup){4, (k % MAPW + 0.5f) * T, (k / MAPW + 0.5f) * T, 0, 0};
    worldBuild();
    weatherReset();
    for (int i = 0; i < nmon; i++) mons[i].y = groundH(mons[i].x, mons[i].z) + monStats[mons[i].type].altitude;
    camY = groundH(playerX, playerZ) + 1.8f;
    resetPlayerMotion();
    char t[80];
    snprintf(t, sizeof(t), "%s", levelName(level));
    setMsg(t);
    msgT = 4.0f;
}
