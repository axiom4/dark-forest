/* 3D MONSTER MODELS — OBJ loader + part animation.
 *
 * The OBJ files (assets/models/monsters) are exported from Blender
 * (tools/gen_models.py): each part
 * of the body is an "o <name>" group.
 * On load the coordinates are rotated 180° around Y so
 * the final model space is: Y up, feet at y=0, FRONT +Z.
 *
 * All monsters are undead: staggering gait, arms stretched
 * forward, lolling head, nervous twitches, glowing red eyes,
 * rotten skin ("flesh" texture projected with glTexGen in model
 * space) and an additive spectral halo around the body.
 * The wraith (type 3, wraith.obj) is translucent and its cloak ripples.
 *
 * Animations are combinations of rotations around pivots declared
 * in assets/models/monsters/<name>.parts, one file per monster type. */
#include "forest.h"
#include "iqm.h"
#include "ragdoll.h"

/* ------------------------------------------------------------------ */
/* OBJECTS (MPart/Model types in forest.h)                              */

#define NMTYPES NMONTYPES
static const char *MNAMES[NMTYPES] = {"grunt", "knight", "dog_zombie", "wraith", "crow", "bat"};
const char *monName(int type) { return type >= 0 && type < NMTYPES ? MNAMES[type] : "?"; }
static Model models[NMTYPES];
static int modelReady[NMTYPES];

/* ------------------------------------------------------------------ */
/* PIVOTS + PART COLORS (assets/models/monsters/<name>.parts)          */

#define AN_STATIC  0
#define AN_LEGL    1   /* left leg            (X axis) */
#define AN_LEGR    2   /* right leg           (X axis) */
#define AN_ARML    3   /* left arm            (X axis) */
#define AN_ARMR    4   /* right arm + weapon  (X axis) */
#define AN_HEAD    5   /* head                (X axis + roll) */
#define AN_TORSO   6   /* torso               (X axis) */
#define AN_BODY    7   /* quadruped body      (X axis, breathing) */
#define AN_TAIL    8   /* tail                (Y axis) */
#define AN_JAW     9   /* jaw: follows the head and opens (X axis) */
#define AN_CLOAK  10   /* cloak: ripples vertex by vertex (wraith) */
#define AN_REACH  11   /* sleeve reaching out towards the player (wraith) */
#define AN_WINGL  12   /* left wing: beats around the shoulder (Z axis) */
#define AN_WINGR  13   /* right wing */
static const char *ANAMES[] = {"static", "legL", "legR", "armL", "armR", "head",
                               "torso", "body", "tail", "jaw", "cloak", "reach", "wingL", "wingR"};

typedef struct {
    char part[32];
    float px, py, pz;      /* rotation pivot */
    int anim;
    float r, g, b;
    int glow;              /* 1 = emissive (no lighting, pulses) */
    int leg, foot;         /* jointed leg (index in legGeo, -1 = no); 1 = shoe or paw, rotates at the ankle; on the arm: hand */
    MPart shin;            /* half below the knee or elbow */
} Piece;

#define MAXPIECES 64
static Piece pieceTab[NMTYPES][MAXPIECES];
static int nPieces[NMTYPES];
/* .parts options: "texture <name> <repeats/m>" (detail projected
 * along the three axes instead of rotten skin), "halo 0" (no spectral halo) */
static char texName[NMTYPES][32];
static float texRep[NMTYPES];
static int noHalo[NMTYPES];
/* "knee <knee> <ankle>" (heights in m): jointed legs, see legs.c */
static LegGeo legGeo[NMTYPES][4];
static int nLegs[NMTYPES];
static float elbowY[NMTYPES];   /* "elbow <height>": when dead the arms bend there; 0 = they do not give way */
const LegGait monGait[3] = {
    {0.44f, 1.78f, 0.12f, {1, 0.75f}, {0, 0.5f}},                   /* the ghoul limps: the right leg takes short steps */
    {0.52f, 2.14f, 0.13f, {1, 0.80f}, {0, 0.5f}},
    {0.36f, 2.05f, 0.14f, {1, 1, 1, 1}, {0, 0, 0.5f, 0.5f}},        /* trot: diagonal paws */
};

static MPart *partFind(Model *md, const char *name);
static void buildLegs(int type, Model *md, float knee, float ankle);
static void buildArms(int type, Model *md);

/* lines "part px py pz animation r g b light"; warns if the parts of the
 * file and those of the model do not match */
static void loadParts(int type, Model *md) {
    char path[160], line[256];
    snprintf(path, sizeof(path), "assets/models/monsters/%s.parts", MNAMES[type]);
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "model: missing %s\n", path); return; }
    int ln = 0, n = 0;
    float knee = 0, ankle = 0;
    while (fgets(line, sizeof(line), f)) {
        ln++;
        char nm[32], an[16];
        Piece pc = {.leg = -1};
        int k = sscanf(line, "%31s %f %f %f %15s %f %f %f %d", nm, &pc.px, &pc.py, &pc.pz, an,
                       &pc.r, &pc.g, &pc.b, &pc.glow);
        if (k <= 0 || nm[0] == '#') continue;
        if (!strcmp(nm, "texture")) {
            if (sscanf(line, "%*s %31s %f", texName[type], &texRep[type]) != 2 || texRep[type] <= 0) {
                fprintf(stderr, "%s:%d: texture <name> <repeats>\n", path, ln);
                texName[type][0] = 0;
            }
            continue;
        }
        if (!strcmp(nm, "knee")) {
            if (sscanf(line, "%*s %f %f", &knee, &ankle) != 2 || ankle <= 0 || knee <= ankle) {
                fprintf(stderr, "%s:%d: knee <knee> <ankle>, in meters\n", path, ln);
                knee = 0;
            }
            continue;
        }
        if (!strcmp(nm, "elbow")) {
            if (sscanf(line, "%*s %f", &elbowY[type]) != 1 || elbowY[type] <= 0) {
                fprintf(stderr, "%s:%d: elbow <elbow>, in meters\n", path, ln);
                elbowY[type] = 0;
            }
            continue;
        }
        if (!strcmp(nm, "halo")) { int h = 1; sscanf(line, "%*s %d", &h); noHalo[type] = !h; continue; }
        if (k != 9) { fprintf(stderr, "%s:%d: 9 fields needed\n", path, ln); continue; }
        pc.anim = -1;
        for (int a = 0; a < (int)(sizeof(ANAMES) / sizeof(*ANAMES)); a++)
            if (!strcmp(an, ANAMES[a])) pc.anim = a;
        if (pc.anim < 0) { fprintf(stderr, "%s:%d: unknown animation '%s'\n", path, ln, an); continue; }
        if (n >= MAXPIECES) { fprintf(stderr, "%s:%d: too many parts (max %d)\n", path, ln, MAXPIECES); break; }
        MPart *mp = partFind(md, nm);
        if (!mp || !mp->ntri) fprintf(stderr, "%s:%d: part '%s' missing from the model\n", path, ln, nm);
        snprintf(pc.part, sizeof(pc.part), "%s", nm);
        pieceTab[type][n++] = pc;
    }
    fclose(f);
    nPieces[type] = n;
    if (knee > 0) buildLegs(type, md, knee, ankle);
    if (elbowY[type] > 0) buildArms(type, md);
    for (int i = 0; i < md->nparts; i++) {
        if (!md->parts[i].ntri) continue;
        int used = 0;
        for (int j = 0; j < n; j++) used |= !strcmp(pieceTab[type][j].part, md->parts[i].name);
        if (!used) fprintf(stderr, "%s: model part '%s' not listed (it is not drawn)\n",
                           path, md->parts[i].name);
    }
}

#define MAXPARTS ((int)(sizeof(((Model *)0)->parts) / sizeof(MPart)))

static MPart *partAdd(Model *md, const char *name) {
    if (md->nparts >= MAXPARTS) return &md->parts[MAXPARTS - 1];
    MPart *p = &md->parts[md->nparts++];
    snprintf(p->name, 32, "%s", name);
    p->ntri = 0; p->data = 0; p->rgb = 0; p->list = 0;
    return p;
}

static MPart *partFind(Model *md, const char *name) {
    for (int k = 0; k < md->nparts; k++)
        if (!strcmp(md->parts[k].name, name)) return &md->parts[k];
    return 0;
}

/* splits a part at height y; straddling triangles stay in both, so bending does not open a gap */
static void splitAt(MPart *up, MPart *low, float y, float over) {
    int nu = 0;
    low->data = malloc((size_t)up->ntri * 18 * sizeof(float));
    if (up->rgb) low->rgb = malloc((size_t)up->ntri * 3 * sizeof(float));
    for (int t = 0; t < up->ntri; t++) {
        float *d = up->data + t * 18, cy = (d[1] + d[7] + d[13]) / 3;
        if (cy < y + over) {
            memcpy(low->data + low->ntri * 18, d, 18 * sizeof(float));
            if (up->rgb) memcpy(low->rgb + low->ntri * 3, up->rgb + t * 3, 3 * sizeof(float));
            low->ntri++;
        }
        if (cy > y - over) {
            memmove(up->data + nu * 18, d, 18 * sizeof(float));
            if (up->rgb) memmove(up->rgb + nu * 3, up->rgb + t * 3, 3 * sizeof(float));
            nu++;
        }
    }
    up->ntri = nu;
}

void modelSplit(Model *md, const char *name, const char *low, float y) {
    if (partFind(md, low) || !partFind(md, name)) return;
    MPart *l = partAdd(md, low);
    splitAt(partFind(md, name), l, y, 0.02f);
}

/* mean z of the part around height y */
static float midZ(const MPart *p, float y) {
    float s = 0;
    int n = 0;
    for (int i = 0; i < p->ntri * 3; i++)
        if (fabsf(p->data[i * 6 + 1] - y) < 0.06f) { s += p->data[i * 6 + 2]; n++; }
    return n ? s / n : 0;
}

/* one leg for each pivot with legL/legR animation; left ones first, as in monGait */
static void buildLegs(int type, Model *md, float knee, float ankle) {
    for (int pass = AN_LEGL; pass <= AN_LEGR; pass++)
        for (int i = 0; i < nPieces[type]; i++) {
            Piece *pc = &pieceTab[type][i];
            MPart *p = partFind(md, pc->part);
            if (pc->anim != pass || !p || !p->ntri) continue;
            float top = -1e9f, low = 1e9f;
            for (int k = 0; k < p->ntri * 3; k++) { top = fmaxf(top, p->data[k * 6 + 1]); low = fminf(low, p->data[k * 6 + 1]); }
            pc->foot = top < knee && low < ankle;
            int l = 0;
            while (l < nLegs[type] && (fabsf(legGeo[type][l].hx - pc->px) > 1e-5f || fabsf(legGeo[type][l].hz - pc->pz) > 1e-5f)) l++;
            if (l == nLegs[type]) {
                if (l == 4 || pc->foot) { fprintf(stderr, "%s: part '%s' has no leg\n", MNAMES[type], pc->part); continue; }
                LegGeo *g = &legGeo[type][nLegs[type]++];
                *g = (LegGeo){pc->px, pc->py, pc->pz, knee, midZ(p, knee), ankle, midZ(p, ankle), 1};
                if (g->kz < (g->hz + g->az) / 2 - 0.02f) g->bend = -1;      /* dog elbow: bends backwards */
            }
            pc->leg = l;
            if (!pc->foot) splitAt(p, &pc->shin, knee, 0.05f);
        }
}

/* arms: parts straddling the elbow are split, those fully below follow the forearm */
static void buildArms(int type, Model *md) {
    for (int i = 0; i < nPieces[type]; i++) {
        Piece *pc = &pieceTab[type][i];
        MPart *p = partFind(md, pc->part);
        if ((pc->anim != AN_ARML && pc->anim != AN_ARMR) || !p || !p->ntri) continue;
        float top = -1e9f;
        for (int k = 0; k < p->ntri * 3; k++) top = fmaxf(top, p->data[k * 6 + 1]);
        pc->foot = top < elbowY[type];
        if (!pc->foot) splitAt(p, &pc->shin, elbowY[type], 0.05f);
    }
}

/* Rotate 180° around Y: (x,y,z) → (-x,y,-z). Needed because Blender
 * exports the model front on -Z and we want the front on +Z. */
