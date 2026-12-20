/* THE FIRST-PERSON PLAYER
 *
 * Weapons come from assets/models/weapons/w_*.obj (see tools/gen_weapons_blend.py).
 * drawViewModel: 3D weapon (axe, pistol, double-barrel shotgun) held
 *   by the bare left hand and the right in the steel gauntlet, in a separate pass with
 *   a clean depth buffer, so it does not go into walls. Lights are already in
 *   eye coordinates (set by drawWorld): lanterns, moon and muzzle flash
 *   light the hands too.
 * drawPlayerBody: the hero, one skin on a skeleton (assets/models/player/hero.iqm,
 *   see tools/gen_hero_blend.py), visible when looking down and in reflections:
 *   legs on the terrain (legs.c), torso leaning with the gait, the clips of
 *   hero.blend for arms, limp, jump and pain, blood when hurt, plus a soft
 *   shadow on the ground. The arms that hold the weapons are rigid, from hero.obj. */
#include "forest.h"
#include "hands.h"                        /* grips, P3 and meshes in assets/models/player/hand_*.obj */
#include "iqm.h"

#define DEG 57.29578f

/* colors */
static void col(float r, float g, float b) { gfxColor3f(r, g, b); }
#define METAL  col(0.30f, 0.31f, 0.34f)
#define DARKM  col(0.14f, 0.14f, 0.16f)
#define WOOD   col(0.38f, 0.24f, 0.13f)

/* ---- hands --------------------------------------------------------------
 * Bare dirty hands (the right one in the steel gauntlet), one mesh per grip
 * in assets/models/player/hand_*.obj, written by tools/gen_hands.c. Geometry
 * in hand coordinates (meters): origin at the wrist, +y towards the knuckles,
 * +z back of the hand, +x towards the little finger (right hand; the left is mirrored). */
static void skinCol(void) { col(0.40f, 0.31f, 0.26f); }

static void skinOn(void) {                     /* skin: slightly glossy, pores and dirt from the texture */
    static const float sp[4] = {0.09f, 0.08f, 0.07f, 1};
    gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
    gfxMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 12);
    worldShaderDetail(texGet("skin"), 16);
    skinCol();
}

static void handMesh(int id);

/* places the hand: wrist at w, a = from index to little finger, d = where
 * the back of the hand faces */
static void handAt(int id, P3 w, P3 a, P3 d, int left) {
    a = nrm3(a);
    d = nrm3(sub3(d, mul3(a, dot3(d, a))));
    P3 f = left ? crs3(a, d) : crs3(d, a);
    float m[16] = {a.x, a.y, a.z, 0, f.x, f.y, f.z, 0, d.x, d.y, d.z, 0, w.x, w.y, w.z, 1};
    gfxPushMatrix();
    gfxMultMatrixf(m);
    handMesh(id);
    gfxPopMatrix();
}

/* wrist of a hand closed on a handle through c (radius rh, axis a).
 * With tilt the handle crosses the palm diagonally (real grip: from the
 * base of the index to the heel of the little finger); *ax = knuckle axis */
static P3 gripWrist(P3 c, P3 a, P3 d, float rh, int left, float tilt, P3 *ax) {
    a = nrm3(a);
    d = nrm3(sub3(d, mul3(a, dot3(d, a))));
    P3 g = left ? crs3(a, d) : crs3(d, a);
    float cs = cosf(tilt / DEG), sn = sinf(tilt / DEG);
    P3 f = sub3(mul3(g, cs), mul3(a, sn));
    *ax = add3(mul3(a, cs), mul3(g, sn));
    return add3(sub3(c, mul3(f, GRIP_Y)), mul3(d, 0.019f + rh));
}

/* The meshes (assets/models/player/hand_*.obj, ~5 MB each) are read in a thread
 * at startup, while the title is up, and on first use go into a display
 * list (a few ms), so weapon switching does not stall. */
static float *handTri[NHANDS];
static int handNV[NHANDS];
static GLuint handList[NHANDS];
static SDL_Thread *handThread;
static SDL_AtomicInt handReady[NHANDS];


static void handCompute(int id) { handTri[id] = objTris9(HAND_OBJ[id], &handNV[id]); }   /* tools/gen_hands.c */

static int SDLCALL handWorker(void *unused) {
    (void)unused;
    static const int order[NHANDS] = {H_PISR, H_PISL, H_LOAD, H_AXE, H_STOCK, H_FORE, H_FENDR, H_FENDL, H_FENDLF, H_PISF};   /* pistol first, the starting weapon */
    for (int i = 0; i < NHANDS; i++) {
        handCompute(order[i]);
        SDL_SetAtomicInt(&handReady[order[i]], 1);
    }
    return 0;
}

void startHandBuild(void) {
    if (!handThread) handThread = SDL_CreateThread(handWorker, "hands", NULL);
}

static void handMesh(int id) {
    if (!handList[id]) {
        if (handThread) {
            if (!SDL_GetAtomicInt(&handReady[id])) return;          /* still computing: no hand for a few frames, no stall */
        } else if (!handTri[id]) handCompute(id);                /* thread never started */
        handList[id] = gfxMeshNew();
        gfxMeshBegin(handList[id]);
        gfxBegin(GL_TRIANGLES);
        for (int v = 0; v < handNV[id]; v++) {
            const float *o = handTri[id] + 9 * v;
            gfxColor3fv(o + 6); gfxNormal3fv(o + 3); gfxVertex3fv(o);
        }
        gfxEnd();
        gfxMeshEnd();
        free(handTri[id]);
        handTri[id] = NULL;
    }
    if (handSteel(id)) {
        static const float sp[4] = {0.55f, 0.55f, 0.58f, 1};
        gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
        gfxMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 38);
        worldShaderDetail(texGet("steel"), 6);
    } else skinOn();
    gfxMeshDraw(handList[id]);
    worldShaderDetail(0, 0);
}

/* steel reflection on the weapons (also on wood and leather, fainter
 * because their diffuse color is dark) */
static void metalSpec(void) {
    static const float sp[4] = {0.38f, 0.38f, 0.40f, 1};
    gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
    gfxMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 42);
}

static void gloveOff(void) {
    static const float z[4] = {0, 0, 0, 1};
    gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, z);
}

/* hero's arm or forearm (hero.obj): in the file it goes straight down
 * from top; here it goes from a towards b, never stretching. x: +X side */
static void limb(const char *part, P3 a, P3 b, P3 x, P3 top) {
    P3 Y = nrm3(sub3(a, b)), X = nrm3(sub3(x, mul3(Y, dot3(x, Y)))), Z = crs3(X, Y);
    GLfloat m[16] = {X.x, X.y, X.z, 0, Y.x, Y.y, Y.z, 0, Z.x, Z.y, Z.z, 0, a.x, a.y, a.z, 1};
    gfxPushMatrix();
    gfxMultMatrixf(m);
    gfxTranslatef(-top.x, -top.y, -top.z);
    modelPart(weaponModel(3), part);
    gfxPopMatrix();
}

/* arm bones as in tools/gen_hero_model.py (UPARM, FOREARM) */
#define UPARM 0.34f
#define FOREARM 0.27f
/* shoulders in eye space, [0] right [1] left: the true ones relative to the
 * eyes; the reflection replaces them with those of the mirrored body */
static const P3 SHOULDER[2] = {{0.22f, -0.30f, 0.14f}, {-0.22f, -0.30f, 0.14f}};
static P3 shoulderE[2];
static int armFP;                             /* first person: the shoulder is out of view */
static float leftFree;                        /* 1 = the left hand has left the weapon: in the reflection it adapts to the arm */

/* hand (wrist w, knuckle axis x, back towards d) and arm. In the reflection
 * the elbow sits where the two bones put it, on the HARM[id] side; in first
 * person the wrist rules: forearm straight along HARM[id], then towards the shoulder */
static void armLimbs(int id, P3 w, P3 x, P3 d, P3 s, P3 e, int left);
static void armAt(P3 w, P3 x, P3 d, int id, int left) {
    P3 l = HARM[id];
    x = nrm3(x);
    d = nrm3(sub3(d, mul3(x, dot3(d, x))));
    P3 f = left ? crs3(x, d) : crs3(d, x);
    P3 pole = add3(add3(mul3(x, l.x), mul3(f, l.y)), mul3(d, l.z));
    GLfloat m[16];
    gfxGetFloatv(GL_MODELVIEW_MATRIX, m);                         /* rotations and mirror only: the inverse is the transpose */
    P3 q = sub3(shoulderE[left], v3(m[12], m[13], m[14]));
    P3 s = v3(m[0] * q.x + m[1] * q.y + m[2] * q.z, m[4] * q.x + m[5] * q.y + m[6] * q.z, m[8] * q.x + m[9] * q.y + m[10] * q.z);
    P3 ws = sub3(s, w), u = nrm3(ws);
    float loose = left && !armFP ? leftFree : 0, far = sqrtf(dot3(ws, ws)) - 0.97f * (UPARM + FOREARM);
    if (far > 0) {                                               /* free hand: stays within reach */
        w = add3(w, mul3(u, far * loose));
        ws = sub3(s, w);
    }
    float D = fmaxf(0.10f, fminf(0.985f * (UPARM + FOREARM), sqrtf(dot3(ws, ws))));
    s = add3(w, mul3(u, D));                                     /* too far: follows the shoulder, the arm is not stretched */
    float c = (D * D + FOREARM * FOREARM - UPARM * UPARM) / (2 * D);
    P3 side = nrm3(sub3(pole, mul3(u, dot3(pole, u))));
    P3 e = add3(w, add3(mul3(u, c), mul3(side, sqrtf(fmaxf(0, FOREARM * FOREARM - c * c)))));
    if (armFP) {
        e = add3(w, mul3(nrm3(pole), FOREARM));
        s = add3(e, mul3(nrm3(sub3(add3(w, ws), e)), UPARM));
    }
    pole = nrm3(pole);
    P3 fd = nrm3(sub3(e, w)), ax = crs3(pole, fd);
    float turn = (acosf(fmaxf(-1, fminf(1, dot3(pole, fd)))) - 28 / DEG) * loose;
    if (turn > 0) {                                              /* free hand: follows the forearm, the wrist does not break */
        x = rot3(x, nrm3(ax), turn);
        d = rot3(d, nrm3(ax), turn);
    }
    armLimbs(id, w, x, d, s, e, left);
}

