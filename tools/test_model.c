/* Test of the OBJ reader (src/objmesh.c) and of the parts of src/model.c on files written on the fly: make test */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../src/model.c"   /* included, not linked: the static functions are needed */
#include "../src/objmesh.c"
#include "../include/hands.h"

/* the rest of the game is not needed: stubs for the linker */
MonStats monStats[NMONTYPES];
float levelTime;
const Mon *pullMon;
float shoveT, heldPull[3];
const Mon *pullMon;
float playerX, playerZ;
float groundH(float x, float z) { (void)x; (void)z; return 0; }
void bodyWorld(const Body *b, const float l[3], float out[3]) { (void)b; (void)l; (void)out; }
float legsWalk(const LegFrame *f, const LegGeo *g, const LegGait *q, int n, float phase,
               float vx_, float vz_, float amt, LegPose *out) {
    (void)f; (void)g; (void)q; (void)n; (void)phase; (void)vx_; (void)vz_; (void)amt; (void)out; return 0;
}
void dirLocal(const LegFrame *f, const float w[3], float o[3]) { (void)f; (void)w; (void)o; }
void legsLoose(const LegGeo *g, int n, float dy, float dz, LegPose *out) { (void)g; (void)n; (void)dy; (void)dz; (void)out; }
void legsReach(const LegGeo *g, int n, float dy, float dz, LegPose *out) { (void)g; (void)n; (void)dy; (void)dz; (void)out; }
void legHip(const LegGeo *g, const LegPose *p, int d) { (void)g; (void)p; (void)d; }
void legKnee(const LegGeo *g, const LegPose *p, int d) { (void)g; (void)p; (void)d; }
void legAnkle(const LegGeo *g, const LegPose *p, int d) { (void)g; (void)p; (void)d; }
GLuint texGet(const char *name) { (void)name; return 0; }
int worldShaderBegin(int mode) { (void)mode; return 0; }
void worldShaderUnlit(int mode) { (void)mode; }
void worldShaderEnd(void) {}
void worldShaderDetail(GLuint tex, float rep) { (void)tex; (void)rep; }

#define OBJ "build/test_model.obj"
#define MTL "build/test_model.mtl"

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f);
    fputs(text, f);
    fclose(f);
}

static Model *parse(const char *text, int withColor) {
    put(OBJ, text);
    Model *md = modelParse(OBJ, withColor);
    assert(md);
    return md;
}

static void freeModel(Model *md) {
    for (int i = 0; i < md->nparts; i++) { free(md->parts[i].data); free(md->parts[i].rgb); }
    free(md);
}

#define V4 "v 1 0 2\nv 3 1 4\nv 5 2 6\nv 7 3 8\n"

static float flat(float x, float z) { (void)x; (void)z; return 0; }