#define BAKEX(x) (-(x))
#define BAKEZ(z) (-(z))

/* z_paws / z_claws contain all four paws: each triangle
 * goes into the sub-part of its quadrant (F/B = front/back, L/R). The
 * same for the bone splinters of the paws, the lower part of z_spine. */
static MPart *splitTarget(Model *md, MPart *cur, float cx, float cy, float cz) {
    if (strcmp(cur->name, "z_paws") && strcmp(cur->name, "z_claws") && (strcmp(cur->name, "z_spine") || cy > 0.6f)) return cur;
    char name[32];
    snprintf(name, sizeof(name), "%s_%c%c", cur->name,
             cz > 0 ? 'F' : 'B', cx > 0 ? 'L' : 'R');
    MPart *p = partFind(md, name);
    return p ? p : partAdd(md, name);
}

/* Reads with objParse (objmesh.c); each "o"/"g" group is a part, in file
 * order. withColor: one color per triangle from the material Kd (r<0 =
 * none). Not for monsters: drawMonModel decides their color. */
static Model *modelParse(const char *path, int withColor) {
    ObjMesh o;
    if (!objParse(path, &o)) { objFree(&o); return 0; }
    Model *md = calloc(1, sizeof(Model));
    int *dst = malloc(sizeof(int) * (size_t)o.ntri), *gpart = malloc(sizeof(int) * (size_t)(o.ng + 1));
    if (!md || !dst || !gpart) { free(md); free(dst); free(gpart); objFree(&o); return 0; }
    int cnt[MAXPARTS] = {0}, col[MAXPARTS] = {0}, g = 0;
    /* 1: destination part of each triangle (paws are split by quadrant) */
    for (int t = 0; t < o.ntri; t++) {
        while (g <= o.grp[t]) { gpart[g] = (int)(partAdd(md, o.gname[g]) - md->parts); g++; }
        dst[t] = -1;
        if (o.grp[t] < 0) continue;                      /* faces before any o/g */
        const float *d = o.v + (size_t)t * 33;
        MPart *p = splitTarget(md, &md->parts[gpart[o.grp[t]]],
                               BAKEX(d[0] + d[11] + d[22]), (d[1] + d[12] + d[23]) / 3, BAKEZ(d[2] + d[13] + d[24]));
        dst[t] = (int)(p - md->parts);
        cnt[dst[t]]++;
        col[dst[t]] |= withColor && o.mat[t] >= 0;
    }
    while (g < o.ng) partAdd(md, o.gname[g++]);           /* groups without faces at the end */
    for (int k = 0; k < md->nparts; k++) {
        MPart *p = &md->parts[k];
        if (cnt[k]) p->data = malloc((size_t)cnt[k] * 18 * sizeof(float));
        if (col[k]) p->rgb = malloc((size_t)cnt[k] * 3 * sizeof(float));
        if (cnt[k] && (!p->data || (col[k] && !p->rgb))) cnt[k] = 0, free(p->data), free(p->rgb), p->data = p->rgb = 0;
    }
    /* 2: copy rotated 180° around Y */
    for (int t = 0; t < o.ntri; t++) {
        if (dst[t] < 0 || !cnt[dst[t]]) continue;
        MPart *p = &md->parts[dst[t]];
        const float *s = o.v + (size_t)t * 33;
        float *d = p->data + (size_t)p->ntri * 18;
        for (int q = 0; q < 3; q++, s += 11, d += 6) {
            d[0] = BAKEX(s[0]); d[1] = s[1]; d[2] = BAKEZ(s[2]);
            d[3] = BAKEX(s[3]); d[4] = s[4]; d[5] = BAKEZ(s[5]);
        }
        if (p->rgb) {
            float *c = p->rgb + (size_t)p->ntri * 3;
            if (o.mat[t] >= 0) memcpy(c, o.m[o.mat[t]].kd, 3 * sizeof(float));
            else c[0] = -1, c[1] = c[2] = 0;
        }
        p->ntri++;
    }
    free(dst); free(gpart); objFree(&o);
    return md;
}

Model *modelGet(int type) {
    if (type < 0 || type >= NMTYPES) return 0;
    if (modelReady[type]) return &models[type];
    modelReady[type] = 1;
    char path[160];
    snprintf(path, sizeof(path), "assets/models/monsters/%s.obj", MNAMES[type]);
    Model *m = modelParse(path, 0);
    if (m) {
        models[type] = *m;
        free(m);
        if (!models[type].nparts)
            fprintf(stderr, "model: %s without parts\n", path);
    } else {
        fprintf(stderr, "model: loading failed %s\n", path);
    }
    loadParts(type, &models[type]);
    return &models[type];
}

/* Part geometry in a display list (compiled on the first
 * call): the zombie dog has ~40k triangles and is drawn twice. */
static void partBuild(MPart *p) {
    if (!p->list) {
        p->list = gfxMeshNew();
        gfxMeshBegin(p->list);
        gfxBegin(GL_TRIANGLES);
        const float *d = p->data;
        for (int t = 0; t < p->ntri; t++, d += 18) {
            if (p->rgb && p->rgb[t * 3] >= 0) gfxColor3fv(p->rgb + t * 3);
            gfxNormal3f(d[3], d[4], d[5]);  gfxVertex3f(d[0], d[1], d[2]);
            gfxNormal3f(d[9], d[10], d[11]); gfxVertex3f(d[6], d[7], d[8]);
            gfxNormal3f(d[15], d[16], d[17]); gfxVertex3f(d[12], d[13], d[14]);
        }
        gfxEnd();
        gfxMeshEnd();
    }
}
static void partDraw(MPart *p) {
    partBuild(p);
    gfxMeshDraw(p->list);
}

Model *weaponModel(int w) {
    static Model wm[4];
    static int ready[4];
    if (w < 0 || w > 3) return 0;
    if (!ready[w]) {
        ready[w] = 1;
        static const char *names[4] = {"weapons/w_axe", "weapons/w_pistol", "weapons/w_shotgun", "player/hero"};
        char path[160];
        snprintf(path, sizeof(path), "assets/models/%s.obj", names[w]);
        Model *m = modelParse(path, 1);
        if (m) { wm[w] = *m; free(m); }
        else fprintf(stderr, "model: loading failed %s\n", path);
    }
    return &wm[w];
}

void modelPart(Model *md, const char *name) {
    MPart *p = partFind(md, name);
    if (p && p->ntri) partDraw(p);
}

/* ------------------------------------------------------------------ */
/* ANIMATION                                                           */

/* nervous twitch: almost always 0, now and then a brief peak */
static float twitch(float t) {
    float s = sinf(t);
    return s > 0.97f ? (s - 0.97f) / 0.03f : 0;
}

/* Attack pose in a single number: from 0 to -1 while winding up (arms
 * raised, torso back), then the strike snaps to +0.6 (lunge) in 0.07s
 * and returns to 0 in recovery. */
static float attackPose(Mon *m) {
    if (!m->alive) return 0;
    if (m->wind > 0 && m->windMax > 0) {
        float w = 1 - m->wind / m->windMax;
        return -(w * w * (3 - 2 * w));
    }
    if (m->strike > 0) {
        float e = 1 - m->strike / STRIKE_TIME;
        return e < 0.3f ? -1.0f + 1.6f * (e / 0.3f) : 0.6f * (1 - (e - 0.3f) / 0.7f);
    }
    return 0;
}

int monArm(int type, float *shx, float *shy, float *arm, float *fore) {
    Model *md = modelGet(type);
    float low = 1e9f;
    for (int i = 0; md && elbowY[type] > 0 && i < nPieces[type]; i++) {
        Piece *pc = &pieceTab[type][i];
        MPart *p = pc->anim == AN_ARML ? partFind(md, pc->part) : 0;
        for (int k = 0; p && k < p->ntri * 3; k++) low = fminf(low, p->data[k * 6 + 1]);
        if (p) { *shx = pc->px; *shy = pc->py; }
    }
    if (low > 1e8f) return 0;
    *arm = *shy - elbowY[type]; *fore = elbowY[type] - low;
    return *arm > 0.1f && *fore > 0.1f;
}

/* head = first "head" part of the .parts; horn = tip of another part that rises above it */
void monHead(int type, float head[3], float *r, float horn[3]) {
    Model *md = modelGet(type);
    float lo[3], hi[3];
    int found = 0;
    *r = 0; horn[1] = 0;
    for (int i = 0; md && i < nPieces[type]; i++) {
        MPart *p = pieceTab[type][i].anim == AN_HEAD ? partFind(md, pieceTab[type][i].part) : 0;
        if (!p || !p->ntri) continue;
        for (int k = 0; k < p->ntri * 3; k++) {
            const float *v = p->data + k * 6;
            if (found) { if (v[1] > hi[1] + 0.05f && v[1] > horn[1]) { horn[0] = fabsf(v[0]); horn[1] = v[1]; horn[2] = v[2]; } continue; }
            for (int a = 0; a < 3; a++) { lo[a] = k ? fminf(lo[a], v[a]) : v[a]; hi[a] = k ? fmaxf(hi[a], v[a]) : v[a]; }
        }
        if (found) continue;
        found = 1;
        for (int a = 0; a < 3; a++) { head[a] = (lo[a] + hi[a]) / 2; *r += (hi[a] - lo[a]) / 6; }
    }
}

/* The dog you hold by the neck shakes itself: the body jerks sideways, back and
 * forth and up and down, at about 8 hits per second. It starts once the hands have
 * got their grip. Drawing and hands (player.c) use this same offset */
static float tugRnd(int k, int c) {                    /* -1..1, fixed for (k, c) */
    unsigned h = (unsigned)k * 374761393u + (unsigned)c * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffff) / 32767.5f - 1;
}

/* the struggle of the dog pinning you: yanks, not trembling. About every half second it picks where to pull
 * (sideways, forward/back, up/down, -1..1), snaps there in 0.1-0.4 s and stays put until the next one */
void dogTug(float out[3]) {
    float t = levelTime + 0.25f * sinf(0.9f * levelTime);  /* yanks at irregular intervals */
    int k = (int)floorf(t / 0.5f);
    float u = t - k * 0.5f, at = 0.10f + 0.15f * (tugRnd(k, 7) + 1), e = fminf(1, u / at);
    e = e * e * (3 - 2 * e);
    for (int i = 0; i < 3; i++) out[i] = tugRnd(k - 1, i) + (tugRnd(k, i) - tugRnd(k - 1, i)) * e;
}

/* seconds since the last bite (game.c bites at 0.4 s, then every second); before the first one it counts up to it */
static float sinceBite(const Mon *m) {
    float el = PIN_TIME - m->pin;
    return el < 0.4f ? el + 0.6f : fmodf(el - 0.4f, 1.0f);
}

/* the rhythm of the mauling (game.c bites at 0.4 s, then every second): open 0..1 = jaws spreading for the next
 * bite, env 0..1 = the thrashing right after one, worry -1..1 = the head whipping side to side in it (~6 Hz) */
static void pinBite(const Mon *m, float *open, float *env, float *worry) {
    float el = PIN_TIME - m->pin, u = sinceBite(m);
    *open = u > 0.6f ? fminf(sinf(fminf(1, (u - 0.6f) / 0.28f) * 1.5708f), (1 - u) / 0.1f) : 0;   /* spreads, then snaps shut in 0.1 s */
    *env = el > 0.4f && u > 0.1f && u < 0.65f ? sinf((u - 0.1f) / 0.55f * 3.14159f) : 0;
    *worry = *env * sinf((u - 0.1f) * 40);
}

/* the pounce: k 0..1 = leaving the ground (first 0.12 s), u 0 = taking off .. 1 = coming down on you */
static void leapPhase(const Mon *m, float *k, float *u) {
    *k = fmaxf(0, fminf(1, (LEAP_TIME - m->leapT) / 0.12f));
    *u = fmaxf(0, fminf(1, (3.4f - m->vy) / 6.8f));                  /* 3.4: take-off speed (game.c) */
}

/* a value going a -> b -> c as u goes 0 -> 0.5 -> 1 */
static float via(float a, float b, float c, float u) { return u < 0.5f ? a + (b - a) * u * 2 : b + (c - b) * (u * 2 - 1); }