/* hand and the two arm bones, shoulder s, elbow e, wrist w */
static void armLimbs(int id, P3 w, P3 x, P3 d, P3 s, P3 e, int left) {
    handAt(id, w, x, d, left);
    float sx = left ? -0.22f : 0.22f;
    P3 rx = left ? mul3(d, -1) : d;
    if (left) skinOn();                                          /* bare on the left; on the right the sleeve, which goes into the gauntlet */
    else gloveOff();
    limb(left ? "forearmL" : "sleeveR", e, w, rx, v3(sx, 1.16f, 0.04f));
    limb(left ? "uparmL" : "uparmR", add3(s, mul3(nrm3(sub3(e, s)), 0.04f)), e, rx, v3(sx, 1.50f, 0.04f));   /* 4 cm past the elbow: closes the joint, the shoulder is out of view */
    worldShaderDetail(0, 0);
    gloveOff();
}

/* hand closed on a handle: center c, axis a, back towards d */
static void arm(P3 c, P3 a, P3 d, int id, int left) {
    P3 x, w = gripWrist(c, a, d, HRH[id], left, HTILT[id], &x);
    armAt(w, x, d, id, left);
}

/* ---- pistol grip -------------------------------------------------------
 * Coordinates in the grip frame: (0,0.02,0) + rotX(-12) from the pistol
 * frame. Grip: x ±0.017, y -0.096..0.016, z -0.014..0.036
 * (front = -z). Trigger at about (0,0.01,-0.046). */
static void handR(int id) {                  /* right: grips, index on the trigger (H_PISF: pulling), thumb on the side */
    P3 c = v3(0, -0.022f, 0.012f), a = v3(0, -1, 0), d = v3(0.86f, 0, 0.51f);
    arm(c, a, d, id, 0);
}

static void handL(void) {                    /* left: wraps the right, thumb forward */
    P3 c = v3(0.002f, -0.042f, 0.004f), a = v3(0, -1, 0), d = v3(-0.86f, 0, 0.51f);   /* lower: the thenar does not climb over the right */
    arm(c, a, d, H_PISL, 1);
}

/* loading left: the cartridge between the fingers has its center at the origin and
 * points towards -Z; the back of the hand faces the player, the wrist is bottom left */
static void handLoad(void) {
    P3 x = v3(-0.5f, 0.866f, 0), f = v3(0.866f, 0.5f, 0), d = v3(0, 0, 1);
    armAt(add3(add3(mul3(x, 0.026f), mul3(f, -0.104f)), mul3(d, 0.080f)), x, d, H_LOAD, 1);
}

static void gripFrame(void) { gfxTranslatef(0, 0.02f, 0); gfxRotatef(-12, 1, 0, 0); }

static void flash(float x, float y, float z, float s) {
    if (flashT <= 0) return;
    gfxDisable(GL_LIGHTING);
    worldShaderUnlit(2);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);
    gfxDepthMask(GL_FALSE);
    float a = flashT / 0.08f, r = s * (0.8f + rndf() * 0.5f);
    gfxBegin(GL_TRIANGLE_FAN);
    gfxColor4f(1, 0.95f, 0.7f, a);
    gfxVertex3f(x, y, z);
    for (int k = 0; k <= 10; k++) {
        float an = k * 0.6283f + rndf() * 0.3f, rr = (k & 1) ? r : r * 0.4f;
        gfxColor4f(1, 0.6f, 0.2f, 0);
        gfxVertex3f(x + cosf(an) * rr, y + sinf(an) * rr, z - rndf() * s);
    }
    gfxEnd();
    gfxDepthMask(GL_TRUE);
    gfxDisable(GL_BLEND);
    gfxEnable(GL_LIGHTING);
    worldShaderUnlit(0);
}

/* smooth ramp 0→1 between a and b */
static float ss(float a, float b, float t) {
    float x = (t - a) / (b - a);
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * (3 - 2 * x);
}

/* The weapons are external models: assets/models/weapons/w_*.obj (+ .mtl), exported by
 * tools/gen_weapons_blend.py from weapons.blend. Here only the
 * named parts move around their pivots. */

/* Colt cartridge (also in hand during reload): x,y,z = center */
static void pistolRound(float x, float y, float z) {
    gfxPushMatrix(); gfxTranslatef(x, y, z);
    modelPart(weaponModel(1), "round");
    gfxPopMatrix();
}

static void shell(float x, float y, float z) {             /* red cartridge, brass base */
    gfxPushMatrix(); gfxTranslatef(x, y, z);
    modelPart(weaponModel(2), "shell");
    gfxPopMatrix();
}

/* old steel: dull reflections (grey level of the specular, shininess) */
static void oldSteel(float k, float shin) {
    const float sp[4] = {k, k - 0.01f, k - 0.02f, 1};
    gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
    gfxMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shin);
}

/* single-action Colt, old and rusty. cylA = cylinder rotation
 * (degrees, 60 per shot), hamA = hammer (0 cocked, -38 down),
 * gate = loading gate 0 closed .. 1 open */
static void pistol(float cylA, float hamA, float gate, float pull) {
    Model *m = weaponModel(1);
    oldSteel(0.20f, 22);
    worldShaderDetail(texGet("gun_rust"), 9);                 /* one pattern every ~11 cm */
    worldShaderEnv(0.55f);
    modelPart(m, "frame");
    gfxPushMatrix(); gfxTranslatef(0, 0.0315f, -0.0225f); gfxRotatef(-35 * pull, 1, 0, 0);
    modelPart(m, "trigger"); gfxPopMatrix();
    gfxPushMatrix(); gfxTranslatef(0, 0.064f, -0.0335f); gfxRotatef(cylA, 0, 0, 1);
    modelPart(m, "cylinder"); gfxPopMatrix();
    gfxPushMatrix(); gfxTranslatef(0, 0.056f, 0.004f); gfxRotatef(hamA, 1, 0, 0);
    modelPart(m, "hammer"); gfxPopMatrix();
    gfxPushMatrix(); gfxTranslatef(0.0165f, 0.055f, -0.006f); gfxRotatef(-75 * gate, 0, 0, 1);
    modelPart(m, "gate"); gfxPopMatrix();
    worldShaderDetail(texGet("old_wood"), 12);
    worldShaderEnv(0.22f);                                    /* oiled walnut */
    modelPart(m, "grip");
    worldShaderDetail(0, 0);
    worldShaderEnv(0);
}

/* break-action double barrel. open 0..1, shellsIn = visible cartridges */
/* wood with grain along Z (stock, forend) instead of along Y */
static void woodAlongZ(int on) {
    gfxMatrixMode(GL_TEXTURE);
    gfxLoadIdentity();
    if (on) gfxRotatef(90, 1, 0, 0);
    gfxMatrixMode(GL_MODELVIEW);
}


static void shotgun(float open, int shellsIn) {
    Model *m = weaponModel(2);
    oldSteel(0.22f, 26);
    worldShaderDetail(texGet("gun_rust"), 8);
    worldShaderEnv(0.55f);
    modelPart(m, "receiver");
    worldShaderDetail(texGet("old_wood"), 7);
    worldShaderEnv(0.22f);
    woodAlongZ(1);
    modelPart(m, "stock");
    gfxPushMatrix();                                              /* barrels + forend on the hinge */
    gfxTranslatef(0, 0.05f, -0.075f);
    gfxRotatef(-38 * open, 1, 0, 0);
    gfxTranslatef(0, -0.05f, 0.075f);
    modelPart(m, "forend");
    woodAlongZ(0);
    worldShaderDetail(texGet("gun_rust"), 6);
    worldShaderEnv(0.55f);
    modelPart(m, "barrels");
    worldShaderDetail(0, 0);
    metalSpec();
    if (open > 0.3f && shellsIn >= 1) modelPart(m, "rimL");
    if (open > 0.3f && shellsIn >= 2) modelPart(m, "rimR");
    worldShaderEnv(0);
    gfxPopMatrix();
}

static void axe(void) {
    Model *m = weaponModel(0);
    oldSteel(0.22f, 26);
    worldShaderDetail(texGet("gun_rust"), 7);
    worldShaderEnv(0.45f);
    modelPart(m, "head");
    worldShaderDetail(texGet("old_wood"), 7);
    worldShaderEnv(0.12f);
    modelPart(m, "handle");
    worldShaderDetail(0, 0);
    worldShaderEnv(0.5f);                                     /* still wet */
    modelPart(m, "blood");
    worldShaderEnv(0);
}