/* skinned monsters: fingers and pelvis move when walking; a limp leg falls keeping its length, knee forward */
static void testRig(int type) {
    const Rig *r = monRig(type);
    assert(r && r->q->njoint <= IQM_MAXJOINTS);
    const Iqm *q = r->q;
    int fin = iqmJoint(q, "fingers.L"), pel = iqmJoint(q, "pelvis");
    assert(fin >= 0 && pel >= 0 && iqmJoint(q, "tips.R") >= 0 && iqmJoint(q, "thumb.R") >= 0);
    float a[IQM_MAXJOINTS * IQM_POSE], b[IQM_MAXJOINTS * IQM_POSE], curl = 0, turn = 0;
    iqmSample(q, r->clip[CL_WALK], 0, 1, a);
    iqmSample(q, r->clip[CL_WALK], 12, 1, b);
    for (int k = 3; k < 7; k++) {
        curl += fabsf(a[fin * IQM_POSE + k] - b[fin * IQM_POSE + k]);
        turn += fabsf(a[pel * IQM_POSE + k] - b[pel * IQM_POSE + k]);
    }
    assert(curl > 0.05f && turn > 0.02f);

    float lo, hi;                               /* loads the parts: every skinned mesh has its color */
    Mon g; memset(&g, 0, sizeof(g)); g.type = type; g.h = 2.57f; g.alive = 1;
    monSpan(&g, &lo, &hi);
    modelGet(type);
    for (int k = 0; k < q->nmesh; k++) {
        int i = 0;
        while (i < nPieces[type] && strcmp(pieceTab[type][i].part, q->mesh[k].name)) i++;
        if (i == nPieces[type]) { printf("skinned mesh %s has no .parts line\n", q->mesh[k].name); exit(1); }
    }

    float hip[3] = {0, 1, 0}, knee[3] = {0, 0.56f, 0.02f}, ankle[3] = {0, 0.14f, 0}, fwd[3] = {0, 0, 1};
    Chain c;
    chainInit(&c, hip, knee, ankle, 2);
    hip[1] = 0.3f;                              /* the body drops: the leg has to fold */
    for (int i = 0; i < 300; i++) chainStep(&c, hip, fwd, flat, 1.0f / 90);
    float t = 0, sh = 0;
    for (int k = 0; k < 3; k++) {
        t += (c.p[0][k] - hip[k]) * (c.p[0][k] - hip[k]);
        sh += (c.p[1][k] - c.p[0][k]) * (c.p[1][k] - c.p[0][k]);
    }
    assert(fabsf(sqrtf(t) - c.len[0]) < 0.03f && fabsf(sqrtf(sh) - c.len[1]) < 0.03f);
    assert(c.p[0][1] >= 0.04f && c.p[1][1] >= 0.04f);
    assert(c.p[0][2] >= (hip[2] + c.p[1][2]) * 0.5f - 0.01f);

    /* the fingers of a corpse follow the forearm the physics has moved */
    IqmMat skin[IQM_MAXJOINTS], was;
    iqmSkin(q, a, skin);
    int fo = iqmJoint(q, "forearm.L");
    float before[3], after[3], at[3], rest[3];
    iqmPoint(skin[fo], q->joint[fin].head, before);
    iqmPoint(skin[fin], q->joint[fin].head, at);
    assert(fabsf(before[1] - at[1]) < 0.05f);
    memcpy(was, skin[fo], sizeof(IqmMat));
    skin[fo][3] += 1;                           /* forearm moved 1 m sideways */
    iqmPoint(skin[fin], q->joint[fin].head, rest);
    iqmFollow(q, skin, fo, was);
    iqmPoint(skin[fin], q->joint[fin].head, after);
    assert(fabsf(after[0] - rest[0] - 1) < 0.01f && fabsf(after[1] - rest[1]) < 0.01f);
}