int monHeld(const Mon *m, float off[3]) {
    if (!m->quad || !m->alive || m->pin <= 0) return 0;
    float k = fmaxf(0, fminf(1, (PIN_TIME - m->pin - 0.12f) / 0.2f)), tg[3];
    dogTug(tg);
    float fx = sinf(m->faceA), fz = cosf(m->faceA);
    float open, env, worry;
    pinBite(m, &open, &env, &worry);
    /* pulls sideways, lunges and draws back; thrashes your arm after each bite, tearing at it */
    float side = (0.06f * tg[0] + 0.07f * worry) * k, along = (0.06f * tg[1] - 0.06f * env) * k;
    off[0] = fz * side + fx * along;
    off[1] = (0.03f * tg[2] + 0.04f * env) * k;
    off[2] = -fx * side + fz * along;
    return 1;
}

/* model vector → world: turned like the dog, then tilted around the feet (leanRot in render.c) */
static void dogToWorld(const Mon *m, const float v[3], float out[3]) {
    float c = cosf(m->faceA), s = sinf(m->faceA);
    float p[3] = {v[0] * c + v[2] * s, v[1], -v[0] * s + v[2] * c};
    float a = m->pin > 0 ? 0 : sqrtf(m->tx * m->tx + m->tz * m->tz);   /* held on the ground it does not tilt (leanRot in render.c) */
    if (a < 1e-3f) { memcpy(out, p, sizeof(p)); return; }
    float kx = m->tz / a, kz = -m->tx / a, ca = cosf(a), sa = sinf(a), d = (kx * p[0] + kz * p[2]) * (1 - ca);
    out[0] = p[0] * ca + (-kz * p[1]) * sa + kx * d;
    out[1] = p[1] * ca + (kz * p[0] - kx * p[2]) * sa;
    out[2] = p[2] * ca + (kx * p[1]) * sa + kz * d;
}

static float PIN_HEAD = 0.9f;                      /* bowed head of the dog pinning you */
static void rotAxis(float v[3], float x, float y, float z, float a);

/* head of the dog pinning you: bowed on the arm, shaking, snapping at each bite. Drawing (AN_HEAD) and head points (dogPt) */
static float attackPose(Mon *m);
static float dogTug_(int i) { float tg[3]; dogTug(tg); return tg[i]; }
static void pinHead(const Mon *m, float *ang, float *roll, float *yaw) {
    float open, env, worry;
    pinBite(m, &open, &env, &worry);
    *ang = PIN_HEAD * fminf(1, (PIN_TIME - m->pin) / 0.4f) + 0.6f * 0.15f * attackPose((Mon *)m) + 0.08f * dogTug_(2);
    float pp = 1 - shoveT / 0.4f, hit = shoveT > 0 && pp > 0.22f ? sinf((pp - 0.22f) / 0.6f * 3.14159f) * (pp < 0.82f) : 0;   /* your punch (player.c) lands: the head snaps away */
    *ang -= 0.25f * hit;
    *roll = 0.20f * dogTug_(0) + 0.30f * worry - 0.35f * hit;
    *yaw = 0.35f * worry;
}

static int dogGrip(const Mon *m, float v[3]);

/* head point (head + (dx,dy,dz) in the model) in the world */
void dogPt(const Mon *m, float dx, float dy, float dz, float out[3]) {
    static float hd[3];
    static int have;
    if (!have) {
        float r, horn[3];
        monHead(m->type, hd, &r, horn);
        have = 1;
    }
    float v[3] = {hd[0] + dx, hd[1] + dy, hd[2] + dz}, p[3];
    if (m->pin > 0 && !dogGrip(m, v))                /* on top of you the point follows the bite; without skeleton, pinHead */
        for (int i = 0; i < nPieces[m->type]; i++) {
            const Piece *pc = &pieceTab[m->type][i];
            if (pc->anim != AN_HEAD) continue;
            float ang, roll, yaw;
            pinHead(m, &ang, &roll, &yaw);
            v[0] -= pc->px; v[1] -= pc->py; v[2] -= pc->pz;
            rotAxis(v, 1, 0, 0, ang);
            rotAxis(v, 0, 0, 1, roll);
            rotAxis(v, 0, 1, 0, yaw);
            v[0] += pc->px; v[1] += pc->py; v[2] += pc->pz;
            break;
        }
    dogToWorld(m, v, p);
    out[0] = m->x + p[0]; out[1] = m->y + 0.02f + p[1]; out[2] = m->z + p[2];
}

/* the neck: center of the cylinder between head and shoulders (radius 0.2 m), where the hands close */
void dogNeck(const Mon *m, float out[3]) { dogPt(m, 0, -0.02f, -0.22f, out); }

/* the mouth: between the teeth, where the dog bites the arm */
void dogMouth(const Mon *m, float out[3]) { dogPt(m, 0, -0.13f, 0.25f, out); }

/* across the mouth, towards the dog's left flank (+x of the model): where the bitten forearm goes */
void dogMouthSide(const Mon *m, float out[3]) { dogPt(m, 0.1f, -0.13f, 0.25f, out); }

/* brings model (x,y,z) into (o), with down towards w and front towards n (normal to w) */
static void aim(float x, float y, float z, const float o[3], const float w[3], const float n[3]) {
    GLfloat m[16] = {w[2] * n[1] - w[1] * n[2], w[0] * n[2] - w[2] * n[0], w[1] * n[0] - w[0] * n[1], 0,
                     -w[0], -w[1], -w[2], 0, n[0], n[1], n[2], 0, o[0], o[1], o[2], 1};
    gfxMultMatrixf(m);
    gfxTranslatef(-x, -y, -z);
}

/* dead: arm and forearm go where physics took elbow and hand */
static void armLimp(const Mon *m, Piece *pc, MPart *part) {
    int i = pc->anim == AN_ARMR;
    float l[3] = {i ? -m->shx : m->shx, m->shy, 0}, sh[3], w[3], u[3], f[3], n[3], q[3], o[3] = {pc->px, pc->py, pc->pz};
    bodyWorld(&m->b, l, sh);
    sh[1] += 0.08f * m->h * fminf(1, sqrtf(m->tx * m->tx + m->tz * m->tz));
    LegFrame fr = {0, 0, 0, 0, m->faceA, m->tx, m->tz};
    for (int k = 0; k < 3; k++) w[k] = (m->elb[i][k] - sh[k]) / m->arm;
    dirLocal(&fr, w, u);
    for (int k = 0; k < 3; k++) w[k] = (m->hand[i][k] - m->elb[i][k]) / m->fore;
    dirLocal(&fr, w, f);
    dirLocal(&fr, m->pole[i], n);
    if (!pc->foot) {
        gfxPushMatrix();
        aim(pc->px, pc->py, pc->pz, o, u, n);
        partDraw(part);
        gfxPopMatrix();
    }
    /* the forearm front rotates with the bend, then straightens along its direction */
    float c = f[0] * u[0] + f[1] * u[1] + f[2] * u[2], s = f[0] * n[0] + f[1] * n[1] + f[2] * n[2], d = 0, t = 0;
    for (int k = 0; k < 3; k++) { q[k] = n[k] * c - u[k] * s; d += q[k] * f[k]; }
    for (int k = 0; k < 3; k++) { q[k] -= f[k] * d; t += q[k] * q[k]; }
    t = sqrtf(fmaxf(t, 1e-8f));
    for (int k = 0; k < 3; k++) { q[k] /= t; o[k] += u[k] * m->arm; }
    aim(pc->px, elbowY[m->type], pc->pz, o, f, q);
    partDraw(pc->foot ? part : &pc->shin);
}

/* Rotation of a group, given the monster state.
 * Convention: positive rotation around X = lowers the front (+Z).
 * roll = extra roll around Z (lolling head, crooked torso). */
/* left wing angle (the right is opposite) and backward fold:
 * beating (~3 Hz) alternating with glides with wings slightly raised; diving
 * wings tucked high; perched wings along the back; dead wings dangling */
static float wingRoll(const Mon *m, float *fold) {
    float t = levelTime - (m->alive ? 0 : DIE_TIME - m->die), ph = m->x * 1.7f + m->z;
    float f = 0.12f + 0.62f * sinf(t * 19.0f + ph);
    if (monStats[m->type].flutter > 0) f = 0.05f + 0.8f * sinf(t * 31.0f + ph);   /* bat: never glides */
    else if (sinf(t * 0.45f + ph) > 0.35f && m->alive) f = 0.14f + 0.03f * sinf(t * 2.0f + ph);
    *fold = 0;
    if (m->alive && m->roost > 0 && m->y - groundH(m->x, m->z) < 0.15f) {   /* perched: shakes them now and then */
        f = 0.1f + (sinf(t * 1.3f + ph) > 0.97f ? 0.3f * sinf(t * 30.0f) : 0);
        *fold = 1.35f;
    }
    if (m->wind > 0 || m->strike > 0) f = 0.85f + 0.08f * sinf(t * 25.0f);
    if (!m->alive) f = -0.35f;
    return f;
}

static void animXform(int anim, Mon *m, float swing, float pose, float painP,
                      float *ang, float *roll, float *ay) {
    float t = levelTime - (m->alive ? 0 : DIE_TIME - m->die), ph = m->x * 1.7f + m->z;   /* dead it no longer moves */
    *ang = 0; *roll = 0; *ay = 0;
    switch (anim) {
    case AN_LEGL:  *ang = swing; break;
    case AN_LEGR:  *ang = -swing * 0.55f; break;        /* limping leg */
    case AN_ARML:                                       /* arm stretched forward */
        *ang = -1.25f - swing * 0.25f + 0.10f * sinf(t * 2.1f + ph);
        *roll = 0.10f * sinf(t * 1.3f + ph);
        if (m->type != 0) { *ang += pose; *roll -= pose * 0.25f; }   /* two arms down */
        *ang += 0.5f * painP;                                         /* hit: they give way */
        break;
    case AN_ARMR:
        *ang = -1.10f + swing * 0.25f + 0.10f * sinf(t * 1.7f + ph + 1);
        *ang += pose * (m->type == 0 ? 1.5f : 1.0f);   /* the ghoul throws with the right */
        if (m->type != 0) *roll = pose * 0.25f;
        *ang += 0.5f * painP;
        break;
    case AN_HEAD:
        *ang = -0.38f * painP + 0.12f
             + 0.08f * sinf(t * 1.1f + ph)
             + 0.35f * twitch(t * 0.9f + ph)            /* head twitch */
             + (m->type == 2 ? 0.6f * pose - 0.12f : 0.15f * pose);
        *roll = 0.28f * sinf(t * 0.7f + ph) + 0.25f * twitch(t * 1.3f + ph * 2);
        if (m->pin > 0) {
            float open, env, worry;
            pinHead(m, ang, roll, ay);
            pinBite(m, &open, &env, &worry);
            *ang -= 0.6f * open;      /* only drawn, not in dogPt: the jaws leave the arm, then slam back onto it */
            *ay += 0.65f * open;      /* cocked sideways: head on, the nose would hide the open mouth */
            *roll += 0.45f * open;
        }                                             /* bowed on the gauntlet, shaking it; the arm follows (player.c) */
        break;
    case AN_JAW:
        *ang = -(0.18f + 0.14f * sinf(t * 9.0f + ph) * (m->seen ? 1 : 0.3f)
                 + 0.5f * fabsf(pose));                /* jaws gaping */
        if (m->pin > 0) {                              /* on top of you: clamped on the gauntlet, chewing, then spread wide and snapped again */
            float open, env, worry;
            pinBite(m, &open, &env, &worry);
            *ang = -0.50f + 0.80f * open + 0.22f * env * fabsf(sinf(levelTime * 14));
        }
        break;
    case AN_TORSO:
        *ang = 0.22f + 0.3f * pose - 0.35f * painP + 0.05f * swing;
        *roll = 0.10f * sinf(m->walkT * 0.5f) + 0.06f;  /* bent and crooked */
        break;
    case AN_BODY:
        *ang = 0.04f * sinf(t * 2.4f + m->z) + 0.08f * swing + 0.25f * pose - 0.2f * painP;
        if (m->crouch > 0) *ang += 0.16f * fminf(1, (CROUCH_TIME - m->crouch) / 0.25f);   /* crouched: muzzle low */
        if (m->leapT > 0) {                                                           /* pounce: muzzle up, then down */
            float k, u;
            leapPhase(m, &k, &u);
            *ang += 0.16f * (1 - k) + k * via(-0.50f, -0.10f, 0.35f, u);              /* from the crouch, no snap */
        }
        *roll = 0.05f * sinf(m->walkT);
        break;
    case AN_TAIL:
        *ay = 0.35f * sinf(t * 3.0f + m->x * 2.0f) + 0.6f * twitch(t * 2.0f + ph);
        break;
    case AN_WINGL:
    case AN_WINGR: {
        float fold, f = wingRoll(m, &fold);
        *roll = anim == AN_WINGL ? f : -f;
        *ay = anim == AN_WINGL ? fold : -fold;
        break;
    }
    default: break;
    }
}