/* collectible weapon in the forest: floating, spinning, spectral halo on the ground */
void drawWeaponPickup(int w, float x, float y, float z, float t) {
    float g = groundH(x, z);
    gfxDisable(GL_TEXTURE_2D);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);
    gfxDepthMask(GL_FALSE);
    gfxShadeModel(GL_SMOOTH);
    float pu = 0.5f + 0.2f * sinf(t * 3);
    gfxBegin(GL_TRIANGLE_FAN);                                    /* halo */
    gfxColor4f(0.3f, 1.0f, 0.6f, 0.35f * pu);
    gfxVertex3f(x, g + 0.04f, z);
    gfxColor4f(0.3f, 1.0f, 0.6f, 0);
    for (int k = 0; k <= 16; k++) gfxVertex3f(x + cosf(k * 0.3927f) * 0.9f, g + 0.04f, z + sinf(k * 0.3927f) * 0.9f);
    gfxEnd();
    gfxDepthMask(GL_TRUE);
    gfxDisable(GL_BLEND);

    gfxEnable(GL_LIGHTING);
    gfxEnable(GL_COLOR_MATERIAL);
    gfxEnable(GL_NORMALIZE);
    worldShaderBegin(2);
    gfxPushMatrix();
    gfxTranslatef(x, y + 0.25f, z);
    gfxRotatef(t * 60, 0, 1, 0);
    gfxRotatef(10 * sinf(t * 1.7f), 0, 0, 1);
    gfxScalef(1.5f, 1.5f, 1.5f);
    if (w == 1) { gfxTranslatef(0, 0, 0.09f); pistol(0, 0, 0, 0); }
    else if (w == 2) { gfxTranslatef(0, -0.05f, 0.3f); shotgun(0, 0); }
    else { gfxTranslatef(0, -0.2f, 0.1f); axe(); }
    gfxPopMatrix();
    worldShaderEnd();
    gloveOff();                                                  /* no reflections on the rest of the world */
    gfxDisable(GL_COLOR_MATERIAL);
    gfxDisable(GL_LIGHTING);
    gfxShadeModel(GL_FLAT);
    gfxEnable(GL_TEXTURE_2D);
}

/* axis of the axe handle (like handle_z in tools/gen_weapons_blend.py) */
static float axeZ(float y) { return 0.02f - 0.14f * (y + 0.08f) + 0.010f * sinf(3.14159f * (y + 0.08f) / 0.56f); }

/* spring recoil, updated by drawViewModel */
static float kp, kv;

/* lower / draw the weapon: 0 in hand, 1 down */
static float weaponDown(void) { return wState == WS_DOWN ? ss(0, 0.22f, weaponT) : wState == WS_UP ? 1 - ss(0, 0.3f, weaponT) : 0; }

/* weapon, hands and animation of the current state (shot, reload, swing):
 * the same in first person and in the reflection */
static int leftOwn;                          /* headset: the left hand is the controller's, not the weapon's */
static void weaponAnim(void) {
    float t = weaponT;
    if (curWeapon == 0) {
        /* axe: wind back, fast swing, slow recovery */
        float wA = 0, rA = 0, sx = 0;
        if (wState == WS_SWING) {
            wA = 35 * ss(0, 0.13f, t) - 60 * ss(0.13f, 0.22f, t) + 25 * ss(0.3f, 0.55f, t);
            rA = 20 * ss(0, 0.13f, t) - 35 * ss(0.13f, 0.22f, t) + 15 * ss(0.3f, 0.55f, t);
            sx = -0.12f * (ss(0.13f, 0.22f, t) - ss(0.3f, 0.55f, t));
        }
        gfxTranslatef(0.06f + sx, -0.10f - sx * 0.6f, 0.0f);
        gfxRotatef(-28, 1, 0, 0);
        gfxRotatef(10, 0, 0, 1);
        /* the swing rotates forearm + axe around the elbow, not the camera */
        gfxTranslatef(0.16f, -0.36f, 0.20f);
        gfxRotatef(wA, 1, 0, 0);
        gfxRotatef(rA, 0, 0, 1);
        gfxTranslatef(-0.16f, 0.36f, -0.20f);
        axe();
        arm(v3(0, 0.02f, axeZ(0.02f)), v3(0, -1, 0.14f), v3(1, 0, 0.35f), H_AXE, 0);   /* on the handle wrap */
    } else if (curWeapon == 1) {
        /* Colt: the hammer drops on firing and is recocked, turning the
         * cylinder; reload through the gate, one cartridge at a time */
        int fired = MAG_PISTOL - magAmmo[1];
        float cylA = fired * 60.0f, hamA = 0, gate = 0, tilt = 0, sup = 0, ld = 0, ins = 0, rz = 0;
        int roundIn = 0;
        float pull = wState == WS_FIRE ? 1 - ss(0.12f, 0.22f, t) : 0;   /* held back, then let go */
        if (wState == WS_FIRE) {
            float ck = ss(0.10f, 0.24f, t);
            hamA = -38 * (1 - ck);
            cylA = (fired - 1 + ck) * 60.0f;
        }
        if (wState == WS_RELOAD) {
            tilt = ss(0, 0.15f, t) - ss(1.4f, 1.6f, t);
            hamA = -12 * (ss(0.05f, 0.15f, t) - ss(1.4f, 1.5f, t));       /* half cock */
            gate = ss(0.12f, 0.22f, t) - ss(1.35f, 1.45f, t);
            cylA = fired * 60.0f + ss(0.3f, 1.3f, t) * (360.0f - fired * 60.0f);
            /* the left hand lets go, goes down for cartridges and comes back up
             * to the gate; the pose change happens out of view */
            sup = ss(0.02f, 0.18f, t) - ss(1.42f, 1.58f, t);
            ld = ss(0.18f, 0.35f, t) - ss(1.27f, 1.42f, t);
            roundIn = t < 0.35f;
            if (t >= 0.35f && t < 1.3f) {                                   /* three pushes into the gate */
                float ph = fmodf((t - 0.35f) / 0.95f * 3, 1);
                ins = 0.5f - 0.5f * cosf(ph * 6.2831853f);
                roundIn = ph < 0.5f || (ph > 0.8f && t < 1.0f);             /* entry: the hand comes back empty, then the next one */
                rz = ph < 0.5f ? -0.031f * ss(0.75f, 1, ins)                /* the thumb pushes it home */
                               : 0.016f * (1 - ss(0.8f, 1, ph));            /* the next one comes out of the palm */
            }
        }
        gfxTranslatef(-0.03f, 0.02f + tilt * 0.03f, -0.01f);           /* grip visible above the HUD */
        gfxRotatef(kp * 6, 1, 0, 0);
        gfxRotatef(32, 0, 1, 0);                                       /* shows the left side: trigger and index */
        gfxRotatef(tilt * 42, 0, 1, 0);                                /* when reloading shows the gate, on the right */
        gfxRotatef(tilt * 28, 0, 0, 1);                                /* turns the pistol */
        pistol(cylA, hamA, gate, pull);
        flash(0, 0.078f, -0.262f, 0.09f);
        gfxPushMatrix(); gripFrame(); handR(pull > 0.5f ? H_PISF : H_PISR); gfxPopMatrix();
        leftFree = fminf(1, fmaxf(sup * 4, weaponDown() * 4));
        gfxPushMatrix();
        if (ld > 0) {
            gfxTranslatef(0.0125f - 0.06f * (1 - ld), 0.0576f - 0.24f * (1 - ld), 0.045f * (1 - ins) + 0.05f * (1 - ld));
            if (roundIn) pistolRound(0, 0, rz);
            if (!leftOwn) handLoad();
        } else if (!armFP) {                                        /* first person: one-handed, the left shows only to reload */
            gfxTranslatef(-0.05f * sup, -0.22f * sup, 0.04f * sup);
            gripFrame();
            handL();
        }
        gfxPopMatrix();
    } else {
        /* shotgun */
        float open = 0, away = 0;
        int shellsIn = magAmmo[2];
        if (wState == WS_RELOAD) {
            open = ss(0.05f, 0.25f, t) - ss(1.42f, 1.52f, t);
            away = ss(0.5f, 0.65f, t) - ss(1.25f, 1.4f, t);
            shellsIn = t < 0.35f ? 2 : t < 0.9f ? magAmmo[2] : t < 1.15f ? magAmmo[2] + 1 : 2;
            if (shellsIn > 2) shellsIn = 2;
        }
        gfxTranslatef(-0.06f, -0.055f + open * 0.04f, 0.0f);
        gfxRotatef(kp * 8 + open * 14, 1, 0, 0);
        gfxRotatef(4 - open * 8, 0, 1, 0);
        gfxRotatef(open * 12, 0, 0, 1);
        shotgun(open, shellsIn);
        flash(0, 0.07f, -0.76f, 0.14f);
        if (wState == WS_RELOAD && t > 0.35f && t < 0.95f) {          /* spent shells ejected */
            float e = t - 0.35f;
            for (int s = -1; s <= 1; s += 2) {
                gfxPushMatrix();
                gfxTranslatef(s * 0.02f + s * e * 0.05f, 0.08f + 0.9f * e - 4.9f * e * e, -0.06f + 0.5f * e);
                gfxRotatef(e * 900, 1, 0, 0);
                shell(0, 0, 0.03f);
                gfxPopMatrix();
            }
        }
        arm(v3(0, 0.049f, 0.11f), v3(0, -0.15f, 1), v3(0.82f, -0.57f, 0), H_STOCK, 0);   /* neck of the stock, index inside the trigger guard */
        /* left hand: holds the forend, fetches cartridges, slides them in */
        float ins = ss(0.7f, 0.85f, t) - ss(1.2f, 1.3f, t);
        if (wState != WS_RELOAD) ins = 0;
        float hx = 0, hy = 0.0f, hz = -0.27f;
        if (wState == WS_RELOAD) {
            hx = -0.08f * away; hy = -0.25f * away * (1 - ins) + ins * 0.08f;
            hz = -0.27f + away * 0.2f + ins * 0.1f;
        }
        gfxPushMatrix();
        gfxTranslatef(hx, hy, hz);
        if (ins > 0.3f) shell(0.02f, 0.03f, 0.02f);
        leftFree = fminf(1, fmaxf(away * 2, weaponDown() * 4));
        if (!leftOwn) arm(v3(0, 0.044f, 0), v3(0, 0, 1), v3(-0.4f, -1, 0), H_FORE, 1);   /* forend */
        gfxPopMatrix();
    }
}