/* the dog: every mesh has its color, the legs follow the gait, a corpse keeps its bones joined */
static void testDog(void) {
    const Rig *r = monRig(MON_DOG);
    assert(r && r->q->njoint <= IQM_MAXJOINTS);
    Mon g; memset(&g, 0, sizeof(g)); g.type = MON_DOG; g.h = 1.3f; g.alive = 1;
    float lo, hi;
    monSpan(&g, &lo, &hi);
    modelGet(MON_DOG);
    for (int k = 0; k < r->q->nmesh; k++) {
        int i = 0;
        while (i < nPieces[MON_DOG] && strcmp(pieceTab[MON_DOG][i].part, r->q->mesh[k].name)) i++;
        if (i == nPieces[MON_DOG]) { printf("dog mesh %s has no .parts line\n", r->q->mesh[k].name); exit(1); }
    }
    assert(nLegs[MON_DOG] == 4 && lo < 0.1f && hi > 1.1f && hi < 1.6f);

    IqmMat skin[IQM_MAXJOINTS];
    LegPose legs[4] = {{0}};
    legs[0].hip = 0.6f;
    dogPose(r, &g, legs, skin);
    int l = (legGeo[MON_DOG][0].hz > 0 ? 0 : 2) + (legGeo[MON_DOG][0].hx > 0 ? 0 : 1), j = r->jt[DG_LEG + 3 * l + 2];
    float at[3];
    iqmPoint(skin[j], r->q->joint[j].head, at);
    assert(fabsf(at[2] - r->q->joint[j].head[2]) > 0.2f);             /* the right paw moved */

    /* the fight (tools/gen_dog_fight.py): in every frame of the two clips the hero's right forearm runs through the dog's
     * mouth, between elbow and hand, and the head shakes it */
    Iqm *hq = iqmLoad("assets/models/player/hero.iqm");
    assert(hq);
    int hc = iqmAnim(hq, "mauled"), ef = iqmJoint(hq, "forearm.R"), eh = iqmJoint(hq, "hand.R");
    assert(hc >= 0 && ef >= 0 && eh >= 0 && hq->anim[hc].n == 61 && iqmAnim(hq, "mauled_punch") >= 0);
    static const float D[3] = FIGHT_DOG;
    float xlo = 9, xhi = -9;
    for (int i = 0; i < 60; i++) {
        float mo[3], hp[IQM_MAXJOINTS * IQM_POSE], E[3], W[3], n[3], len = 0, along = 0, off = 0;
        g.pin = PIN_TIME - 0.4f - i / 30.0f;
        dogMouth(&g, mo);
        mo[1] -= 0.02f;
        for (int k = 0; k < 3; k++) mo[k] += D[k];
        IqmMat hs[IQM_MAXJOINTS];
        iqmSample(hq, hc, fightFrame(&g), 0, hp);
        iqmSkin(hq, hp, hs);
        iqmPoint(hs[ef], hq->joint[ef].head, E);
        iqmPoint(hs[eh], hq->joint[eh].head, W);
        for (int k = 0; k < 3; k++) { n[k] = W[k] - E[k]; len += n[k] * n[k]; }
        len = sqrtf(len);
        for (int k = 0; k < 3; k++) along += (mo[k] - E[k]) * n[k] / len;
        for (int k = 0; k < 3; k++) { float o = mo[k] - E[k] - n[k] / len * along; off += o * o; }
        if (sqrtf(off) > 0.03f || along < 0.10f || along > len + 0.06f) { printf("fight frame %d: mouth %.3f off the forearm, %.3f along (%.3f)\n", i, sqrtf(off), along, len); exit(1); }
        xlo = fminf(xlo, mo[0]); xhi = fmaxf(xhi, mo[0]);
    }
    assert(xhi - xlo > 0.08f);
    g.pin = PIN_TIME; assert(fightIn(&g) == 0);
    g.pin = PIN_TIME - 0.4f; assert(fightIn(&g) == 1 && fmodf(fightFrame(&g) + 0.01f, 60) < 0.1f);     /* the first bite of game.c is frame 0 */
    /* getting up: starts where the knockdown ended, and the head never goes under the ground */
    int kd = iqmAnim(hq, "knockdown"), gu = iqmAnim(hq, "getup"), jh = iqmJoint(hq, "head");
    assert(kd >= 0 && gu >= 0 && jh >= 0);
    float was[3] = {0, 0, 0};
    for (int i = -1; i < hq->anim[gu].n; i++) {                  /* -1: the knockdown's last frame */
        float hp[IQM_MAXJOINTS * IQM_POSE], at[3];
        IqmMat hs[IQM_MAXJOINTS];
        iqmSample(hq, i < 0 ? kd : gu, i < 0 ? hq->anim[kd].n - 1 : i, 0, hp);
        iqmSkin(hq, hp, hs);
        iqmPoint(hs[jh], hq->joint[jh].head, at);
        assert(at[1] > 0.2f);
        if (i >= 0) assert(fabsf(at[0] - was[0]) + fabsf(at[1] - was[1]) + fabsf(at[2] - was[2]) < 0.25f);
        memcpy(was, at, sizeof was);
    }
    /* no arm bone turns over between two frames of a weapon clip: in between, the weapon would spin */
    for (int c = 0; c < hq->nanim; c++) {
        const IqmAnim *an = &hq->anim[c];
        if (strncmp(an->name, "axe_", 4) && strncmp(an->name, "pistol_", 7) && strncmp(an->name, "shotgun_", 8) && strncmp(an->name, "defender_", 9)) continue;
        for (int f = 0; f + 1 < an->n; f++)
            for (int j = 0; j < hq->njoint; j++) {
                const float *x = hq->frames + ((size_t)(an->first + f) * hq->njoint + j) * IQM_POSE, *y = x + hq->njoint * IQM_POSE;
                float dot = fabsf(x[3] * y[3] + x[4] * y[4] + x[5] * y[5] + x[6] * y[6]);
                if (strncmp(hq->joint[j].name, "w_", 2) && dot < 0.8f) { printf("%s: %s turns over at frame %d\n", an->name, hq->joint[j].name, f); exit(1); }
            }
    }
    /* the weapons' moving parts are bones: the barrels fall open in the reload and close again, the trigger is pulled in the shot */
    assert(hq->njoint <= IQM_MAXJOINTS);
    const struct { const char *clip, *bone; float min; } part[] = {
        {"shotgun_reload", "w_barrels", 30}, {"shotgun_fire", "w_trigger", 10}, {"pistol_fire", "w_trigger", 20}, {"pistol_fire", "w_hammer", 20}, {"pistol_reload", "w_gate", 60}};
    for (int k = 0; k < 5; k++) {
        int an = iqmAnim(hq, part[k].clip), jp = iqmJoint(hq, part[k].bone), jw = iqmJoint(hq, "weapon");
        assert(an >= 0 && jp >= 0 && jw >= 0);
        float top = 0, last = 0;
        for (int i = 0; i < hq->anim[an].n; i++) {
            float hp[IQM_MAXJOINTS * IQM_POSE], tr = 0;
            IqmMat hs[IQM_MAXJOINTS];
            iqmSample(hq, an, i, 0, hp);
            iqmSkin(hq, hp, hs);
            for (int c = 0; c < 12; c++) if (c % 4 < 3) tr += hs[jw][c] * hs[jp][c];
            last = acosf(fmaxf(-1, fminf(1, (tr - 1) / 2))) * 57.2958f;
            top = fmaxf(top, last);
        }
        if (top < part[k].min || last > 1.5f) { printf("%s %s: turns %.1f, ends at %.1f degrees\n", part[k].clip, part[k].bone, top, last); exit(1); }
    }
    /* the Defender's forend slides back and home, in the shot and in the reload */
    for (int k = 0; k < 2; k++) {
        int an = iqmAnim(hq, k ? "defender_reload" : "defender_fire"), jp = iqmJoint(hq, "w_barrels"), jw = iqmJoint(hq, "weapon");
        assert(an >= 0);
        float top = 0, d = 0;
        for (int i = 0; i < hq->anim[an].n; i++) {
            float hp[IQM_MAXJOINTS * IQM_POSE], p[3], w[3];
            IqmMat hs[IQM_MAXJOINTS];
            iqmSample(hq, an, i, 0, hp);
            iqmSkin(hq, hp, hs);
            iqmPoint(hs[jp], hq->joint[jp].head, p); iqmPoint(hs[jw], hq->joint[jw].head, w);
            d = hypotf(hypotf(p[0] - w[0], p[1] - w[1]), p[2] - w[2]);
            top = fmaxf(top, d);
        }
        if (fabsf(top - 0.075f) > 0.004f || d > 0.001f) { printf("defender forend: slides %.3f, ends at %.3f\n", top, d); exit(1); }
    }
    iqmFree(hq);
    g.pin = 0;

    /* pounce: the legs stay on the torso, the mouth opens coming down */
    float shut = 0;
    for (int fall = 0; fall < 2; fall++) {
        g.leapT = 0.4f; g.vy = fall ? -3.4f : 3.4f;
        dogPose(r, &g, legs, skin);
        int hip = r->jt[DG_LEG + 6], pel = r->jt[DG_PELVIS], jw = r->jt[DG_JAW], hd = r->jt[DG_HEAD];
        float a[3], b[3], tip[3] = {0, 0.7f, 1.1f};
        iqmPoint(skin[pel], r->q->joint[hip].head, a);
        iqmPoint(skin[hip], r->q->joint[hip].head, b);
        for (int k = 0; k < 3; k++) assert(fabsf(a[k] - b[k]) < 0.01f);
        iqmPoint(skin[jw], tip, a);
        iqmPoint(skin[hd], tip, b);
        if (!fall) shut = a[1] - b[1];
        else assert(a[1] - b[1] < shut - 0.1f);
    }
    g.leapT = 0; g.vy = 0;

    g.alive = 0; g.limp = 1; g.die = DIE_TIME - 1;
    for (int i = 0; i < 90; i++) { levelTime += 1.0f / 30; dogPose(r, &g, legs, skin); }
    int th = r->jt[DG_LEG], sh = r->jt[DG_LEG + 1];
    float a[3], b[3];
    iqmPoint(skin[th], r->q->joint[sh].head, a);
    iqmPoint(skin[sh], r->q->joint[sh].head, b);
    for (int k = 0; k < 3; k++) assert(fabsf(a[k] - b[k]) < 0.01f);    /* the knee stays one knee */
}