static void applyRot(float px, float py, float pz, float ang, float roll, float ay) {
    if (ang == 0 && roll == 0 && ay == 0) return;
    gfxTranslatef(px, py, pz);
    if (ay != 0)   gfxRotatef(ay * 57.29578f, 0, 1, 0);
    if (roll != 0) gfxRotatef(roll * 57.29578f, 0, 0, 1);
    if (ang != 0)  gfxRotatef(ang * 57.29578f, 1, 0, 0);
    gfxTranslatef(-px, -py, -pz);
}

/* pose of the jointed legs, same for drawing and aiming; returns how far
 * the body drops. Dead or while emerging: limp legs. Dog in the pounce: paws
 * stretched. Crouched before the pounce: hips drop and knees
 * bend (feet stay on the ground). Otherwise the gait from legs.c. */
static float monLegs(Mon *m, LegPose *legs) {
    int nl = nLegs[m->type];
    if (!nl) return 0;
    if (!m->alive || m->rise > 0) { legsLoose(legGeo[m->type], nl, monFold(m) + 0.06f, m->alive ? 0 : 0.12f, legs); return 0; }
    if (m->leapT > 0) {                              /* front paws: tucked, stretched, reaching down; hind: push, trail, swing under */
        float k, u;
        leapPhase(m, &k, &u);
        LegPose hind[4];
        legsReach(legGeo[m->type], nl, k * via(0.26f, 0.20f, 0.04f, u), k * via(-0.06f, 0.48f, 0.44f, u), legs);
        legsReach(legGeo[m->type], nl, k * via(0.00f, 0.14f, 0.24f, u), k * via(0.40f, 0.30f, -0.16f, u), hind);
        for (int i = 0; i < nl; i++) if (legGeo[m->type][i].hz < 0) legs[i] = hind[i];
        return 0;
    }
    float c = m->crouch > 0 ? 0.2f * fminf(1, (CROUCH_TIME - m->crouch) / 0.25f) : 0;
    LegFrame fr = {m->x, m->y + 0.02f - c, m->z, m->y, m->faceA, m->tx, m->tz};
    return c + legsWalk(&fr, legGeo[m->type], &monGait[m->type], nl, m->walkT * 0.8f, m->vx, m->vz, m->moving, legs);
}

/* step, lunge and pain: animation inputs, same for drawing and aiming */
static void animInputs(Mon *m, float *swing, float *pose, float *painP) {
    float moveAmt = m->moving;
    *swing = cosf(m->walkT * 0.8f) * 0.515f * moveAmt + 0.06f * sinf(m->phase * 1.4f) * (1 - moveAmt);
    *pose = attackPose(m);
    if (m->pin > 0) *pose *= 0.15f;                  /* on top of you the bite is a snap of the jaws: the full lunge would go inside the camera */
    *painP = (m->pain > 0) ? fminf(1.0f, m->pain / 0.18f) : 0;
    if (!m->alive) { *swing = 0; *painP = 0; }       /* dead: the limbs give way */
}

/* rotation of v around the unit axis (x, y, z), like gfxRotatef */
static void rotAxis(float v[3], float x, float y, float z, float a) {
    float c = cosf(a), s = sinf(a), d = (x * v[0] + y * v[1] + z * v[2]) * (1 - c);
    float cx = y * v[2] - z * v[1], cy = z * v[0] - x * v[2], cz = x * v[1] - y * v[0];
    v[0] = v[0] * c + cx * s + x * d; v[1] = v[1] * c + cy * s + y * d; v[2] = v[2] * c + cz * s + z * d;
}

/* rippling cloak vertex: the hem swells and frays.
 * Returns how close it is to the hem (0 shoulders, 1 transparent hem) */
static float cloakVertex(const float *d, float t, float sc, float o[3]) {
    float rad = sqrtf(d[0] * d[0] + d[2] * d[2]);
    float v = fminf(1, fmaxf(0, (rad - 0.18f) / 0.62f));
    float an = atan2f(d[2], d[0]), seg = an * 16 / 6.2831853f;
    float wave = sinf(t * 2.2f + an * 2 + v * 4) * 0.08f * v;
    float tat = v * v * 0.25f * sinf(t * 3 + seg * 1.7f);
    float s = (rad + wave) / fmaxf(rad, 1e-4f) * sc;
    o[0] = d[0] * s; o[1] = d[1] + tat; o[2] = d[2] * s;
    return v;
}

/* leg joint like joint() in legs.c: pitch, then roll, around (x, y, z) */
static void joint3(float v[3], float x, float y, float z, float pitch, float roll) {
    v[0] -= x; v[1] -= y; v[2] -= z;
    if (pitch != 0) rotAxis(v, 1, 0, 0, pitch);
    if (roll != 0) rotAxis(v, 0, 0, 1, roll);
    v[0] += x; v[1] += y; v[2] += z;
}

/* ------------------------------------------------------------------ */
/* SKINNED MONSTERS (*.iqm, tools/gen_anim_grunt.py, gen_anim_knight.py): one deforming skin on
 * a skeleton instead of rigid parts. Body, head and arms play the Blender
 * clips; the legs keep the gait that follows the terrain and the arms of a
 * corpse go where the physics takes them. Without the file they are drawn
 * from their parts like the others. */

enum { CL_IDLE, CL_WALK, CL_ATTACK, CL_PAIN, CL_DEATH, CL_CROUCH, CL_LEAP, CL_MAUL, CL_GLIDE, CL_PERCH, CL_COUNT };
static const char *CLIPNAMES[CL_COUNT] = {"idle", "walk", "attack", "pain", "death", "crouch", "leap", "maul", "glide", "perch"};
#define C(n) (1u << CL_##n)
/* left before right in each pair */
enum { JT_UARM = 0, JT_FORE = 2, JT_THIGH = 4, JT_SHIN = 6, JT_FOOT = 8, JT_PELVIS = 10, JT_CHEST, JT_HEAD, JT_JAW, JT_COUNT };
static const char *JTNAMES[JT_COUNT] = {"upperarm.L", "upperarm.R", "forearm.L", "forearm.R",
                                        "thigh.L", "thigh.R", "shin.L", "shin.R", "foot.L", "foot.R",
                                        "pelvis", "chest", "head", "jaw"};
#define ATTACK_HIT 18.0f        /* frame of the attack clip where the throw starts */

#define NRIGS NMTYPES
/* the clips each type must have; a dog's corpse falls by physics, so no death */
static const unsigned CLIPSET[NRIGS] = {
    C(IDLE) | C(WALK) | C(ATTACK) | C(PAIN) | C(DEATH), C(IDLE) | C(WALK) | C(ATTACK) | C(PAIN) | C(DEATH),
    C(IDLE) | C(WALK) | C(ATTACK) | C(PAIN) | C(CROUCH) | C(LEAP) | C(MAUL),
    C(IDLE) | C(ATTACK) | C(PAIN) | C(DEATH),                                       /* wraith */
    C(IDLE) | C(GLIDE) | C(PERCH) | C(ATTACK) | C(PAIN) | C(DEATH), C(IDLE) | C(GLIDE) | C(PERCH) | C(ATTACK) | C(PAIN) | C(DEATH)};
#define MON_DOG 2
/* the dog: legs FL FR BL BR, thigh shin foot each */
enum { DG_BODY, DG_CHEST, DG_PELVIS, DG_HEAD, DG_JAW, DG_TONGUE, DG_TONGUE2, DG_EARL, DG_EARR,
       DG_TAIL1, DG_TAIL2, DG_TAIL3, DG_GRIP, DG_LEG, DG_COUNT = DG_LEG + 12 };
static const char *DGNAMES[DG_COUNT] = {"body", "chest", "pelvis", "head", "jaw", "tongue", "tongue2", "ear.L", "ear.R",
    "tail1", "tail2", "tail3", "grip", "thigh.FL", "shin.FL", "foot.FL", "thigh.FR", "shin.FR", "foot.FR",
    "thigh.BL", "shin.BL", "foot.BL", "thigh.BR", "shin.BR", "foot.BR"};

typedef struct {
    Iqm *q;
    int ready, clip[CL_COUNT], jt[DG_COUNT];
    float *pos, *nrm, *uv;      /* skinned vertices and skin texture coordinates */
} Rig;

/* the skeleton of a monster type, 0 if it is drawn from its parts */
static Rig *monRig(int type) {
    static Rig rigs[NRIGS];
    if (type < 0 || type >= NRIGS) return 0;
    Rig *r = &rigs[type];
    if (r->ready) return r->q ? r : 0;
    r->ready = 1;
    char path[160];
    snprintf(path, sizeof(path), "assets/models/monsters/%s.iqm", MNAMES[type]);
    Iqm *q = iqmLoad(path);
    if (!q) return 0;
    int ok = 1;
    int dog = type == MON_DOG;
    for (int i = 0; i < CL_COUNT; i++)
        if (CLIPSET[type] >> i & 1) ok &= (r->clip[i] = iqmAnim(q, CLIPNAMES[i])) >= 0;
    for (int i = 0; i < (type > MON_DOG ? 0 : dog ? DG_COUNT : JT_COUNT); i++) ok &= (r->jt[i] = iqmJoint(q, dog ? DGNAMES[i] : JTNAMES[i])) >= 0;
    r->pos = malloc((size_t)q->nvert * 3 * sizeof(float));
    r->nrm = malloc((size_t)q->nvert * 3 * sizeof(float));
    r->uv = malloc((size_t)q->nvert * 2 * sizeof(float));
    if (!ok || !r->pos || !r->nrm || !r->uv) {
        fprintf(stderr, "model: %s unusable (animation or bone missing)\n", path);
        free(r->pos); free(r->nrm); free(r->uv);
        iqmFree(q);
        return 0;
    }
    for (int v = 0; v < q->nvert; v++) {        /* same projection as the glTexGen planes of the parts */
        const float *p = q->pos + v * 3;
        r->uv[v * 2] = 1.1f * p[0] + 0.8f * p[2];
        r->uv[v * 2 + 1] = 1.1f * p[1] + 0.5f * p[2];
    }
    r->q = q;
    return r;
}

#define LOOK_MAX 0.9f           /* how far the head turns towards the player */

/* the legs and head of the corpses, one slot per body */
static struct Corpse { const Mon *m; float t; Chain leg[4], head, tail; } corpses[MAXMON];

static struct Corpse *corpseSlot(const Mon *m, int take) {
    struct Corpse *free_ = 0;
    for (int i = 0; i < MAXMON; i++) {
        if (corpses[i].m == m) return &corpses[i];
        if (!free_ && !corpses[i].m) free_ = &corpses[i];
    }
    if (!take) return 0;
    if (!free_) free_ = &corpses[0];
    memset(free_, 0, sizeof(*free_));
    return free_;
}

/* model space to world, like the drawing in render.c */
static void rigWorld(const Mon *m, const float l[3], float out[3]) {
    bodyWorld(&m->b, l, out);
    out[1] += 0.02f + (m->type == 1 ? 0.26f : 0.2f) * sinf(fminf(1.57f, sqrtf(m->tx * m->tx + m->tz * m->tz))) - monFold(m);
}