/* walking POSTURE, the same in first person and in the reflection. The legs
 * follow bobT (left forward at 0, standing at pi/2): the pelvis turns with
 * the advancing leg, torso and arms the opposite way. The torso also
 * leans with the slope and with the thrust computed by physics.c.
 * Degrees: lean forward, roll to the right, twist and hipTwist to the left. */
static struct {
    float amp, run, air, load;                /* step amplitude, sprint, airborne, reload: about 0..1 */
    float fwd;                                /* step direction: 1 forward, 0 sideways, -1 backward */
    float push, side, climb, bank;            /* thrust forward and right (degrees), slope forward and right (rad) */
    float lean, roll, twist, hipTwist, hipRoll, hipX;
} gp;

static void gaitPose(void) {
    static Uint32 last;
    Uint32 now = SDL_GetTicks();
    if (now == last) return;                  /* once per frame, even with the reflection */
    float dt = last ? fminf(0.05f, (now - last) / 1000.0f) : 0.016f, k = fminf(1, dt * 8);
    last = now;
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw), rx = cosf(playerYaw), rz = -sinf(playerYaw);
    float v = (playerBody.vx * fx + playerBody.vz * fz) / 5.4f;
    int still = jumpY > 0 || playerBody.y - groundH(playerX, playerZ) > 0.1f;             /* airborne or on a boulder the slope does not count */
    float gf = still ? 0 : atanf((groundH(playerX + fx * 0.4f, playerZ + fz * 0.4f) - groundH(playerX - fx * 0.4f, playerZ - fz * 0.4f)) / 0.8f);
    float gs = still ? 0 : atanf((groundH(playerX + rx * 0.4f, playerZ + rz * 0.4f) - groundH(playerX - rx * 0.4f, playerZ - rz * 0.4f)) / 0.8f);
    gp.air += ((jumpY > 0 ? 1.0f : 0.0f) - gp.air) * fminf(1, dt * 12);
    gp.amp += (fminf(1.25f, speedNow / 5.4f) * (jumpY > 0 ? 0 : 1) - gp.amp) * k;
    gp.run += ((sprinting ? 1.0f : 0.0f) - gp.run) * k;
    gp.load += ((wState == WS_RELOAD ? 1.0f : 0.0f) - gp.load) * k;
    gp.push += ((playerBody.tx * fx + playerBody.tz * fz) * 0.5f * DEG - gp.push) * k;
    gp.side += ((playerBody.tx * rx + playerBody.tz * rz) * 0.6f * DEG - gp.side) * k;
    gp.climb += (gf - gp.climb) * fminf(1, dt * 5);
    gp.bank += (gs - gp.bank) * fminf(1, dt * 5);

    if (speedNow > 0.3f) gp.fwd += (v * 5.4f / speedNow - gp.fwd) * k;  /* the feet go where the body goes: arms and torso the opposite */
    float c = cosf(bobT) * gp.fwd, n = sinf(bobT), a = gp.amp, breathe = sinf(now / 900.0f) * (2 - stamina);
    gp.lean = gp.push + 3 * fmaxf(-1, fminf(1, v)) + 6 * gp.run + gp.climb * DEG * 0.5f;
    gp.lean = fmaxf(-10, fminf(20, gp.lean)) + 3.0f * a * cosf(2 * bobT) + 0.6f * breathe;   /* step beyond the limit: downhill the torso does not lock */
    gp.roll = fmaxf(-8, fminf(8, gp.side + gp.bank * DEG * 0.3f)) - 5.0f * a * n;      /* towards the supporting leg */
    gp.twist = 15 * a * c;
    gp.hipTwist = -6 * a * c;
    gp.hipRoll = gp.bank * DEG * 0.3f - 3 * a * n;
    gp.hipX = -0.02f * a * n;
}

/* looking straight ahead the torso is out of view: you feel it through the head, which
 * follows its weight and lean on a small scale. Roll and shift only: aim does not change */
void headSway(void) {
    gaitPose();
    float n = gp.amp * sinf(bobT);
    gfxRotatef(fmaxf(-2, fminf(2, gp.bank * DEG * 0.08f)) - 1.0f * n, 0, 0, 1);
    gfxTranslatef(0.018f * n, 0, 0);
}

/* weapon and hands follow the gait: sideways with the weight, back and forth with the
 * torso, and they lag behind when you start, brake, jump or land */
static void armSway(void) {
    float c = cosf(bobT) * gp.fwd, n = sinf(bobT), a = gp.amp * (1 + 0.4f * gp.run) * (1 - 0.5f * gp.load), one = curWeapon == 0 ? 1.7f : 1.4f;   /* the axe is in one hand only */
    static float lift;
    static Uint32 last;
    Uint32 now = SDL_GetTicks();
    if (now != last) { lift += (fmaxf(-5, fminf(5, playerBody.ground ? 0 : playerBody.vy)) - lift) * fminf(1, (now - last) / 1000.0f * 10); last = now; }
    gfxTranslatef(-0.042f * a * n + gp.side * -0.002f, -0.026f * a * (1 - n * n) - 0.006f * lift, 0.030f * a * one * c + gp.push * 0.003f);
    gfxTranslatef(0.04f * limpDip, -0.08f * limpDip, 0);     /* limp: the hands drop with you */
    gfxRotatef(2.2f * a * one * cosf(2 * bobT) - lift, 1, 0, 0);
    gfxRotatef(3.0f * a * one * c, 0, 1, 0);
    gfxRotatef(4.0f * a * n - gp.side * 0.5f, 0, 0, 1);
}

/* world point → hand space (identity = camera). The screen is the
 * same as the world's even though the hands' field of view is narrower (vmScale) */
#define BITE_AT 0.31f                        /* from elbow to bite: past the wrist, inside the iron gauntlet */
#define NECK_R 0.17f                     /* from the neck center to the fur: where the palm rests */
static float vmScale = 0.8144f;          /* tan of the hands' angle / tan of the world's */
static P3 toView(const float p[3]) {
    float dx = p[0] - playerX, dy = p[1] - camY, dz = p[2] - playerZ;
    float cy = cosf(playerYaw), sy = sinf(playerYaw), pa = pitch - viewKick, cp = cosf(pa), sp = sinf(pa);
    float r = viewRoll / DEG, cr = cosf(r), sr = sinf(r);
    float x1 = dx * cy - dz * sy, z1 = dx * sy + dz * cy;
    float y2 = dy * cp - z1 * sp, z2 = dy * sp + z1 * cp;
    return v3((x1 * cr - y2 * sr) * vmScale, (x1 * sr + y2 * cr) * vmScale, z2);
}

/* elbow of the two-bone arm from shoulder s to wrist w, bent towards hint */
static P3 elbowIK(P3 s, P3 w, P3 hint) {
    P3 ws = sub3(s, w);
    float D = sqrtf(dot3(ws, ws));
    P3 u = mul3(ws, 1 / D);
    float c = (D * D + FOREARM * FOREARM - UPARM * UPARM) / (2 * D);
    P3 side = nrm3(sub3(hint, mul3(u, dot3(hint, u))));
    return add3(w, add3(mul3(u, c), mul3(side, sqrtf(fmaxf(0, FOREARM * FOREARM - c * c)))));
}

/* hand frame with the wrist attached to the forearm: a = wrist to elbow, q = where the wrist bends. In hand
 * coordinates the forearm leaves along HARM[id] (fingers y, back z): the FENDR hand at -0.5 from the fingers (fingers at 120° from a) */
static void handFrame(int id, P3 a, P3 q, P3 *f, P3 *d) {
    float hy = HARM[id].y, hz = HARM[id].z, n = sqrtf(hy * hy + hz * hz);
    hy /= n; hz /= n;
    a = nrm3(a);
    q = nrm3(sub3(q, mul3(a, dot3(q, a))));
    *f = add3(mul3(a, hy), mul3(q, hz));
    *d = add3(mul3(a, hz), mul3(q, -hy));
}

/* hand on the ground: wrist w, fingers towards f, elbow towards hint. The wrist always stays within the shoulder's reach:
 * the arm is a whole shoulder-elbow-wrist chain, never detached from the body */
static void fendHand(int l, P3 w, P3 f, P3 hint, int id) {
    P3 s = shoulderE[l], ws = sub3(w, s);
    float D = sqrtf(dot3(ws, ws)), reach = 0.97f * (UPARM + FOREARM);
    if (D > reach) w = add3(s, mul3(ws, reach / D));
    P3 e = elbowIK(s, w, hint), d;
    handFrame(id, sub3(e, w), f, &f, &d);                          /* wrist attached to the forearm, fingers towards f */
    armLimbs(id, w, l ? crs3(d, f) : crs3(f, d), d, s, e, l);
}