/* wraith, crow, bat: every mesh is colored by .parts, and the Blender clips move it */
static void testFlyer(int type) {
    const Rig *r = monRig(type);
    assert(r && r->q->njoint <= IQM_MAXJOINTS);
    modelGet(type);
    for (int k = 0; k < r->q->nmesh; k++) {
        int i = 0;
        while (i < nPieces[type] && strcmp(pieceTab[type][i].part, r->q->mesh[k].name)) i++;
        if (i == nPieces[type]) { printf("%s mesh %s has no .parts line\n", MNAMES[type], r->q->mesh[k].name); exit(1); }
    }
    Mon m; memset(&m, 0, sizeof(m)); m.type = type; m.alive = 1;
    IqmMat skin[IQM_MAXJOINTS];
    static float first[40000][3];
    assert(r->q->nvert <= 40000);
    float moved = 0;
    for (int f = 0; f < 60; f++) {
        float v[3], n[3];
        levelTime = f / 60.0f;
        flyPose(r, &m, skin);
        for (int k = 0; k < r->q->nvert; k++) {
            iqmVertex(r->q, skin, k, v, n);
            if (!f) memcpy(first[k], v, sizeof(v));
            else moved = fmaxf(moved, fabsf(v[1] - first[k][1]) + fabsf(v[0] - first[k][0]));
        }
    }
    levelTime = 0;
    if (moved < (type == 3 ? 0.08f : 0.2f)) { printf("%s does not move: %.3f\n", MNAMES[type], moved); exit(1); }
}