/* world direction from a to b, in model space */
static void rigDir(const Mon *m, const float a[3], const float b[3], float out[3]) {
    LegFrame fr = {0, 0, 0, 0, m->faceA, m->tx, m->tz};
    float w[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    dirLocal(&fr, w, out);
}

/* the corpse of m, advanced to now: steps of dt to run, fresh = it has just died */
typedef struct { struct Corpse *c; int fresh, step; float dt, front[3]; } Fall;

static Fall corpseFall(const Mon *m) {
    Fall f = {.c = corpseSlot(m, 1)};
    float o[3], fwd[3] = {0, 0, 1}, zero[3] = {0, 0, 0};
    f.fresh = !f.c->m || levelTime < f.c->t;
    float dt = f.fresh ? 0 : fminf(levelTime - f.c->t, 0.1f);
    f.step = (int)ceilf(dt * 90);                               /* small steps: the constraints stay stiff */
    f.dt = f.step ? dt / (float)f.step : 0;
    f.c->m = m; f.c->t = levelTime;
    bodyWorld(&m->b, zero, o);
    bodyWorld(&m->b, fwd, f.front);
    for (int k = 0; k < 3; k++) f.front[k] -= o[k];             /* where the knees may fold */
    return f;
}

/* a limb of the corpse: the joints b and c (-1 = none) are weights hanging from a, resting on the ground.
 * tip: the free end at rest; side: +1 the middle joint folds forward, -1 backwards, 0 any way */
static void corpseLimb(const Fall *f, const Mon *m, const Iqm *q, IqmMat *skin, Chain *ch, int a, int b,
                       const float tip[3], float side) {
    const float *ha = q->joint[a].head, *hb = b >= 0 ? q->joint[b].head : tip;
    float at[3], w[3][3], p[3], rest[3], u[3], bend[3];
    iqmPoint(skin[a], ha, at);
    rigWorld(m, at, w[0]);
    if (f->fresh) {
        iqmPoint(skin[a], hb, p);
        rigWorld(m, p, w[1]);
        if (b >= 0) { iqmPoint(skin[b], tip, p); rigWorld(m, p, w[2]); }
        chainInit(ch, w[0], w[1], w[2], b >= 0 ? 2 : 1);
    }
    for (int k = 0; k < 3; k++) bend[k] = f->front[k] * side;
    for (int s = 0; s < f->step; s++) chainStep(ch, w[0], side != 0 ? bend : 0, groundH, f->dt);
    for (int k = 0; k < 3; k++) rest[k] = hb[k] - ha[k];
    rigDir(m, w[0], ch->p[0], u);
    iqmAim(skin[a], rest, u, ha, at);
    if (b < 0) return;
    for (int k = 0; k < 3; k++) rest[k] = tip[k] - hb[k];
    rigDir(m, ch->p[0], ch->p[1], u);
    iqmPoint(skin[a], hb, at);
    iqmAim(skin[b], rest, u, hb, at);
}

/* dead: knees, ankles and head are weights hanging from the body, resting on the ground */
static void rigCorpse(const Rig *r, const Mon *m, IqmMat *skin) {
    const Iqm *q = r->q;
    Fall f = corpseFall(m);
    for (int i = 0; i < 2; i++) {
        int th = r->jt[JT_THIGH + i], sh = r->jt[JT_SHIN + i], ft = r->jt[JT_FOOT + i];
        corpseLimb(&f, m, q, skin, &f.c->leg[i], th, sh, q->joint[ft].head, 1);
        memcpy(skin[ft], skin[sh], sizeof(IqmMat));
    }
    int hd = r->jt[JT_HEAD];
    const float *hh = q->joint[hd].head;
    float crown[3] = {hh[0], hh[1] + 0.3f, hh[2]};
    IqmMat neck;                                                /* the head hangs where the chest carries it */
    memcpy(neck, skin[r->jt[JT_CHEST]], sizeof(IqmMat));
    memcpy(skin[hd], neck, sizeof(IqmMat));
    corpseLimb(&f, m, q, skin, &f.c->head, hd, -1, crown, 0);
    memcpy(skin[r->jt[JT_JAW]], skin[hd], sizeof(IqmMat));
}

/* alive: the head turns towards the player */
static void rigLook(const Rig *r, const Mon *m, IqmMat *skin) {
    if (!m->seen) return;
    float a = atan2f(playerX - m->x, playerZ - m->z) - m->faceA;
    a = atan2f(sinf(a), cosf(a));
    a = fmaxf(-LOOK_MAX, fminf(LOOK_MAX, a));
    static const float Y[3] = {0, 1, 0};
    float at[3];
    iqmPoint(skin[r->jt[JT_HEAD]], r->q->joint[r->jt[JT_HEAD]].head, at);
    IqmMat turn, t;
    iqmRotation(turn, Y, a, at);
    for (int k = 0; k < 2; k++) {
        int j = r->jt[k ? JT_JAW : JT_HEAD];
        iqmMul(t, turn, skin[j]);
        memcpy(skin[j], t, sizeof(IqmMat));
    }
}

static void animInputs(Mon *m, float *swing, float *pose, float *painP);
static void animXform(int anim, Mon *m, float swing, float pose, float painP, float *ang, float *roll, float *ay);
static float twitch(float t);

/* rotation around the point at, like applyRot: pitch first, then roll, then yaw */
static void about(IqmMat out, const float at[3], float ang, float roll, float ay) {
    static const float X[3] = {1, 0, 0}, Y[3] = {0, 1, 0}, Z[3] = {0, 0, 1};
    IqmMat a, b, c;
    iqmRotation(a, Y, ay, at); iqmRotation(b, Z, roll, at); iqmRotation(c, X, ang, at);
    IqmMat ab;
    iqmMul(ab, a, b);
    iqmMul(out, ab, c);
}

/* joint j turns on top of what its parent does */
/* the whole clip at frame u (0..1 of its length) */
static void clipAt(const Rig *r, int c, float u, float *pose) {
    iqmSample(r->q, r->clip[c], u * (float)(r->q->anim[r->clip[c]].n - 1), 0, pose);
}

/* which Blender actions the dog is playing (tools/gen_anim_dog.py) */
static void dogClip(const Rig *r, const Mon *m, float *pose) {
    const Iqm *q = r->q;
    float other[IQM_MAXJOINTS * IQM_POSE];
    float t = levelTime - (m->alive ? 0 : DIE_TIME - m->die) + m->x * 1.7f + m->z;   /* dead it no longer moves */
    iqmSample(q, r->clip[CL_IDLE], t * 30, 1, pose);
    if (!m->alive) return;
    clipAt(r, CL_WALK, fmodf(m->walkT * 0.8f / 6.2831853f, 1.0f), other);
    iqmBlend(pose, other, q->njoint, m->moving);
    if (m->wind > 0 && m->windMax > 0) {
        float w = 1 - m->wind / m->windMax;
        iqmSample(q, r->clip[CL_ATTACK], w * ATTACK_HIT, 0, other);
        iqmBlend(pose, other, q->njoint, w * 4);
    } else if (m->strike > 0) {
        float e = 1 - m->strike / STRIKE_TIME;
        iqmSample(q, r->clip[CL_ATTACK], ATTACK_HIT + e * ((float)(q->anim[r->clip[CL_ATTACK]].n - 1) - ATTACK_HIT), 0, other);
        iqmBlend(pose, other, q->njoint, (1 - e) * 4);
    }
    if (m->pin > 0) {                                /* from the end of the pounce into the mauling, one loop per bite */
        clipAt(r, CL_LEAP, 1, pose);
        clipAt(r, CL_MAUL, sinceBite(m), other);
        iqmBlend(pose, other, q->njoint, (PIN_TIME - m->pin) / 0.25f);
    } else if (m->leapT > 0) {
        float k, u;
        leapPhase(m, &k, &u);
        clipAt(r, CL_CROUCH, 1, pose);
        clipAt(r, CL_LEAP, u, other);
        iqmBlend(pose, other, q->njoint, k);
    } else if (m->crouch > 0) {
        clipAt(r, CL_CROUCH, fminf(1, (CROUCH_TIME - m->crouch) / CROUCH_TIME), other);
        iqmBlend(pose, other, q->njoint, (CROUCH_TIME - m->crouch) / 0.1f);
    }
    if (m->pain > 0) {
        float p = fminf(1, m->pain / 0.18f);
        clipAt(r, CL_PAIN, 1 - p, other);
        iqmBlend(pose, other, q->njoint, p);
    }
}

/* the clip, plus what depends on the game: your punch snaps the head away, standing it looks at you */
static void dogSkin(const Rig *r, const Mon *m, IqmMat *skin) {
    float pose[IQM_MAXJOINTS * IQM_POSE];
    dogClip(r, m, pose);
    iqmSkin(r->q, pose, skin);
    if (!m->alive) return;
    float ang = 0, roll = 0, ay = 0;
    if (m->pin > 0) {
        float pp = 1 - shoveT / 0.4f, hit = shoveT > 0 && pp > 0.22f ? sinf((pp - 0.22f) / 0.6f * 3.14159f) * (pp < 0.82f) : 0;   /* the punch lands (player.c) */
        ang = -0.25f * hit;
        roll = -0.35f * hit;
    } else if (m->seen) {
        float a = atan2f(playerX - m->x, playerZ - m->z) - m->faceA;
        ay = fmaxf(-0.5f, fminf(0.5f, atan2f(sinf(a), cosf(a))));
    }
    static const int HEAD[] = {DG_HEAD, DG_JAW, DG_TONGUE, DG_TONGUE2, DG_EARL, DG_EARR, DG_GRIP};
    float at[3];
    iqmPoint(skin[r->jt[DG_HEAD]], r->q->joint[r->jt[DG_HEAD]].head, at);
    IqmMat turn, out;
    about(turn, at, ang, roll, ay);
    for (int i = 0; i < 7; i++) {
        iqmMul(out, turn, skin[r->jt[HEAD[i]]]);
        memcpy(skin[r->jt[HEAD[i]]], out, sizeof(IqmMat));
    }
}

/* model point v of the pinning dog's head, moved to where its bite holds (dogPt); 0 = no skeleton */
static int dogGrip(const Mon *m, float v[3]) {
    const Rig *r = monRig(MON_DOG);
    if (!r) return 0;
    IqmMat skin[IQM_MAXJOINTS];
    float out[3];
    dogSkin(r, m, skin);
    iqmPoint(skin[r->jt[DG_GRIP]], v, out);
    memcpy(v, out, sizeof(out));
    return 1;
}

static void dogPose(const Rig *r, Mon *m, const LegPose *legs, IqmMat *skin) {
    const Iqm *q = r->q;
    const int *jt = r->jt;
    dogSkin(r, m, skin);

    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1};
    int airborne = m->alive && (m->leapT > 0 || m->pin > 0);           /* off the ground: the legs are the clip's */
    for (int l = 0; l < nLegs[m->type] && !airborne; l++) {
        const LegGeo *g = &legGeo[m->type][l];
        const LegPose *p = &legs[l];
        const int *leg = &jt[DG_LEG + 3 * ((g->hz > 0 ? 0 : 2) + (g->hx > 0 ? 0 : 1))];
        float hip[3] = {g->hx, g->hy, g->hz}, knee[3] = {g->hx, g->ky, g->kz}, ankle[3] = {g->hx, g->ay, g->az};
        IqmMat a, b, c;
        iqmRotation(a, Z, p->roll, hip); iqmRotation(b, X, p->hip, hip);
        iqmMul(skin[leg[0]], a, b);
        iqmRotation(a, X, p->knee, knee);
        iqmMul(skin[leg[1]], skin[leg[0]], a);
        iqmRotation(a, Z, p->footRoll, ankle); iqmRotation(b, X, p->foot, ankle);
        iqmMul(c, a, b);
        iqmMul(skin[leg[2]], skin[leg[1]], c);
    }

    if (m->alive) {
        struct Corpse *old = corpseSlot(m, 0);
        if (old) old->m = 0;
    } else if (m->limp) {                                              /* legs, head and tail drop */
        Fall f = corpseFall(m);
        for (int l = 0; l < nLegs[m->type]; l++) {
            const LegGeo *g = &legGeo[m->type][l];
            const int *leg = &jt[DG_LEG + 3 * ((g->hz > 0 ? 0 : 2) + (g->hx > 0 ? 0 : 1))];
            corpseLimb(&f, m, q, skin, &f.c->leg[l], leg[0], leg[1], q->joint[leg[2]].head, (float)g->bend);
            memcpy(skin[leg[2]], skin[leg[1]], sizeof(IqmMat));
        }
        const float *hh = q->joint[jt[DG_HEAD]].head;
        float nose[3] = {hh[0], hh[1] - 0.1f, hh[2] + 0.45f};
        memcpy(skin[jt[DG_HEAD]], skin[jt[DG_CHEST]], sizeof(IqmMat));
        corpseLimb(&f, m, q, skin, &f.c->head, jt[DG_HEAD], -1, nose, 0);
        static const int HANGS[] = {DG_JAW, DG_EARL, DG_EARR, DG_TONGUE, DG_TONGUE2};
        for (int i = 0; i < 5; i++) memcpy(skin[jt[HANGS[i]]], skin[jt[DG_HEAD]], sizeof(IqmMat));
        const float *h3 = q->joint[jt[DG_TAIL3]].head;
        float end[3] = {h3[0], h3[1] - 0.3f, h3[2] - 0.1f};
        corpseLimb(&f, m, q, skin, &f.c->tail, jt[DG_TAIL1], jt[DG_TAIL2], end, 0);
        memcpy(skin[jt[DG_TAIL3]], skin[jt[DG_TAIL2]], sizeof(IqmMat));
    }
}