/* inverse of toView for a vector: hand space → world */
static void fromViewDir(P3 d, float out[3]) {
    float cy = cosf(playerYaw), sy = sinf(playerYaw), pa = pitch - viewKick, cp = cosf(pa), sp = sinf(pa);
    float r = viewRoll / DEG, cr = cosf(r), sr = sinf(r);
    float x3 = d.x / vmScale, y3 = d.y / vmScale;
    float x1 = x3 * cr + y3 * sr, y2 = -x3 * sr + y3 * cr;
    float dy = y2 * cp + d.z * sp, z1 = -y2 * sp + d.z * cp;
    out[0] = x1 * cy + z1 * sy; out[1] = dy; out[2] = -x1 * sy + z1 * cy;
}

float heldPull[3];
const Mon *pullMon;

/* right: elbow bent inwards, the forearm cuts in front of you and the dog bites it 22 cm from the elbow,
 * near the wrist, the fist stays beyond the muzzle. The bones have true length (UPARM, FOREARM) and start at the true shoulder:
 * the dog comes within reach (heldPull), the arm does not stretch. wr, fr: wrist and fingers at rest, g: 0..1 towards defense */
static void fendBite(P3 mouth, P3 near, float bt, float g, P3 wr, P3 fr, P3 fd0) {
    P3 s = shoulderE[0], v = sub3(mouth, s), vh = nrm3(v);
    float vl = sqrtf(dot3(v, v)), ca = fmaxf(-1, fminf(1, (vl * vl + BITE_AT * BITE_AT - UPARM * UPARM) / (2 * BITE_AT * vl)));
    P3 pp = nrm3(sub3(fd0, mul3(vh, dot3(fd0, vh))));              /* the elbow sits bottom right, the forearm goes to the left */
    P3 fd = add3(mul3(vh, ca), mul3(pp, sqrtf(1 - ca * ca)));      /* elbow at UPARM from the shoulder, mouth 22 cm from the elbow */
    P3 e = sub3(mouth, mul3(fd, BITE_AT));
    e = add3(e, add3(mul3(near, 0.05f * bt), v3(0, 0.04f * bt, 0)));   /* the bite shakes it */
    P3 w = add3(e, mul3(fd, FOREARM));
    P3 er = elbowIK(s, wr, v3(0.8f, -0.7f, 0.3f)), ar = nrm3(sub3(er, wr));
    P3 fb, db, fr_, dr;
    handFrame(H_FENDR, mul3(fd, -1), v3(0, 1, 0), &fb, &db);                 /* wrist bent up: fingers look upwards, the fist above the forearm */
    handFrame(H_FENDR, ar, fr, &fr_, &dr);
    P3 f = nrm3(lerp3(fr_, fb, g)), d = nrm3(lerp3(dr, db, g));
    d = nrm3(sub3(d, mul3(f, dot3(d, f))));
    armLimbs(H_FENDR, lerp3(wr, w, g), crs3(f, d), d, s, lerp3(er, e, g), 0);
}

/* on the ground with the dog on top. Right (steel gauntlet): arm bent in front of the face, the dog bites into it;
 * each bite shakes it backwards. Left: palm on the neck, pushes the dog back; each yank (attack)
 * extends the arm, the last one hurls the dog. The dog shakes itself (monHeld) and the hands follow.
 * With no dog the hands stay raised */
static P3 ELBOW_AT = {0.17f, -0.12f, -0.30f};  /* right elbow, on the ground with the dog: inside the screen, bottom right */
static P3 PUSH_F = {0.5f, 0.9f, -0.2f};    /* left palm (PALM_AT, on the head): fingers */
static P3 GUARD_SIDE = {-0.25f, 0, 0};   /* the guard beside the head, on the left: not over the iron gauntlet */
#define GUARD_AT 0.33f                       /* left fist on guard: 33 cm from the shoulder, elbow well bent */
static float ELBOW_L[2] = {-0.90f, -0.60f};   /* left elbow on the ground, on screen (NDC): bottom left, always in view */
#define BITE_SIDE 0.12f                      /* the bite is on the left side of the jaws: the fist sticks out past the muzzle */
#define MOUTH_MIN 0.27f                      /* the mouth never closer to the eyes: the muzzle would cross the near plane */
float pinElev = 24;                          /* lying with the dog on top: minimum view degrees towards the mouth (game.c too) */
static float grab, bite;                     /* 0 = hands raised, 1 = arms on the dog; bite: right only, while the dog is biting */
static P3 palm, palmN = {0, 0, 1}, PALM_AT = {0.09f, 0.05f, 0.05f}, neck, mouth, across = {-1, 0.35f, -0.25f}, armFd = {-1, 0, 0}, shakeV;   /* last neck and last mouth, in hand space */

/* the dog on top of you: where neck and mouth are, the shoulders, and how far to bring the dog within reach (heldPull).
 * Must be called before drawing the world: the drawn dog and the hands use the same heldPull, even while you fall */
/* lying you look along your body: the shoulders are below the eyes, at their height; further forward the arm
 * tube would cross the near plane inside the screen. Needed by fendTrack and fendArms (drawViewModel stands them up again) */
static void lieShoulders(float k) {
    for (int i = 0; i < 2; i++) shoulderE[i] = lerp3(shoulderE[i], v3(i ? -0.20f : 0.20f, -0.28f, 0.0f), k);
}

void fendTrack(void) {
    if (state != ST_PLAY) return;
    static Uint32 last;
    static P3 mouth0;
    Uint32 now = SDL_GetTicks();
    float dt = last ? fminf(0.05f, (now - last) / 1000.0f) : 0.016f;
    last = now;
    Mon *dg = heldDog();
    if (dg) {
        float n[3], mo[3], so[3];
        dogNeck(dg, n);
        dogMouth(dg, mo);
        monHeld(dg, so);
        P3 m0 = toView(mo);
        for (int i = 0; i < 3; i++) { n[i] += so[i]; mo[i] += so[i]; }
        mouth0 = toView(mo);
        shakeV = sub3(mouth0, m0);                              /* the shake, in hand space: the elbow follows it */
        float sd[3];
        dogMouthSide(dg, sd);                                   /* across the muzzle, with the head shaking: the bitten forearm follows it */
        for (int i = 0; i < 3; i++) sd[i] += so[i];
        across = nrm3(sub3(toView(sd), mouth0));
        if (across.x > 0) across = mul3(across, -1);                                /* from the elbow, on the right, to the fist, on the left */
        float lift = fmaxf(0, camY + tanf(pinElev / DEG) * hypotf(mo[0] - playerX, mo[2] - playerZ) - mo[1]);  /* you are lying and the dog is on you: the mouth above the eyes, even if the dog is downhill */
        n[1] += lift; mo[1] += lift;
        neck = toView(n);
        mouth = toView(mo);
        float hc[3], pa[2][3];                                  /* the left hand: on the side of the head you see on the left */
        dogPt(dg, 0, 0, 0, hc);
        for (int j = 0; j < 2; j++) dogPt(dg, j ? -PALM_AT.x : PALM_AT.x, PALM_AT.y, PALM_AT.z, pa[j]);
        for (int i = 0; i < 3; i++) { hc[i] += so[i]; pa[0][i] += so[i]; pa[1][i] += so[i]; }
        P3 p0 = toView(pa[0]), p1 = toView(pa[1]);
        palm = p0.x < p1.x ? p0 : p1;
        palmN = nrm3(sub3(palm, toView(hc)));
    }
    int hold = dg || shoveT > 0;
    grab += ((hold ? 1.0f : 0.0f) - grab) * fminf(1, dt * (hold ? 14 : 4));
    bite += ((dg ? 1.0f : 0.0f) - bite) * fminf(1, dt * (dg ? 14 : 6));   /* dog thrown off, the fist comes straight back down */
    float k = ss(0.1f, 1, fendK), g = ss(0, 1, grab);
    lieShoulders(k);
    if (dg) {                                /* the dog comes within reach of the right arm, its mouth at least MOUTH_MIN from the eyes */
        /* the right arm leads: elbow bottom right, forearm across at 90° from the humerus;
         * the dog is brought with its mouth on the forearm, 22 cm from the elbow, on the jaw side */
        P3 s0 = shoulderE[0], e = add3(ELBOW_AT, shakeV);
        e = add3(s0, mul3(nrm3(sub3(e, s0)), UPARM));
        P3 u = nrm3(sub3(e, s0));
        armFd = nrm3(sub3(across, mul3(u, dot3(across, u))));
        float tg[3];
        dogTug(tg);
        armFd = rot3(armFd, nrm3(crs3(u, armFd)), 0.30f * tg[1]);   /* the dog lunges or pulls back: the elbow closes or opens (±17°) */
        P3 m = sub3(add3(e, mul3(armFd, BITE_AT)), mul3(across, BITE_SIDE));
        P3 dl = mul3(sub3(m, mouth0), g), pq = sub3(add3(palm, dl), shoulderE[1]);
        float pl = sqrtf(dot3(pq, pq));
        if (pl > 0.50f) dl = sub3(dl, mul3(pq, (pl - 0.50f) / pl));  /* the head stays within reach of the left (bent): yanks do not detach the hand */
        P3 mb = add3(mouth0, dl);
        float mbl = sqrtf(dot3(mb, mb));
        if (mbl < MOUTH_MIN) dl = sub3(mul3(mb, MOUTH_MIN / mbl), mouth0);   /* also while it arrives (pounce): never inside the camera */
        P3 nb = add3(neck, sub3(add3(mouth0, dl), mouth));           /* and the whole head (34 cm wide) behind the mouth */
        float nbl = sqrtf(dot3(nb, nb));
        if (nbl < 0.5f) dl = add3(dl, mul3(nb, (0.5f - nbl) / nbl));
        neck = add3(neck, sub3(add3(mouth0, dl), mouth)); mouth = add3(mouth0, dl);
        palm = add3(palm, dl);
        fromViewDir(dl, heldPull);
        pullMon = dg;
    } else {                                 /* released: goes back where it really is, without a jump */
        for (int i = 0; i < 3; i++) heldPull[i] *= expf(-dt * 10);
        if (fabsf(heldPull[0]) + fabsf(heldPull[1]) + fabsf(heldPull[2]) < 1e-3f) pullMon = 0;
    }
}