/* the hero's skin: the bones and clips src/player.c asks for, and the clips move him */
static void testHero(void) {
    Iqm *q = iqmLoad("assets/models/player/hero.iqm");
    assert(q);
    const char *bones[] = {"hips", "spine", "chest", "neck", "upperarm.L", "upperarm.R", "thigh.L", "thigh.R",
                           "shin.L", "shin.R", "foot.L", "foot.R"};
    for (size_t i = 0; i < sizeof(bones) / sizeof(*bones); i++) assert(iqmJoint(q, bones[i]) >= 0);
    const char *clips[] = {"idle", "walk", "run", "jump", "limp", "hurt"};
    for (int i = 0; i < 6; i++) assert(iqmAnim(q, clips[i]) >= 0);
    for (int i = 0; i < q->nmesh; i++) assert(strchr(q->mesh[i].name, ':'));      /* "part:RRGGBB" */
    assert(q->uv);
    for (int i = 0; i < q->nvert * 2; i++) assert(q->uv[i] >= -0.01f && q->uv[i] <= 1.01f);
    float a[IQM_MAXJOINTS * IQM_POSE], b[IQM_MAXJOINTS * IQM_POSE], swing = 0;
    iqmSample(q, iqmAnim(q, "walk"), 8, 1, a);
    iqmSample(q, iqmAnim(q, "walk"), 24, 1, b);
    int arm = iqmJoint(q, "upperarm.L");
    for (int k = 3; k < 7; k++) swing += fabsf(a[arm * IQM_POSE + k] - b[arm * IQM_POSE + k]);
    assert(swing > 0.1f);
    iqmFree(q);
}