/* skin matrices of this instant */
/* wraith, crow and bat: nothing but their Blender actions (tools/gen_anim_flyers.py) */
static void flyPose(const Rig *r, const Mon *m, IqmMat *skin) {
    const Iqm *q = r->q;
    float pose[IQM_MAXJOINTS * IQM_POSE], other[IQM_MAXJOINTS * IQM_POSE];
    float dead = m->alive ? 0 : DIE_TIME - m->die, t = levelTime - dead, ph = m->x * 1.7f + m->z;
    if (m->type == 3) iqmSample(q, r->clip[CL_IDLE], (t + m->x) * 30, 1, pose);
    else {
        float beat = monStats[m->type].flutter > 0 ? 31.0f : 19.0f, u = (t * beat + ph) / (4 * 6.2831853f);
        clipAt(r, CL_IDLE, u - floorf(u), pose);                       /* four beats a loop */
        if (m->alive && monStats[m->type].flutter <= 0) {              /* glides now and then; a bat never */
            iqmSample(q, r->clip[CL_GLIDE], (t + ph) * 30, 1, other);
            iqmBlend(pose, other, q->njoint, (sinf(t * 0.45f + ph) - 0.3f) * 6);
        }
        if (m->alive && m->roost > 0 && m->y - groundH(m->x, m->z) < 0.15f)   /* on the ground */
            iqmSample(q, r->clip[CL_PERCH], (t + ph) * 30, 1, pose);
    }
    if (!m->alive) {
        iqmSample(q, r->clip[CL_DEATH], dead * 30, 0, other);
        iqmBlend(pose, other, q->njoint, dead / 0.2f);
    } else {
        if (m->wind > 0 && m->windMax > 0) {
            float w = 1 - m->wind / m->windMax;
            iqmSample(q, r->clip[CL_ATTACK], w * ATTACK_HIT, 0, other);
            iqmBlend(pose, other, q->njoint, w * 4);
        } else if (m->strike > 0) {
            float e = 1 - m->strike / STRIKE_TIME;
            iqmSample(q, r->clip[CL_ATTACK], ATTACK_HIT + e * ((float)(q->anim[r->clip[CL_ATTACK]].n - 1) - ATTACK_HIT), 0, other);
            iqmBlend(pose, other, q->njoint, (1 - e) * 4);
        }
        if (m->pain > 0) {
            float p = fminf(1, m->pain / 0.18f);
            clipAt(r, CL_PAIN, 1 - p, other);
            iqmBlend(pose, other, q->njoint, p);
        }
    }
    iqmSkin(q, pose, skin);
}

static void rigPose(const Rig *r, Mon *m, const LegPose *legs, float painP, IqmMat *skin) {
    const Iqm *q = r->q;
    if (m->type == MON_DOG) { dogPose(r, m, legs, skin); return; }
    if (m->type > MON_DOG) { flyPose(r, m, skin); return; }
    float pose[IQM_MAXJOINTS * IQM_POSE], other[IQM_MAXJOINTS * IQM_POSE];
    float dead = m->alive ? 0 : DIE_TIME - m->die;                      /* seconds since death */
    iqmSample(q, r->clip[CL_IDLE], (levelTime - dead + m->x * 1.7f + m->z) * 30, 1, pose);
    if (m->alive) {
        if (m->rise <= 0) {
            int c = r->clip[CL_WALK];
            iqmSample(q, c, m->walkT * 0.8f / 6.2831853f * (float)(q->anim[c].n - 1), 1, other);
            iqmBlend(pose, other, q->njoint, m->moving);
        }
        if (m->wind > 0 && m->windMax > 0) {
            float w = 1 - m->wind / m->windMax;
            iqmSample(q, r->clip[CL_ATTACK], w * ATTACK_HIT, 0, other);
            iqmBlend(pose, other, q->njoint, w * 4);
        } else if (m->strike > 0) {
            int c = r->clip[CL_ATTACK];
            float e = 1 - m->strike / STRIKE_TIME;
            iqmSample(q, c, ATTACK_HIT + e * ((float)(q->anim[c].n - 1) - ATTACK_HIT), 0, other);
            iqmBlend(pose, other, q->njoint, (1 - e) * 4);
        }
        if (painP > 0) {
            int c = r->clip[CL_PAIN];
            iqmSample(q, c, (1 - painP) * (float)(q->anim[c].n - 1), 0, other);
            iqmBlend(pose, other, q->njoint, painP);
        }
    } else {
        iqmSample(q, r->clip[CL_DEATH], dead * 30, 0, other);
        iqmBlend(pose, other, q->njoint, dead / 0.2f);
    }
    iqmSkin(q, pose, skin);

    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1};
    for (int l = 0; l < nLegs[m->type]; l++) {
        const LegGeo *g = &legGeo[m->type][l];
        const LegPose *p = &legs[l];
        int side = g->hx * q->joint[r->jt[JT_THIGH]].head[0] > 0 ? 0 : 1;
        float hip[3] = {g->hx, g->hy, g->hz}, knee[3] = {g->hx, g->ky, g->kz}, ankle[3] = {g->hx, g->ay, g->az};
        IqmMat a, b, c;
        iqmRotation(a, Z, p->roll, hip); iqmRotation(b, X, p->hip, hip);
        iqmMul(skin[r->jt[JT_THIGH + side]], a, b);
        iqmRotation(a, X, p->knee, knee);
        iqmMul(skin[r->jt[JT_SHIN + side]], skin[r->jt[JT_THIGH + side]], a);
        iqmRotation(a, Z, p->footRoll, ankle); iqmRotation(b, X, p->foot, ankle);
        iqmMul(c, a, b);
        iqmMul(skin[r->jt[JT_FOOT + side]], skin[r->jt[JT_SHIN + side]], c);
        /* the hips turn with the pelvis: the whole leg follows them */
        float at[3], moved[3];
        for (int k = 0; k < 3; k++) at[k] = hip[k];
        iqmPoint(skin[r->jt[JT_PELVIS]], at, moved);
        for (int j = JT_THIGH; j <= JT_FOOT; j += 2)
            for (int k = 0; k < 3; k++) skin[r->jt[j + side]][k * 4 + 3] += moved[k] - at[k];
    }
    if (m->alive) {
        struct Corpse *old = corpseSlot(m, 0);
        if (old) old->m = 0;
        if (m->rise <= 0) rigLook(r, m, skin);
    } else if (m->limp) rigCorpse(r, m, skin);

    if (m->alive || !m->limp || m->arm <= 0) return;
    for (int i = 0; i < 2; i++) {               /* 0 = left, on +x like m->elb[0] */
        int up = r->jt[JT_UARM + i], fo = r->jt[JT_FORE + i];
        const float *hu = q->joint[up].head, *hf = q->joint[fo].head;
        float l[3] = {i ? -m->shx : m->shx, m->shy, 0}, sh[3], w[3], u[3], f[3], at[3], rest[3], elbow[3];
        LegFrame fr = {0, 0, 0, 0, m->faceA, m->tx, m->tz};
        bodyWorld(&m->b, l, sh);
        sh[1] += 0.08f * m->h * fminf(1, sqrtf(m->tx * m->tx + m->tz * m->tz));
        for (int k = 0; k < 3; k++) w[k] = (m->elb[i][k] - sh[k]) / m->arm;
        dirLocal(&fr, w, u);
        for (int k = 0; k < 3; k++) w[k] = (m->hand[i][k] - m->elb[i][k]) / m->fore;
        dirLocal(&fr, w, f);
        for (int k = 0; k < 3; k++) rest[k] = hf[k] - hu[k];
        iqmPoint(skin[up], hu, at);                                     /* the shoulder stays on the chest */
        iqmAim(skin[up], rest, u, hu, at);
        iqmPoint(skin[up], hf, elbow);
        IqmMat was;
        memcpy(was, skin[fo], sizeof(IqmMat));
        iqmAim(skin[fo], rest, f, hf, elbow);
        iqmFollow(q, skin, fo, was);            /* hand and fingers */
    }
}

/* one vertex of the mesh in the pose of this instant widens the vertical extent */
static void spanPoint(const Mon *m, float v[3], float drop, float zoff, float rise, float *lo, float *hi) {
    float la = sqrtf(m->tx * m->tx + m->tz * m->tz), cf = cosf(m->faceA), sf = sinf(m->faceA);
    v[1] -= drop; v[2] += zoff;
    if (rise != 0) rotAxis(v, 1, 0, 0, rise);   /* comes out bent forward */
    float x = v[0] * cf + v[2] * sf, z = -v[0] * sf + v[2] * cf;    /* faceA around Y */
    v[0] = x; v[2] = z;
    if (la > 1e-3f) rotAxis(v, m->tz / la, 0, -m->tx / la, la);
    *lo = fminf(*lo, v[1]); *hi = fmaxf(*hi, v[1]);
}

/* Vertical extent for aiming, above and below m->y: the mesh in the pose
 * of this instant, with the same transforms as the drawing (render.c and
 * drawMonModel / drawWraith): wraith hovering and sleeves reaching
 * out; emerging monster bent forward; legs dropping with the
 * step; torso, head, arms, wings and attack lunge; lean of
 * the whole body; jointed legs in the gait (hip, knee, ankle as in
 * legs.c); rippling cloak (transparent hem excluded). A few vertices
 * per part are enough.
 * If you change the drawing, change it here too. */