/* the elbow direction, around the shoulder-wrist axis, that puts it on screen closest to (tx, ty) (NDC):
 * the bend stays in view even when the dog moves */
static P3 elbowOnScreen(P3 s, P3 w, float tx, float ty) {
    GLfloat pr[16];
    gfxGetFloatv(GL_PROJECTION_MATRIX, pr);                       /* the arms on the ground are drawn with identity modelview */
    P3 u = nrm3(sub3(w, s)), a = nrm3(sub3(v3(-1, 0, 0), mul3(u, -u.x))), b = crs3(u, a), best = a;   /* around the elbow opened to the left */
    float bd = 1e9f;
    for (int i = 0; i <= 28; i++) {                              /* ±70°: never to the other side, the forearm does not flip */
        float t = (i - 14) * 0.0873f;
        P3 h = add3(mul3(a, cosf(t)), mul3(b, sinf(t))), e = elbowIK(s, w, h);
        float cw = pr[3] * e.x + pr[7] * e.y + pr[11] * e.z + pr[15];
        if (cw < 0.22f) continue;                                /* never right against the eyes: it would cover half the screen */
        float dx = (pr[0] * e.x + pr[4] * e.y + pr[8] * e.z + pr[12]) / cw - tx, dy = (pr[1] * e.x + pr[5] * e.y + pr[9] * e.z + pr[13]) / cw - ty;
        if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = h; }
    }
    return best;
}

static void fendArms(void) {
    Uint32 now = SDL_GetTicks();
    float k = ss(0.1f, 1, fendK), g = ss(0, 1, grab);
    lieShoulders(k);
    float sh = shoveT > 0 ? shoveAmp * sinf((0.4f - shoveT) / 0.4f * 3.14159f) : 0, bt = biteT > 0 ? biteT / 0.3f : 0;
    float t = now / 1000.0f;
    float jx = (0.012f * sinf(t * 17) + 0.008f * sinf(t * 29)) * k, jy = 0.010f * sinf(t * 13 + 1) * k;
    P3 near = mul3(nrm3(neck), -1);                                  /* from the neck towards the eyes */
    for (int l = 0; l < 2; l++) {
        float s = l ? -1.0f : 1.0f;
        P3 rest = v3(s * 0.12f + jx, -0.60f + 0.56f * k + jy, -0.36f), fr = v3(-s * 0.15f, 1, -0.3f);
        if (!l) { fendBite(add3(mouth, mul3(across, BITE_SIDE)), mul3(nrm3(mouth), -1), bt, ss(0, 1, bite), rest, fr, armFd); continue; }
        /* left: fist on guard, elbow bent; at each attack press (shoveT) it snaps onto the dog's head and returns */
        P3 mn = mul3(nrm3(mouth), -1);
        P3 p = add3(palm, mul3(palmN, 0.01f)), f = nrm3(add3(mn, mul3(PUSH_F, 0.6f)));   /* back of the hand towards the eyes: the palm presses on the head, fingers in the fur */
        float pp = shoveT > 0 && bite > 0.5f ? 1 - shoveT / 0.4f : 1;  /* 0..1 of the punch: strike, on the fur, return */
        float hit = pp < 0.22f ? (pp / 0.22f) * (pp / 0.22f)                              /* accelerates: 0.09 s to the head */
                  : pp < 0.4f ? 1 : 1 - ss(0.4f, 1, pp);                                 /* stays on the fur, then back on guard */
        P3 w = add3(add3(p, mul3(near, 0.02f - 0.20f * sh * (1 - bite))), mul3(f, -0.066f));
        P3 su = sub3(w, shoulderE[1]), guard = add3(shoulderE[1], mul3(nrm3(add3(nrm3(su), GUARD_SIDE)), GUARD_AT));
        w = lerp3(guard, add3(w, mul3(nrm3(su), 0.02f)), hit);
        static P3 eh = {-1, 0, 0};                                   /* the elbow direction, smoothed: no jumps between one frame and the next */
        P3 wl = lerp3(rest, w, g);
        eh = nrm3(lerp3(eh, elbowOnScreen(shoulderE[1], wl, ELBOW_L[0], ELBOW_L[1]), 0.25f));
        fendHand(l, wl, lerp3(fr, f, g), lerp3(v3(-0.8f, -0.7f, 0.3f), eh, g), bite > 0.5f ? H_FENDLF : H_FENDL);   /* at rest the elbow goes back down */
    }
}

void drawViewModel(void) {
    if (state != ST_PLAY) return;
    static Uint32 lastTick;
    Uint32 now = SDL_GetTicks();
    float dt = lastTick ? fminf(0.05f, (now - lastTick) / 1000.0f) : 0.016f;
    lastTick = now;

    gfxMatrixMode(GL_PROJECTION);
    gfxLoadIdentity();
    /* on the ground the hands use the world's framing and depth: the teeth
     * cover the forearm, the palm rests on the fur */
    float vs = ss(0, 0.6f, fendK), t32 = eye ? viewTan : tanf(32.0f / DEG), tv = t32 + (viewTan - t32) * vs;   /* stereo: hands at world scale */
    double a = (double)screenW / screenH, n = 0.02 + 0.08 * vs, t_ = n * tv;
    if (eye) gfxFrustum(n * eye->l, n * eye->r, n * eye->d, n * eye->u, n, 10 + 90 * vs);
    else gfxFrustum(-t_ * a, t_ * a, -t_, t_, n, 10 + 90 * vs);
    vmScale = tv / viewTan;
    gfxMatrixMode(GL_MODELVIEW);
    gfxLoadIdentity();
    if (eye && eye->hand) gfxMultMatrixf(eye->hand);       /* headset: the weapon is in the hand */
    else if (eye) gfxTranslatef(-eye->x, 0, 0);
    if (vs < 0.5f) gfxClear(GL_DEPTH_BUFFER_BIT);
    gfxEnable(GL_DEPTH_TEST);
    gfxDisable(GL_FOG);
    gfxDisable(GL_TEXTURE_2D);
    gfxEnable(GL_LIGHTING);
    gfxEnable(GL_COLOR_MATERIAL);
    gfxEnable(GL_NORMALIZE);
    gfxShadeModel(GL_SMOOTH);
    worldShaderBegin(2);

    /* spring recoil: kicks back, bounces, settles */
    static float sprintB;
    static int lastSerial;
    if (shotSerial != lastSerial) { kv += curWeapon == 2 ? 9.0f : 5.0f; lastSerial = shotSerial; }
    float acc = -260 * kp - 22 * kv;
    kv += acc * dt; kp += kv * dt;
    sprintB += ((sprinting ? 1.0f : 0.0f) - sprintB) * fminf(1, dt * 8);

    /* look inertia */
    static float lastYaw, lastPitch, swayX, swayY;
    float dy = playerYaw - lastYaw, dp = pitch - lastPitch;
    lastYaw = playerYaw; lastPitch = pitch;
    if (fabsf(dy) > 1) dy = 0;
    swayX += (dy * 0.9f - swayX) * fminf(1, dt * 9);
    swayY += (dp * 0.6f - swayY) * fminf(1, dt * 9);

    /* breathing, pain; step and jump are in armSway */
    gaitPose();
    float breathe = sinf(now / 900.0f) * 0.004f * (2 - stamina);
    float flinch = hurtT > 0 ? -0.05f * hurtT / 0.35f : 0;

    /* lower / draw the weapon; on the ground the weapon drops down out of view */
    float down = fmaxf(weaponDown(), fminf(1, fendK * 1.6f));

    if (eye && eye->hand) gfxTranslatef(0, -down * 0.3f, kp * 0.04f);
    else gfxTranslatef(0.16f + swayX + sprintB * 0.04f,
                 -0.115f + breathe + swayY + flinch - down * 0.3f - sprintB * 0.05f,
                 -0.40f + kp * 0.04f);
    gfxRotatef(-down * 40 - sprintB * 12 + kp * 10, 1, 0, 0);
    gfxRotatef(sprintB * 28, 0, 1, 0);
    armSway();

    memcpy(shoulderE, SHOULDER, sizeof(shoulderE));
    for (int i = 0; i < 2; i++) shoulderE[i].z -= shoulderE[i].x * sinf(gp.twist / DEG);      /* the shoulders turn with the torso */
    armFP = 1;
#ifdef QUEST
    leftOwn = eye && eye->handL;
#endif
    if (fendK < 0.6f) weaponAnim();
#ifdef QUEST
    if (leftOwn) {
        /* the hand at the left grip pose. Assumed frame (OpenXR grip): fingers along -Z, thumb up (+Y), the palm
         * facing +X; so index to little finger is -Y and the back of the left hand faces -X. The wrist sits behind
         * the palm centre. shortcut: constants not tried on a headset: adjust them there. */
        gfxPushMatrix();
        gfxLoadIdentity();
        gfxMultMatrixf(eye->handL);
        handAt(xrLeftSqueeze() ? H_FENDLF : H_FENDL, v3(0, 0, 0.07f), v3(0, -1, 0), v3(-1, 0, 0), 1);
        gfxPopMatrix();
    }
#endif
    if (fendK > 0.02f) {
        gfxLoadIdentity();
        fendArms();
    }
    armFP = 0;

    worldShaderEnd();
    gloveOff();
    gfxDisable(GL_COLOR_MATERIAL);
    gfxDisable(GL_LIGHTING);
    gfxShadeModel(GL_FLAT);
    gfxEnable(GL_FOG);
}