int main(void) {
    int vi, ti, ni;
    testHero();
    testRig(0);
    testRig(1);
    testDog();
    for (int t = 3; t < 6; t++) testFlyer(t);

    /* vertex indices: all OBJ forms, first token only */
    assert(*faceIdx("12/34/56", &vi, &ti, &ni) == 0 && vi == 12 && ti == 34 && ni == 56);
    assert(*faceIdx("12//56", &vi, &ti, &ni) == 0 && vi == 12 && ti == 0 && ni == 56);
    assert(*faceIdx("7", &vi, &ti, &ni) == 0 && vi == 7 && ni == 0);
    assert(*faceIdx("3/4", &vi, &ti, &ni) == 0 && vi == 3 && ti == 4 && ni == 0);
    assert(*faceIdx("5/1/2 9/9/9", &vi, &ti, &ni) == ' ' && vi == 5 && ni == 2);
    assert(*faceIdx("-1//-2", &vi, &ti, &ni) == 0 && vi == -1 && ni == -2);
    faceIdx("99999999999999999999", &vi, &ti, &ni);
    assert(vi == 0);                                                  /* outside int: invalid, not -1 */

    /* a square becomes two triangles; x and z flipped (front on +Z) */
    Model *md = parse(V4 "vn 0 1 0\no body\nf 1//1 2//1 3//1 4//1\n", 0);
    assert(md->nparts == 1 && !strcmp(md->parts[0].name, "body"));
    MPart *p = &md->parts[0];
    assert(p->ntri == 2 && !p->rgb);
    float *d = p->data;
    assert(d[0] == -1 && d[1] == 0 && d[2] == -2);                    /* vertex 1 */
    assert(d[3] == -0.0f && d[4] == 1 && d[5] == -0.0f);              /* normal */
    assert(d[6] == -3 && d[12] == -5);                                /* vertices 2 and 3 */
    assert(d[18] == -1 && d[24] == -5 && d[30] == -7);                /* second triangle: 1 3 4 */
    freeModel(md);

    /* faces before any object and out-of-range indices: ignored */
    md = parse(V4 "f 1 2 3\no a\nf 1 2 9\nf 0 1 2\nf 1 2 3\n", 0);
    assert(md->nparts == 1 && md->parts[0].ntri == 1);
    freeModel(md);

    /* file without normals: normal pointing up */
    md = parse(V4 "o a\nf 1 2 3\n", 0);
    assert(md->parts[0].ntri == 1);
    d = md->parts[0].data;
    assert(d[3] == 0 && d[4] == 1 && d[5] == 0 && d[16] == 1);
    freeModel(md);

    /* negative indices: counted from the last vertex read */
    md = parse(V4 "vn 0 0 1\no a\nf -4//-1 -3//-1 -2//-1\n", 0);
    d = md->parts[0].data;
    assert(md->parts[0].ntri == 1 && d[0] == -1 && d[6] == -3 && d[12] == -5 && d[5] == -1);
    freeModel(md);

    /* unnamed object: empty name, not random memory */
    md = parse(V4 "o \nf 1 2 3\n", 0);
    assert(md->nparts == 1 && md->parts[0].name[0] == 0 && md->parts[0].ntri == 1);
    freeModel(md);

    /* more objects than the maximum: the last ones end up in the last part, no overflow */
    char big[4096] = V4;
    for (int i = 0; i < MAXPARTS + 5; i++) {
        char l[32];
        snprintf(l, sizeof(l), "o p%d\nf 1 2 3\n", i);
        strcat(big, l);
    }
    md = parse(big, 0);
    assert(md->nparts == MAXPARTS);
    assert(md->parts[MAXPARTS - 1].ntri == 6);
    freeModel(md);

    /* face with more than 64 vertices: the first 64 are taken, i.e. 62 triangles */
    char poly[2048] = V4 "o a\nf";
    for (int i = 0; i < 80; i++) strcat(poly, i % 2 ? " 2" : " 3");
    strcat(poly, "\n");
    md = parse(poly, 0);
    assert(md->parts[0].ntri == 62);
    freeModel(md);

    /* colors from the .mtl file, only if requested */
    put(MTL, "newmtl red\nKd 0.9 0.1 0.2\nnewmtl grey\n");
    const char *col = V4 "mtllib test_model.mtl\no a\nusemtl red\nf 1 2 3\nusemtl grey\nf 1 2 4\nusemtl nobody\nf 2 3 4\n";
    md = parse(col, 1);
    float *c = md->parts[0].rgb;
    assert(md->parts[0].ntri == 3 && c);
    assert(c[0] == 0.9f && c[1] == 0.1f && c[2] == 0.2f);
    assert(c[3] == 0.8f && c[4] == 0.8f && c[5] == 0.8f);             /* Kd missing: grey */
    assert(c[6] < 0);                                                  /* unknown material: no color */
    freeModel(md);
    md = parse(col, 0);
    assert(!md->parts[0].rgb);
    freeModel(md);

    /* dog paws: each triangle into the sub-part of its quadrant */
    md = parse("v 1 0 1\nv 1 0.1 1\nv 1.1 0 1\nv -1 0 -1\nv -1 0.1 -1\nv -1.1 0 -1\no z_paws\nf 1 2 3\nf 4 5 6\n", 0);
    assert(partFind(md, "z_paws_BR") && partFind(md, "z_paws_BR")->ntri == 1);   /* x,z>0 in the file: back right */
    assert(partFind(md, "z_paws_FL") && partFind(md, "z_paws_FL")->ntri == 1);
    freeModel(md);

    /* split at the knee: straddling triangles stay in both parts */
    md = parse("v 0 0 0\nv 1 0 0\nv 0 0.3 0\nv 0 1 0\nv 1 1 0\nv 0 1.3 0\nv 0 0.4 0\nv 1 0.5 0\nv 0 0.6 0\no leg\nf 1 2 3\nf 4 5 6\nf 7 8 9\n", 0);
    modelSplit(md, "leg", "shin", 0.5f);
    MPart *up = partFind(md, "leg"), *low = partFind(md, "shin");
    assert(up && low);
    assert(low->ntri == 2 && up->ntri == 2);                          /* low + straddling, high + straddling */
    modelSplit(md, "leg", "shin", 0.5f);                               /* the second time it does nothing */
    assert(md->nparts == 2 && low->ntri == 2);
    freeModel(md);

    /* all the real game models load */
    const char *real[] = {"assets/models/monsters/bat.obj", "assets/models/monsters/crow.obj", "assets/models/monsters/dog_zombie.obj"};
    for (int i = 0; i < 3; i++) {
        md = modelParse(real[i], 1);
        assert(md && md->nparts > 0);
        int tri = 0;
        for (int k = 0; k < md->nparts; k++) tri += md->parts[k].ntri;
        assert(tri > 0);
        freeModel(md);
    }

    remove(OBJ);
    remove(MTL);
    /* aiming at the crow: the extent follows the wingbeat (tips raised at ~0.53 m,
     * measured on the loaded mesh) and moves when the body tilts */
    {
        Mon c; memset(&c, 0, sizeof(c));
        c.type = 4; c.alive = 1; c.h = 0.23f; c.y = 3; c.x = 1; c.z = 2;
        float lo, hi, mlo = 9, mhi = 0;
        for (int k = 0; k < 2000; k++) { levelTime = k * 0.005f; monSpan(&c, &lo, &hi); mlo = fminf(mlo, hi); mhi = fmaxf(mhi, hi); }
        if (mlo > 0.35f || mhi < 0.5f || mhi > 0.6f) { printf("crow wings: top from %.3f to %.3f\n", mlo, mhi); return 1; }
        levelTime = 0;
        float lo0, hi0, lo1, hi1;
        monSpan(&c, &lo0, &hi0);
        c.tx = 0.9f;                                   /* dive: whole body tilted by 0.9 rad */
        monSpan(&c, &lo1, &hi1);
        if (fabsf(lo1 - lo0) + fabsf(hi1 - hi0) < 0.05f) { printf("lean ignored: %.3f..%.3f vs %.3f..%.3f\n", lo1, hi1, lo0, hi0); return 1; }
        /* standing ghoul: from feet to head; lower while emerging */
        Mon g; memset(&g, 0, sizeof(g)); g.type = 0; g.h = 2.57f; g.alive = 1;
        monSpan(&g, &lo, &hi);
        if (lo > 0.05f || hi < 2.4f || hi > 2.7f) { printf("standing ghoul: %.3f..%.3f\n", lo, hi); return 1; }
        float rhi = hi;
        g.rise = 0.4f; monSpan(&g, &lo, &hi);
        if (hi > rhi - 0.8f) { printf("emerging ghoul: top %.3f (standing %.3f)\n", hi, rhi); return 1; }
        /* wraith: floats above the ground (m->y is the ground) */
        Mon w; memset(&w, 0, sizeof(w)); w.type = 3; w.h = 2.35f; w.alive = 1;
        monSpan(&w, &lo, &hi);
        if (lo < 0.1f || hi < 2.3f) { printf("wraith: %.3f..%.3f\n", lo, hi); return 1; }
        /* the cloak ripples: its phase depends on x, the hovering does not */
        float wl0 = 9, wl1 = -9;
        for (int k = 0; k < 40; k++) { w.x = k * 0.37f; monSpan(&w, &lo, &hi); wl0 = fminf(wl0, lo); wl1 = fmaxf(wl1, lo); }
        if (wl1 - wl0 < 0.02f) { printf("cloak still for aiming: bottom %.3f..%.3f\n", wl0, wl1); return 1; }
        w.x = 0;
        /* dog: head raised at ~1.3 m */
        Mon d; memset(&d, 0, sizeof(d)); d.type = 2; d.h = 1.3f; d.alive = 1;
        monSpan(&d, &lo, &hi);
        if (lo > 0.05f || hi < 1.1f || hi > 1.5f) { printf("dog: %.3f..%.3f\n", lo, hi); return 1; }
    }
    /* static .obj models (tools/gen_props.py, gen_hands.c, gen_grasp_hand.py) */
    {
        static const char *need[] = {"props/pine0", "props/pine1", "props/pine2", "props/dead0", "props/dead1", "props/dead2",
                                     "props/grave0", "props/grave1", "props/grave2", "props/rock0", "props/rock1", "props/rock2",
                                     "props/lantern", "props/stump", "props/log", "props/mushrooms", "props/bones",
                                     "props/gate", "props/menhir", "props/mound", "props/pebble", "monsters/grasp_hand",
                                     "props/grass0", "props/grass1", "props/grass2", "props/bush0", "props/bush1",
                                     "props/bush2", "props/bush3", "props/bush4"};
        for (int i = 0; i < (int)(sizeof(need) / sizeof(*need)) + NHANDS; i++) {
            const char *n = i < (int)(sizeof(need) / sizeof(*need)) ? need[i] : HAND_OBJ[i - (int)(sizeof(need) / sizeof(*need))];
            char path[160];
            snprintf(path, sizeof(path), "assets/models/%s.obj", n);
            ObjMesh o;
            if (!objParse(path, &o)) { printf("%s: empty or missing\n", path); return 1; }
            float lo = 1e9f, hi = -1e9f;
            for (int v = 0; v < o.ntri * 3; v++) { lo = fminf(lo, o.v[v * 11 + 1]); hi = fmaxf(hi, o.v[v * 11 + 1]); }
            /* firs ~9 m tall, hands ~20 cm, arm from the shoulder down */
            if (!strcmp(n, "props/pine0") && (hi < 8.5f || lo > -0.3f)) { printf("pine0: y %.2f..%.2f\n", lo, hi); return 1; }
            if (!strncmp(n, "player/hand_", 12) && (hi - lo < 0.08f || hi - lo > 0.4f)) { printf("%s: height %.3f\n", n, hi - lo); return 1; }
            if (!strcmp(n, "monsters/grasp_hand") && (hi > 0.1f || lo > -1.0f)) { printf("grasp_hand: y %.2f..%.2f\n", lo, hi); return 1; }
            objFree(&o);
        }
        /* the weapons: src/player.c moves these parts by name */
        static const char *weap[4][2] = {{"w_pistol", "frame grip cylinder hammer gate round trigger"},
            {"w_shotgun", "receiver stock barrels forend rimL rimR shell"}, {"w_axe", "handle head"},
            {"w_defender", "receiver trigger stock barrel forend shell"}};
        for (int w = 0; w < 4; w++) {
            char path[96], names[96];
            snprintf(path, sizeof(path), "assets/models/weapons/%s.obj", weap[w][0]);
            snprintf(names, sizeof(names), "%s", weap[w][1]);
            ObjMesh o;
            if (!objParse(path, &o)) { printf("%s: empty or missing\n", path); return 1; }
            for (char *n = strtok(names, " "); n; n = strtok(0, " ")) {
                int tri = 0;
                for (int t = 0; t < o.ntri; t++) tri += o.grp[t] >= 0 && !strcmp(o.gname[o.grp[t]], n);
                if (!tri) { printf("%s: part %s missing\n", path, n); return 1; }
            }
            objFree(&o);
        }
        /* materials: mushrooms glow (Ke), the fir trunk has bark */
        ObjMesh o;
        objParse("assets/models/props/mushrooms.obj", &o);
        int glow = 0;
        for (int k = 0; k < o.nm; k++) glow |= o.m[k].ke[1] > 0.5f;
        objFree(&o);
        objParse("assets/models/props/pine0.obj", &o);
        int bark = 0;
        for (int k = 0; k < o.nm; k++) bark |= !strcmp(o.m[k].tex, "bark");
        objFree(&o);
        if (!glow || !bark) { printf("prop materials lost (mushrooms %d bark %d)\n", glow, bark); return 1; }
    }
    puts("models: ok");
    return 0;
}