void monSpan(Mon *m, float *lo, float *hi) {
    *lo = 0; *hi = m->h;
    if (m->type < 0 || m->type >= NMTYPES) return;
    Model *md = modelGet(m->type);
    Piece *pcs = pieceTab[m->type];
    int wraith = m->type == 3;
    float swing, pose, painP;
    animInputs(m, &swing, &pose, &painP);
    float base, drop = 0, zoff = 0, rise = 0;
    LegPose legs[4] = {{0}};
    if (wraith) base = groundH(m->x, m->z) - m->y + 0.35f + 0.18f * sinf(levelTime * 1.7f + m->z);
    else {
        base = 0.02f - m->rise * (m->type == 2 ? 1.4f : 2.4f);
        rise = m->rise * 25.0f / 57.29578f;
        drop = monLegs(m, legs);
        if (m->type != 0) zoff = pose > 0 ? pose * 0.6f : pose * 0.12f;      /* lunge */
    }
    float atkP = pose > 0 ? pose / 0.6f : 0, windP = pose < 0 ? -pose : 0, tw = levelTime + m->x;
    float l = 1e9f, h = -1e9f;
    const Rig *r = monRig(m->type);
    const Iqm *q = r ? r->q : 0;
    if (q) {
        IqmMat skin[IQM_MAXJOINTS];
        rigPose(r, m, legs, painP, skin);
        for (int k = 0; k < q->nvert; k += 1 + q->nvert / 1000) {
            float v[3];
            const float *at = q->pos + k * 3;
            if (wraith && at[1] < 0.6f && at[0] * at[0] + at[2] * at[2] > 0.63f) continue;   /* transparent hem */
            iqmVertex(q, skin, k, v, 0);
            spanPoint(m, v, drop, zoff, rise, &l, &h);
        }
    }
    for (int i = 0; !q && i < nPieces[m->type]; i++) {
        Piece *pc = &pcs[i];
        MPart *p = partFind(md, pc->part);
        if (!p || !p->ntri) continue;
        float ang = 0, roll = 0, ay = 0, ty = 0, tz = 0;
        if (wraith) {
            if (pc->anim == AN_REACH) {                 /* winds up raising, then lunges */
                float sd = pc->px > 0 ? 1.0f : -1.0f;
                ty = 0.3f * windP + 0.08f * sinf(tw * 1.9f + sd * 2); tz = 0.6f * atkP - 0.3f * windP;
                ang = -0.5f * windP + 0.06f * sinf(tw * 2.5f + sd);
            }
        } else if (pc->leg < 0) animXform(pc->anim, m, swing, pose, painP, &ang, &roll, &ay);
        /* pieces to pose: the part and its half below knee or elbow.
         * Leg: thigh at the hip; shin also at the knee; foot also at the
         * ankle. Arm: forearm extended, with the same rotation. */
        const LegGeo *lg = pc->leg >= 0 ? &legGeo[m->type][pc->leg] : 0;
        const LegPose *lp = pc->leg >= 0 ? &legs[pc->leg] : 0;
        MPart *seg[2] = {p, pc->shin.ntri ? &pc->shin : 0};
        for (int sgi = 0; sgi < 2; sgi++) {
            MPart *q = seg[sgi];
            if (!q) continue;
            int lvl = !lg ? 0 : pc->foot ? 3 : sgi ? 2 : 1;   /* leg joints to apply */
            int step = 3 * (1 + q->ntri / 2000);          /* at most ~2000 vertices per piece */
            for (int k = 0; k < q->ntri * 3; k += step) {
                float v[3] = {q->data[k * 6], q->data[k * 6 + 1], q->data[k * 6 + 2]};
                if (wraith && pc->anim == AN_CLOAK && cloakVertex(q->data + k * 6, tw, 1, v) > 0.99f) continue;   /* the transparent hem cannot be hit */
                if (lvl) {
                    if (lvl >= 3) joint3(v, lg->hx, lg->ay, lg->az, lp->foot, lp->footRoll);
                    if (lvl >= 2) joint3(v, lg->hx, lg->ky, lg->kz, lp->knee, 0);
                    joint3(v, lg->hx, lg->hy, lg->hz, lp->hip, lp->roll);
                } else {
                    v[0] -= pc->px; v[1] -= pc->py; v[2] -= pc->pz;
                    if (ang != 0) rotAxis(v, 1, 0, 0, ang);
                    if (roll != 0) rotAxis(v, 0, 0, 1, roll);
                    if (ay != 0) rotAxis(v, 0, 1, 0, ay);
                    v[0] += pc->px; v[1] += pc->py; v[2] += pc->pz;
                }
                v[1] += ty; v[2] += tz;
                spanPoint(m, v, drop, zoff, rise, &l, &h);
            }
        }
    }
    if (h < l) return;
    *lo = l + base; *hi = h + base;
}

/* dead: the knees give way, then lying the legs stretch out */
float monFold(const Mon *m) {
    if (m->alive || m->type > 2) return 0;
    float k = fminf(1, (DIE_TIME - m->die) / 0.35f), a = sqrtf(m->tx * m->tx + m->tz * m->tz);
    return k * k * (3 - 2 * k) * fmaxf(0, cosf(a)) * (m->type == 1 ? 0.5f : m->type == 0 ? 0.4f : 0.25f);
}

/* color of a part; the eyes glow unlit until pieceEnd */
static void pieceColor(const Piece *pc, float pulse, float painP, int sh) {
    float r = pc->r, g = pc->g, b = pc->b;
    if (pc->glow) { r *= pulse; g *= pulse; b *= pulse;
                    gfxDisable(GL_LIGHTING); gfxDisable(GL_TEXTURE_2D);
                    if (sh) worldShaderUnlit(1); }
    if (painP > 0) {                                /* white flash */
        float k = painP * 0.75f;
        r += (1 - r) * k; g += (1 - g) * k; b += (1 - b) * k;
    }
    gfxColor3f(r, g, b);
}

static void pieceEnd(const Piece *pc, int custom, int sh) {
    if (!pc->glow) return;
    gfxEnable(GL_LIGHTING);
    if (!custom) gfxEnable(GL_TEXTURE_2D);
    if (sh) worldShaderUnlit(0);
}

/* the skinned vertices, mesh by mesh: colors come from the part of the same name */
static void rigDraw(const Rig *r, int type, int pass, float pulse, float painP, int custom, int sh) {
    const Iqm *q = r->q;
    gfxArrays(r->pos, r->nrm, r->uv, q->nvert);
    for (int k = 0; k < q->nmesh; k++) {
        const IqmMesh *me = &q->mesh[k];
        const Piece *pc = 0;
        for (int i = 0; i < nPieces[type]; i++)
            if (!strcmp(pieceTab[type][i].part, me->name)) { pc = &pieceTab[type][i]; break; }
        if (!pc) continue;                          /* as for the parts: not listed, not drawn */
        if (pass == 0) pieceColor(pc, pulse, painP, sh);
        gfxDrawElements((const unsigned *)(q->tri + me->first_tri * 3), me->ntri * 3);
        if (pass == 0) pieceEnd(pc, custom, sh);
    }
    gfxArraysEnd();
}

/* a soft light of the aura, facing the camera: bright in the middle, gone at the rim.
 * right, up: the screen axes in the monster's space */
static void mist(const float c[3], const float right[3], const float up[3], float w, float h, float a) {
    gfxBegin(GL_TRIANGLE_FAN);
    gfxColor4f(0.40f, 0.95f, 0.75f, a);
    gfxVertex3fv(c);
    gfxColor4f(0.20f, 0.70f, 0.75f, 0);
    for (int i = 0; i <= 10; i++) {
        float t = i * 6.2831853f / 10, x = cosf(t) * w, y = sinf(t) * h;
        gfxVertex3f(c[0] + right[0] * x + up[0] * y, c[1] + right[1] * x + up[1] * y, c[2] + right[2] * x + up[2] * y);
    }
    gfxEnd();
}

/* Whatever possesses a monster shows round it: tongues of pale vapor that leave the skin,
 * swirl and climb, over a faint glow. No outline. */
static void aura(const Rig *r, const Mon *m, float k) {
    const Iqm *q = r->q;
    float mv[16], size = fminf(1.5f, 0.3f + 0.42f * m->h), mid[3] = {0, 0, 0};
    gfxGetFloatv(GL_MODELVIEW_MATRIX, mv);
    float right[3] = {mv[0], mv[4], mv[8]}, up[3] = {mv[1], mv[5], mv[9]};
    int fog = gfxIsEnabled(GL_FOG);
    gfxDisable(GL_LIGHTING);
    gfxDisable(GL_FOG);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);
    gfxDepthMask(GL_FALSE);
    for (int i = 0; i < 80; i++) {
        int v = (i * q->nvert / 80 + i * 131) % q->nvert;      /* spread over the skin, always the same */
        float ph = fmodf(levelTime * (0.45f + 0.03f * (i % 7)) + i * 0.618f, 1.0f);
        float out = size * (0.03f + 0.14f * ph), swirl = levelTime * 1.5f + i * 2.4f, c[3];
        for (int j = 0; j < 3; j++) { c[j] = r->pos[v * 3 + j] + r->nrm[v * 3 + j] * out * 0.6f; mid[j] += r->pos[v * 3 + j] / 80; }
        c[0] += cosf(swirl) * out * 0.6f; c[1] += ph * 0.3f * size; c[2] += sinf(swirl) * out * 0.6f;
        float w = size * (0.05f + 0.09f * ph);
        mist(c, right, up, w, w * 1.6f, sinf(3.14159f * ph) * 0.16f * k);
    }
    mist(mid, right, up, size * 0.85f, size * 1.15f, 0.17f * k);
    gfxDepthMask(GL_TRUE);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxDisable(GL_BLEND);
    gfxEnable(GL_LIGHTING);
    if (fog) gfxEnable(GL_FOG);
}

/* Draws the animated 3D monster. The modelview must already translate/rotate
 * the model to the monster position (see drawMons in render.c).
 * Pass 0: lit body. Pass 1: additive spectral halo. */
void drawMonModel(Mon *m) {
    Model *md = modelGet(m->type);
    if (!md) return;
    int np = nPieces[m->type];
    Piece *pieces = pieceTab[m->type];
    float hp[3] = {0, 0, 0};                        /* head pivot, for the jaw */
    for (int i = 0; i < np; i++)
        if (pieces[i].anim == AN_HEAD) { hp[0] = pieces[i].px; hp[1] = pieces[i].py; hp[2] = pieces[i].pz; break; }

    /* animation states: shuffling step, off balance */
    LegPose legs[4] = {{0}};
    int nl = nLegs[m->type];
    if (nl) { float drop = monLegs(m, legs); if (drop != 0) gfxTranslatef(0, -drop, 0); }
    float swing, pose, painP;
    animInputs(m, &swing, &pose, &painP);

    /* the halo leaves with the first second of death; the eyes go out */
    float fade = m->alive ? 1.0f : fminf(1, fmaxf(0, m->die - (DIE_TIME - 1.0f)));
    float pulse = m->alive ? 0.75f + 0.25f * sinf(levelTime * 5.0f + m->x) : 0.12f;

    /* lunge: winds up leaning back, strikes moving forward */
    if (m->type != 0) gfxTranslatef(0, 0, pose > 0 ? pose * 0.6f : pose * 0.12f);

    /* rotten skin: texture in object coordinates, follows the animated parts;
     * or the detail texture chosen in the .parts (crow feathers) */
    int custom = texName[m->type][0] != 0;
    static const GLfloat planeS[4] = {1.1f, 0, 0.8f, 0}, planeT[4] = {0, 1.1f, 0.5f, 0};
    const Rig *r = monRig(m->type);
    const Iqm *skinned = r ? r->q : 0;
    if (skinned) {
        IqmMat skin[IQM_MAXJOINTS];
        rigPose(r, m, legs, painP, skin);
        for (int v = 0; v < skinned->nvert; v++) iqmVertex(skinned, skin, v, r->pos + v * 3, r->nrm + v * 3);
    }
    if (!custom) {
        gfxEnable(GL_TEXTURE_2D);
        gfxBindTexture(GL_TEXTURE_2D, texGet("flesh"));
        gfxTexGenPlanes(planeS, planeT);
        gfxEnable(GL_TEXTURE_GEN_S);
        gfxEnable(GL_TEXTURE_GEN_T);
    } else gfxDisable(GL_TEXTURE_2D);
    GLuint ctex = custom && strcmp(texName[m->type], "none") ? texGet(texName[m->type]) : 0;
    int sh = worldShaderBegin(1);                   /* per-pixel light, if the shader is available */
    if (sh && custom) worldShaderDetail(ctex, texRep[m->type]);
    if (skinned) {                                  /* texture coordinates fixed on the skin, or it would swim */
        gfxDisable(GL_TEXTURE_GEN_S);
        gfxDisable(GL_TEXTURE_GEN_T);
        if (sh) worldShaderTexcoords();
    }

    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1 && noHalo[m->type]) break;
        if (pass == 1) {
            if (sh && custom) worldShaderDetail(0, 0);
            gfxDisable(GL_TEXTURE_2D);
            /* halo: inflated model, additive, no depth writes */
            gfxDisable(GL_LIGHTING);
            gfxEnable(GL_BLEND);
            gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);
            gfxDepthMask(GL_FALSE);
            /* on top of you the inflated shell would wrap the camera and veil everything */
            float a = ((0.10f + 0.06f * sinf(levelTime * 3.1f + m->z * 2)) * fade
                    + 0.25f * painP) * (m->pin > 0 || m == pullMon ? 0 : 1);
            gfxColor4f(0.35f, 0.95f, 0.80f, a);
            if (sh) worldShaderUnlit(2);
            gfxPushMatrix();
            gfxScalef(1.06f, 1.03f, 1.06f);
        }
        if (skinned) rigDraw(r, m->type, pass, pulse, painP, custom, sh);
        for (int i = 0; !skinned && i < np; i++) {
            Piece *pc = &pieces[i];
            MPart *part = partFind(md, pc->part);
            if (!part || part->ntri + pc->shin.ntri == 0) continue;

            if (pass == 0) pieceColor(pc, pulse, painP, sh);

            float ang, roll, ay;
            gfxPushMatrix();
            if (pc->anim == AN_JAW) {               /* the jaw follows the head */
                animXform(AN_HEAD, m, swing, pose, painP, &ang, &roll, &ay);
                applyRot(hp[0], hp[1], hp[2], ang, roll, ay);
            }
            if (m->limp && m->arm > 0 && (pc->anim == AN_ARML || pc->anim == AN_ARMR)) {
                armLimp(m, pc, part);
                gfxPopMatrix();
                continue;
            }
            if (pc->leg >= 0) {                     /* jointed leg: thigh, shin, foot */
                const LegGeo *lg = &legGeo[m->type][pc->leg];
                const LegPose *lp = &legs[pc->leg];
                legHip(lg, lp, 1);
                if (!pc->foot) partDraw(part);
                legKnee(lg, lp, 1);
                if (pc->foot) legAnkle(lg, lp, 1); else part = &pc->shin;
            } else if (pc->anim != AN_STATIC) {
                animXform(pc->anim, m, swing, pose, painP, &ang, &roll, &ay);
                applyRot(pc->px, pc->py, pc->pz, ang, roll, ay);
            }
            if (pc->shin.ntri && pc->leg < 0) partDraw(&pc->shin);      /* arm of a living one: extended, whole */
            partDraw(part);
            gfxPopMatrix();
            if (pass == 0) pieceEnd(pc, custom, sh);
        }
        if (pass == 1) {
            gfxPopMatrix();
            gfxDepthMask(GL_TRUE);
            gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            gfxDisable(GL_BLEND);
            gfxEnable(GL_LIGHTING);
        }
    }
    if (sh && custom) worldShaderDetail(0, 0);
    if (sh) worldShaderEnd();
    if (skinned && !(m->pin > 0 || m == pullMon)) {         /* not on top of you: it would veil the view */
        gfxDisable(GL_TEXTURE_2D);
        aura(r, m, fade * (0.85f + 0.15f * sinf(levelTime * 1.6f + m->x) + 0.6f * painP));
    }
    gfxDisable(GL_TEXTURE_GEN_S);
    gfxDisable(GL_TEXTURE_GEN_T);
    gfxDisable(GL_TEXTURE_2D);
}