/* what is not seen in first person: head, shoulders, arms and
 * weapon. Frame:
 * feet at the origin, eyes at y 1.8, forward = -Z */
static void rotXAt(float y, float z, float deg) {
    gfxTranslatef(0, y, z); gfxRotatef(deg, 1, 0, 0); gfxTranslatef(0, -y, -z);
}

/* looking down you lean forward: without it, the belly would always cover
 * its own reflection (degrees) */
static float mirrorLean(void) { return 48 * ss(0.5f, 1.2f, pitch); }

/* with the shotgun you stand three-quarters: left shoulder forward, right
 * behind the stock (degrees) */
static float mirrorTwist(void) { return curWeapon == 2 ? 45 * (1 - weaponDown()) : 0; }

#define BODYZ 0.10f                           /* body just behind the eyes */
#define WAIST 0.92f
#define HIPBACK 0.58f                         /* waist-neck distance: any less, uphill the neck would end up in front of the eyes */

/* torso bent at the waist as gaitPose says; z = body axis in the current frame */
static void torsoPose(float z) {
    gfxTranslatef(0, WAIST, z);
    gfxRotatef(-gp.roll, 0, 0, 1);
    gfxRotatef(-gp.lean, 1, 0, 0);
    gfxRotatef(gp.twist, 0, 1, 0);
    gfxTranslatef(0, -WAIST, -z);
}

/* ---- the skin ----------------------------------------------------------- */

enum { HC_IDLE, HC_WALK, HC_RUN, HC_JUMP, HC_LIMP, HC_HURT, HC_COUNT };
enum { HM_SKIN = 1, HM_LEFT = 2, HM_HEAD = 4, HM_HIDE = 8, HM_BLOOD = 16, HM_DRIP = 32 };

static struct {
    Iqm *q;
    int clip[HC_COUNT];
    int hips, spine, chest, neck;
    int upper[2], thigh[2], shin[2], foot[2];  /* upper: [0] right [1] left, as shoulderE; the legs: [0] left, as lg */
    int flags[256];
    float rgb[256][3];
    float *pos, *nrm;
} hero;

static int heroLoad(void) {
    static int tried;
    if (tried) return hero.q != 0;
    tried = 1;
    Iqm *q = iqmLoad("assets/models/player/hero.iqm");
    if (!q) { fprintf(stderr, "model: loading failed assets/models/player/hero.iqm\n"); return 0; }
    static const char *clips[HC_COUNT] = {"idle", "walk", "run", "jump", "limp", "hurt"};
    int ok = 1;
    for (int i = 0; i < HC_COUNT; i++) ok &= (hero.clip[i] = iqmAnim(q, clips[i])) >= 0;
    struct { int *at; const char *name; } joints[] = {
        {&hero.hips, "hips"}, {&hero.spine, "spine"}, {&hero.chest, "chest"}, {&hero.neck, "neck"},
        {&hero.upper[0], "upperarm.R"}, {&hero.upper[1], "upperarm.L"}, {&hero.thigh[0], "thigh.L"}, {&hero.thigh[1], "thigh.R"},
        {&hero.shin[0], "shin.L"}, {&hero.shin[1], "shin.R"}, {&hero.foot[0], "foot.L"}, {&hero.foot[1], "foot.R"}};
    for (size_t i = 0; i < sizeof(joints) / sizeof(*joints); i++) ok &= (*joints[i].at = iqmJoint(q, joints[i].name)) >= 0;
    hero.pos = malloc((size_t)q->nvert * 3 * sizeof(float));
    hero.nrm = malloc((size_t)q->nvert * 3 * sizeof(float));
    if (!ok || !hero.pos || !hero.nrm) { fprintf(stderr, "model: hero.iqm misses a clip or a bone\n"); iqmFree(q); return 0; }
    static const struct { const char *part; int flags; } kinds[] = {
        {"head", HM_SKIN | HM_HEAD}, {"face", HM_HEAD}, {"chest", HM_SKIN}, {"belly", HM_SKIN},
        {"uparmL", HM_SKIN | HM_LEFT}, {"forearmL", HM_SKIN | HM_LEFT}, {"handL", HM_SKIN | HM_LEFT},
        {"uparmR", HM_HIDE}, {"sleeveR", HM_HIDE}, {"handR", HM_HIDE},                /* drawn with the weapon */
        {"stain", HM_BLOOD}, {"stainhead", HM_BLOOD | HM_HEAD}, {"drip", HM_BLOOD | HM_DRIP}};
    for (int i = 0; i < q->nmesh; i++) {                        /* mesh names: "part:RRGGBB" */
        const char *name = q->mesh[i].name, *sep = strchr(name, ':');
        unsigned rgb = sep ? (unsigned)strtoul(sep + 1, 0, 16) : 0x808080;
        for (int k = 0; k < 3; k++) hero.rgb[i][k] = (float)(rgb >> (16 - 8 * k) & 255) / 255;
        for (size_t k = 0; sep && k < sizeof(kinds) / sizeof(*kinds); k++)
            if (strlen(kinds[k].part) == (size_t)(sep - name) && !strncmp(name, kinds[k].part, (size_t)(sep - name))) hero.flags[i] = kinds[k].flags;
    }
    hero.q = q;
    return 1;
}

/* the clips of hero.blend mixed as the player moves */
static void heroPose(float *pose, float moving, int mirror) {
    const Iqm *q = hero.q;
    float other[IQM_MAXJOINTS * IQM_POSE], fast[IQM_MAXJOINTS * IQM_POSE];
    float step = (bobT + 1.5707963f) / 6.2831853f;             /* left leg forward at bobT 0, as the legs */
    iqmSample(q, hero.clip[HC_IDLE], levelTime * 30, 1, pose);
    iqmSample(q, hero.clip[HC_WALK], step * 32, 1, other);
    iqmSample(q, hero.clip[HC_RUN], step * 20, 1, fast);
    iqmBlend(other, fast, q->njoint, gp.run);
    iqmBlend(pose, other, q->njoint, moving * (1 - gp.air));
    float limp = limpK(health), pain = hurtT > 0 ? fminf(1, hurtT / 0.15f) : 0;
    if (limp > 0) {
        iqmSample(q, hero.clip[HC_LIMP], step * 40, 1, other);
        iqmBlend(pose, other, q->njoint, limp);
    }
    iqmSample(q, hero.clip[HC_JUMP], 25 - 6 * fmaxf(-1, fminf(1, playerBody.vy / 4.2f)), 0, other);    /* rising, top, falling */
    iqmBlend(pose, other, q->njoint, gp.air);
    if (pain > 0) {
        iqmSample(q, hero.clip[HC_HURT], (0.35f - hurtT) / 0.35f * 22, 0, other);
        iqmBlend(pose, other, q->njoint, pain);
    }
    /* the torso moves as gaitPose says; the clips bend it for a limp or a blow only in the reflection:
     * in first person it would bring the neck under the eyes */
    for (int k = 0; k < 2; k++) {
        float *p = pose + (k ? hero.chest : hero.spine) * IQM_POSE;
        const float still[IQM_POSE] = {p[0], p[1], p[2], 0, 0, 0, 1};
        iqmBlend(p, still, 1, mirror ? 1 - fmaxf(limp, pain) : 1);
    }
}

/* the current GL matrix as a skin matrix: the gait functions are written for GL */
static void glMat(IqmMat m) {
    GLfloat g[16];
    gfxGetFloatv(GL_MODELVIEW_MATRIX, g);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) m[r * 4 + c] = g[c * 4 + r];
}

/* replaces a bone, the bones below move with it */
static void heroPut(IqmMat *skin, int joint, const IqmMat m) {
    IqmMat before;
    memcpy(before, skin[joint], sizeof(IqmMat));
    memcpy(skin[joint], m, sizeof(IqmMat));
    iqmFollow(hero.q, skin, joint, before);
}