/* ------------------------------------------------------------------ */
/* WRAITH (type 3): tattered cloak, skull in the hood, claws           */

/* 6s cycle: visible, then almost incorporeal (bullets pass through) */
float wraithVis(Mon *m) {
    float c = fmodf(m->phase, 6.0f);
    if (c < 4.5f) return 1.0f;
    if (c < 4.8f) return 1.0f - (c - 4.5f) / 0.3f * 0.88f;
    if (c < 5.7f) return 0.12f;
    return 0.12f + (c - 5.7f) / 0.3f * 0.88f;
}

/* Cloak: every vertex ripples and the hem frays; opacity drops
 * towards the hem. v (0 top, 1 hem) is derived from the cone radius. */
static void drawCloak(MPart *p, float t, float r, float g, float b, float al, float sc) {
    gfxBegin(GL_TRIANGLES);
    const float *d = p->data;
    for (int k = 0; k < p->ntri * 3; k++, d += 6) {
        float o[3], v = cloakVertex(d, t, sc, o);
        gfxColor4f(r, g, b, al * (1 - v * 0.5f) * (v > 0.99f ? 0 : 1));
        gfxNormal3f(d[3], d[4], d[5]);
        gfxVertex3f(o[0], o[1], o[2]);
    }
    gfxEnd();
}

/* a mesh of the skinned wraith, in the color set here; hem: the cloak fades towards its rest radius 0.8 */
static void wraithMesh(const Rig *r, const IqmMesh *me, const float c[4], float sc, int hem) {
    const Iqm *q = r->q;
    gfxBegin(GL_TRIANGLES);
    for (int k = me->first_tri * 3; k < (me->first_tri + me->ntri) * 3; k++) {
        int i = q->tri[k];
        const float *p = r->pos + i * 3, *o = q->pos + i * 3;
        float v = hem ? fminf(1, fmaxf(0, (sqrtf(o[0] * o[0] + o[2] * o[2]) - 0.18f) / 0.62f)) : 0;
        float s = 1;
        if (hem) {      /* dark in the folds: the same waves as cloak_at in tools/gen_wraith_model.py */
            float an = atan2f(o[2], o[0]), h = (1.8f - o[1]) / 1.72f;
            s = 1 + 0.55f * sinf(9 * an + 1.3f * sinf(2 * an) + 1.5f * h) * fminf(1, fmaxf(0, h * 2));
        }
        gfxColor4f(c[0] * s, c[1] * s, c[2] * s, c[3] * (1 - v * 0.5f) * (v > 0.99f ? 0 : 1));
        gfxNormal3fv(r->nrm + i * 3);
        gfxVertex3f(p[0] * sc, p[1], p[2] * sc);
    }
    gfxEnd();
}

void drawWraith(Mon *m) {
    Model *md = modelGet(3);
    if (!md) return;
    float t = levelTime + m->x, vis = wraithVis(m);
    float fade = m->alive ? 1.0f : fmaxf(0, m->die / 1.5f);
    float a = vis * fade;
    float pose = attackPose(m);
    float atkP = pose > 0 ? pose / 0.6f : 0, windP = pose < 0 ? -pose : 0;
    float painP = (m->pain > 0) ? fminf(1.0f, m->pain / 0.18f) : 0;
    float e = (0.7f + 0.3f * sinf(t * 7)) * fade;
    gfxDisable(GL_LIGHTING);
    gfxDisable(GL_TEXTURE_2D);
    gfxEnable(GL_BLEND);
    gfxShadeModel(GL_SMOOTH);
    /* with the shader the dark parts catch moon and lanterns; without it, they stay
     * unlit and darker (the file colors are meant for lighting) */
    int sh = worldShaderBegin(2);
    float dk = sh ? 1.0f : 0.4f;
    const Rig *rig = monRig(3);
    if (rig) {
        IqmMat skin[IQM_MAXJOINTS];
        flyPose(rig, m, skin);
        for (int v = 0; v < rig->q->nvert; v++) iqmVertex(rig->q, skin, v, rig->pos + v * 3, rig->nrm + v * 3);
    }

    for (int pass = 0; pass < 2; pass++) {
        /* pass 0: body; pass 1: additive halo of the inflated cloak */
        if (pass) { gfxBlendFunc(GL_SRC_ALPHA, GL_ONE); gfxDepthMask(GL_FALSE); }
        else gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        for (int i = 0; i < nPieces[3]; i++) {
            const Piece *pc = &pieceTab[3][i];
            MPart *part = partFind(md, pc->part);
            if (!part || !part->ntri) continue;
            if (pass && pc->anim != AN_CLOAK) continue;
            float r = pc->r, g = pc->g, b = pc->b;
            if (!pc->glow && pc->r + pc->g + pc->b < 0.6f) { r *= dk; g *= dk; b *= dk; }
            r += painP * 0.6f; g += painP * 0.6f; b += painP * 0.6f;
            if (rig) {
                const IqmMesh *me = 0;
                for (int k = 0; k < rig->q->nmesh; k++)
                    if (!strcmp(pc->part, rig->q->mesh[k].name)) me = &rig->q->mesh[k];
                if (!me) continue;
                int cloak = pc->anim == AN_CLOAK;
                float c[4] = {r, g, b, (cloak ? 0.88f : pc->anim == AN_REACH ? 0.8f : 1.0f) * a}, sc = 1;
                if (pc->glow) { worldShaderUnlit(2); gfxBlendFunc(GL_SRC_ALPHA, GL_ONE); memcpy(c, (float[4]){pc->r, pc->g, pc->b, e}, sizeof(c)); }
                else if (pass) { worldShaderUnlit(2); sc = 1.12f; memcpy(c, (float[4]){0.3f, 1.0f, 0.8f, (0.10f + 0.25f * painP) * a}, sizeof(c)); }
                else worldShaderUnlit(0);
                wraithMesh(rig, me, c, sc, cloak);
                if (pc->glow) gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                continue;
            }
            if (pc->anim == AN_CLOAK) {
                if (pass) { worldShaderUnlit(2); drawCloak(part, t, 0.3f, 1.0f, 0.8f, (0.10f + 0.25f * painP) * a, 1.12f); }
                else { worldShaderUnlit(0); drawCloak(part, t, r, g, b, 0.88f * a, 1.0f); }
                continue;
            }
            gfxPushMatrix();
            if (pc->glow) {
                worldShaderUnlit(2);
                gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);
                gfxColor4f(pc->r, pc->g, pc->b, e);
            } else {
                worldShaderUnlit(0);
                gfxColor4f(r, g, b, (pc->anim == AN_REACH ? 0.8f : 1.0f) * a);
            }
            if (pc->anim == AN_REACH) {                 /* winds up raising, then lunges */
                float sd = pc->px > 0 ? 1.0f : -1.0f;
                gfxTranslatef(0, 0.3f * windP + 0.08f * sinf(t * 1.9f + sd * 2), 0.6f * atkP - 0.3f * windP);
                applyRot(pc->px, pc->py, pc->pz, -0.5f * windP + 0.06f * sinf(t * 2.5f + sd), 0, 0);
            }
            partDraw(part);
            gfxPopMatrix();
            if (pc->glow) gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        if (pass) gfxDepthMask(GL_TRUE);
    }
    if (sh) worldShaderEnd();
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxDisable(GL_BLEND);
    gfxEnable(GL_LIGHTING);
}

/* Arm sprouting from the ground: the ghoul's armL parts, flipped with the
 * hand up. The shoulder stays underground; out 0..1 how far it has come out (up to
 * 0.7 of the length), lean tilts the hand towards yaw (forward = sin, cos). */
void drawGraspArm(float x, float y, float z, float yaw, float lean, float out) {
    static float len = -1;                         /* grasp_hand.obj: shoulder at the origin, hand down by len */
    if (len < 0) {
        int nv = 0;
        float *t = objTris9("monsters/grasp_hand", &nv);
        len = 0;
        for (int k = 0; k < nv; k++) len = fmaxf(len, -t[k * 9 + 1]);
        free(t);
    }
    if (len <= 0 || out <= 0) return;
    gfxPushMatrix();
    gfxTranslatef(x, y - len + out * 0.62f * len, z);   /* elbow underground: forearm and hand come out */
    gfxRotatef(yaw * 57.29578f, 0, 1, 0);
    gfxRotatef(lean * 57.29578f, 1, 0, 0);
    gfxRotatef(180, 1, 0, 0);
    gfxEnable(GL_TEXTURE_2D);
    gfxBindTexture(GL_TEXTURE_2D, texGet("flesh"));
    static const GLfloat planeS[4] = {1.1f, 0, 0.8f, 0}, planeT[4] = {0, 1.1f, 0.5f, 0};
    gfxTexGenPlanes(planeS, planeT);
    gfxEnable(GL_TEXTURE_GEN_S);
    gfxEnable(GL_TEXTURE_GEN_T);
    int sh = worldShaderBegin(1);
    gfxMeshDraw(objList("monsters/grasp_hand"));
    if (sh) worldShaderEnd();
    gfxDisable(GL_TEXTURE_GEN_S);
    gfxDisable(GL_TEXTURE_GEN_T);
    gfxDisable(GL_TEXTURE_2D);
    gfxPopMatrix();
}

/* every monster and weapon now: files read, skeletons found, part meshes built (the dog has 40k triangles),
 * so the first one that shows up in the forest does not freeze the game */
void modelWarm(void) {
    for (int t = 0; t < NMTYPES; t++) {
        Model *md = modelGet(t);
        for (int k = 0; md && k < md->nparts; k++) if (md->parts[k].ntri) partBuild(&md->parts[k]);
        for (int i = 0; i < nPieces[t]; i++) if (pieceTab[t][i].shin.ntri) partBuild(&pieceTab[t][i].shin);
        monRig(t);
    }
    for (int w = 0; w < 4; w++) {
        Model *md = weaponModel(w);
        for (int k = 0; md && k < md->nparts; k++) if (md->parts[k].ntri) partBuild(&md->parts[k]);
    }
}