/* the body, in the frame of its axis (feet at the origin, forward -Z) */
static void heroDraw(int mirror, const LegGeo *lg, const LegPose *leg, float moving) {
    if (!heroLoad()) return;
    const Iqm *q = hero.q;
    float pose[IQM_MAXJOINTS * IQM_POSE];
    IqmMat skin[IQM_MAXJOINTS], m, t;
    heroPose(pose, moving, mirror);
    iqmSkin(q, pose, skin);
    gfxPushMatrix();
    gfxLoadIdentity(); glMat(m);
    heroPut(skin, hero.hips, m);                                /* the clips' pelvis stays: the game's one rules */
    torsoPose(0.04f);
    if (mirror) rotXAt(WAIST, 0.04f, -mirrorLean());
    glMat(m); iqmMul(t, m, skin[hero.spine]);
    heroPut(skin, hero.spine, t);
    if (mirror) {                                               /* the neck compensates the torso: the gaze stays still */
        gfxLoadIdentity();
        gfxTranslatef(0, 1.62f, 0.02f);
        gfxRotatef(-gp.twist, 0, 1, 0);
        gfxRotatef(gp.lean - 0.9f * (pitch * DEG - mirrorLean()), 1, 0, 0);
        gfxRotatef(gp.roll, 0, 0, 1);
        gfxTranslatef(0, -1.62f, -0.02f);
        glMat(m); iqmMul(t, skin[hero.neck], m);
        heroPut(skin, hero.neck, t);
    }
    for (int s = 0; s < 2; s++) {                               /* the model's front is -Z: left is at x < 0 */
        gfxLoadIdentity();
        legHip(&lg[s], &leg[s], -1);   glMat(skin[hero.thigh[s]]);
        legKnee(&lg[s], &leg[s], -1);  glMat(skin[hero.shin[s]]);
        legAnkle(&lg[s], &leg[s], -1); glMat(skin[hero.foot[s]]);
    }
    gfxLoadIdentity();
    gfxTranslatef(0, WAIST, 0);
    gfxRotatef(gp.hipTwist, 0, 1, 0);
    gfxRotatef(gp.hipRoll, 0, 0, 1);
    gfxTranslatef(0, -WAIST, 0);
    glMat(skin[hero.hips]);
    gfxPopMatrix();

    if (mirror) {                                               /* the weapon arms start from these shoulders */
        GLfloat mv[16];
        gfxGetFloatv(GL_MODELVIEW_MATRIX, mv);
        for (int l = 0; l < 2; l++) {
            float p[3];
            iqmPoint(skin[hero.upper[l]], q->joint[hero.upper[l]].head, p);
            shoulderE[l] = v3(mv[0] * p[0] + mv[4] * p[1] + mv[8] * p[2] + mv[12], mv[1] * p[0] + mv[5] * p[1] + mv[9] * p[2] + mv[13],
                              mv[2] * p[0] + mv[6] * p[1] + mv[10] * p[2] + mv[14]);
        }
    }

    for (int i = 0; i < q->nmesh; i++) {                        /* skin the visible meshes, then upload once */
        const IqmMesh *me = &q->mesh[i];
        int f = hero.flags[i];
        if ((f & HM_HIDE) || ((f & HM_HEAD) && !mirror) || ((f & HM_LEFT) && curWeapon != 0) ||
            ((f & HM_BLOOD) && health >= 70 && hurtT <= 0) || ((f & HM_DRIP) && health >= 40)) continue;
        for (int v = me->first_vert; v < me->first_vert + me->nvert; v++)
            iqmVertex(q, (const IqmMat *)skin, v, hero.pos + v * 3, hero.nrm + v * 3);
    }
    gfxArrays(hero.pos, hero.nrm, NULL, q->nvert);
    for (int i = 0; i < q->nmesh; i++) {
        const IqmMesh *me = &q->mesh[i];
        int f = hero.flags[i];
        if ((f & HM_HIDE) || ((f & HM_HEAD) && !mirror) || ((f & HM_LEFT) && curWeapon != 0) ||
            ((f & HM_BLOOD) && health >= 70 && hurtT <= 0) || ((f & HM_DRIP) && health >= 40)) continue;
        if (f & HM_SKIN) skinOn();
        else {
            worldShaderDetail(0, 0);
            if (f & HM_BLOOD) metalSpec(); else gloveOff();     /* wet */
        }
        gfxColor3fv(hero.rgb[i]);
        gfxPushMatrix();
        if (f & HM_DRIP) gfxTranslatef(0, -0.45f * fmodf(levelTime / 0.75f, 1), 0);
        gfxDrawElements((const unsigned *)(q->tri + me->first_tri * 3), me->ntri * 3);
        gfxPopMatrix();
    }
    gfxArraysEnd();
    worldShaderDetail(0, 0);
    gloveOff();
}

/* the weapon and its arms in the reflection */
static void mirrorWeapon(void) {
    float bend = pitch * DEG - mirrorLean();                    /* the neck does the rest of the look */
    gfxPushMatrix();
    gfxTranslatef(0, 0, BODYZ); gfxRotatef(-gp.twist, 0, 1, 0); gfxTranslatef(0, 0, -BODYZ);      /* the weapon stays pointed forward */
    rotXAt(1.50f, 0.14f, gp.lean - bend);                       /* around the shoulders: the weapon stays within reach wherever you look */
    gfxTranslatef(0, 1.8f, 0);
    float down = weaponDown();
    /* as in drawViewModel, but lower (from outside it would cover the face), within
     * arm's reach and where the wrists stay almost straight: axe, Colt
     * in front of the chest, shotgun at the shoulder */
    static const P3 HOLD[3] = {{0.16f, -0.36f, -0.36f}, {0.04f, -0.44f, -0.34f}, {0.18f, -0.40f, -0.25f}};
    P3 o = HOLD[curWeapon];
    gfxTranslatef(o.x, o.y - down * 0.3f, o.z + kp * 0.04f);
    gfxRotatef(-down * 40 + kp * 10, 1, 0, 0);
    armSway();
    weaponAnim();
    gfxPopMatrix();
    gloveOff();
}

void drawPlayerBody(int mirror) {
    if (state != ST_PLAY) return;
    float g = groundH(playerX, playerZ);
    if (!mirror) {
    /* soft shadow: shrinks while you jump */
    gfxDisable(GL_LIGHTING);
    gfxDisable(GL_TEXTURE_2D);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxDepthMask(GL_FALSE);
    gfxShadeModel(GL_SMOOTH);
    float sr = 0.45f - jumpY * 0.15f;
    gfxBegin(GL_TRIANGLE_FAN);
    gfxColor4f(0, 0, 0, 0.45f - jumpY * 0.2f);
    gfxVertex3f(playerX, g + 0.03f, playerZ);
    gfxColor4f(0, 0, 0, 0);
    for (int k = 0; k <= 16; k++)
        gfxVertex3f(playerX + cosf(k * 0.3927f) * sr, groundH(playerX + cosf(k * 0.3927f) * sr,
                   playerZ + sinf(k * 0.3927f) * sr) + 0.03f, playerZ + sinf(k * 0.3927f) * sr);
    gfxEnd();
    gfxDepthMask(GL_TRUE);
    gfxDisable(GL_BLEND);
    }

    gfxEnable(GL_LIGHTING);
    gfxEnable(GL_COLOR_MATERIAL);
    gfxDisable(GL_TEXTURE_2D);
    gfxShadeModel(GL_SMOOTH);
    worldShaderBegin(2);
    gfxPushMatrix();
    gfxTranslatef(playerX, camY - 1.8f, playerZ);                 /* feet: follows jump and terrain */
    gfxRotatef(playerYaw * DEG, 0, 1, 0);                     /* local -Z = forward */
    /* legs: gait and footing on the terrain (legs.c); tucked when airborne */
    static const LegGeo lg[2] = {{0.105f, 0.92f, 0, 0.44f, 0, 0.09f, 0.01f, 1}, {-0.105f, 0.92f, 0, 0.44f, 0, 0.09f, 0.01f, 1}};
    static LegGait gait = {0.46f, 6.2831853f / 1.55f, 0.24f, {1, 1}, {0, 0.5f}};   /* cycle = two bobT steps */
    gait.amp[1] = 1 - 0.45f * limpK(health);           /* limping: short step with the right leg */
    gaitPose();
    float moving = fminf(1, gp.amp * 3.6f), air = gp.air;
    /* the torso bends and the hips move back: the head stays close to the eye */
    float ox = gp.hipX - HIPBACK * sinf(gp.roll / DEG), oz = HIPBACK * sinf(gp.lean / DEG);
    if (!mirror) oz += 0.17f * ss(0.6f, 1.3f, pitch);  /* looking at your feet you stick your head out: the neck stays behind the eyes */
    gfxTranslatef(ox, 0, oz);
    float face = playerYaw + 3.14159265f - (mirror ? mirrorTwist() / DEG : 0);
    LegFrame fr = {playerX + cosf(playerYaw) * ox + sinf(playerYaw) * (BODYZ + oz), camY - 1.8f, playerZ - sinf(playerYaw) * ox + cosf(playerYaw) * (BODYZ + oz), playerBody.y, face, 0, 0};
    LegPose leg[2], tuck[2];
    float drop = legsWalk(&fr, lg, &gait, 2, bobT, playerBody.vx, playerBody.vz, moving, leg) * (1 - air);
    legsLoose(lg, 2, 0.26f, -0.18f, tuck);
    legsBlend(leg, tuck, 2, air);
    gfxTranslatef(0, -drop, 0);                         /* the pelvis drops, and the whole body with it */
    gfxPushMatrix();
    gfxTranslatef(0, 0, BODYZ);
    if (mirror) gfxRotatef(-mirrorTwist(), 0, 1, 0);
    heroDraw(mirror, lg, leg, moving);
    gfxPopMatrix();
    if (mirror) {
        gfxPushMatrix();
        torsoPose(0.14f);
        rotXAt(WAIST, 0.14f, -mirrorLean());
        mirrorWeapon();
        gfxPopMatrix();
    }
    gfxPopMatrix();
    worldShaderEnd();
    gfxDisable(GL_COLOR_MATERIAL);
    gfxDisable(GL_LIGHTING);
    gfxShadeModel(GL_FLAT);
    gfxEnable(GL_TEXTURE_2D);
}
