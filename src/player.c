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
    static const int order[] = {H_FENDL, H_FENDLF};   /* the headset's free left hand; the others are only in hero.blend */
    for (int i = 0; i < 2; i++) {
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
    modelPart(weaponModel(NWEAPONS), part);
    gfxPopMatrix();
}

/* arm bones as in tools/gen_hero_model.py (UPARM, FOREARM) */
#define HAND_D(id) ((id) == H_AXE || (id) == H_PISR || (id) == H_PISF ? 0.0f : (id) == H_STOCK ? 0.0092f : 0.016f)   /* the hero hand on the handle: shift of the wrist along the back of the hand (the palm on the handle, tools/gen_hero_grips.py) and along the fingers */
#define HAND_F (-0.02f)
#define UPARM 0.34f
#define FOREARM 0.27f
/* shoulders in eye space, [0] right [1] left: the true ones relative to the
 * eyes; the reflection replaces them with those of the mirrored body */
static const P3 SHOULDER[2] = {{0.22f, -0.30f, 0.14f}, {-0.22f, -0.30f, 0.14f}};
static P3 shoulderE[2];
static P3 bodyShoulder[2];                    /* the shoulders of the body model in eye space, as last drawn (first person) */
static int bodyShoulderOk;
static void glMat(IqmMat m);
static IqmMat bodyEye[2][IQM_MAXJOINTS];      /* the body's joints in eye space, as last drawn: [0] first person, [1] the reflection */
static int inMirror;                          /* mirrorWeapon is drawing */

/* hand (wrist w, knuckle axis x, back towards d) and arm, the elbow on the HARM[id] side: only for the headset's free left hand */
static void armLimbs(int id, P3 w, P3 x, P3 d, P3 s, P3 e, int left);
static int heroArm(P3 s, P3 e, P3 w, P3 a, P3 d, int id, int left);
static int heroClipArms(float dx, float dy, float down);
static int heroArmDraw(const IqmMat *skin, int left);
/* hand and the two arm bones, shoulder s, elbow e, wrist w */
__attribute__((unused)) static void armAt(P3 w, P3 x, P3 d, int id, int left) {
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
    float D = fmaxf(0.10f, fminf(0.985f * (UPARM + FOREARM), sqrtf(dot3(ws, ws))));
    s = add3(w, mul3(u, D));                                     /* too far: follows the shoulder, the arm is not stretched */
    float c = (D * D + FOREARM * FOREARM - UPARM * UPARM) / (2 * D);
    P3 side = nrm3(sub3(pole, mul3(u, dot3(pole, u))));
    P3 e = add3(w, add3(mul3(u, c), mul3(side, sqrtf(fmaxf(0, FOREARM * FOREARM - c * c)))));
    if (!bodyShoulderOk) {
        e = add3(w, mul3(nrm3(pole), FOREARM));
        s = add3(e, mul3(nrm3(sub3(add3(w, ws), e)), UPARM));
    }
    armLimbs(id, w, x, d, s, e, left);
}

/* hand and the two arm bones, shoulder s, elbow e, wrist w */
static void armLimbs(int id, P3 w, P3 x, P3 d, P3 s, P3 e, int left) {
    float sx = left ? -0.22f : 0.22f;
    P3 rx = left ? mul3(d, -1) : d;
    if (left) skinOn();                                          /* bare on the left; on the right the sleeve, which goes into the gauntlet */
    else gloveOff();
    if (heroArm(s, e, w, x, d, id, left)) { worldShaderDetail(0, 0); gloveOff(); return; }   /* arm and hand of hero.blend: skinned, the elbow bends smoothly, the fingers close */
    handAt(id, w, x, d, left);
    limb(left ? "forearmL" : "sleeveR", e, w, rx, v3(sx, 1.16f, 0.04f));
    limb(left ? "uparmL" : "uparmR", add3(s, mul3(nrm3(sub3(e, s)), 0.04f)), e, rx, v3(sx, 1.50f, 0.04f));   /* 4 cm past the elbow: closes the joint, the shoulder is out of view */
    worldShaderDetail(0, 0);
    gloveOff();
}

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

/* old steel: dull reflections (grey level of the specular, shininess) */
static void oldSteel(float k, float shin) {
    const float sp[4] = {k, k - 0.01f, k - 0.02f, 1};
    gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
    gfxMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shin);
}

/* The moving parts of the weapon in hand: the bones w_<part> of hero.blend, animated in its clips (gen_hero_actions.py);
 * heroClipArms leaves here their motion from rest, in the weapon's axes. A cartridge out of sight is parked 10 m below. */
enum { WP_TRIGGER, WP_HAMMER, WP_CYLINDER, WP_GATE, WP_BARRELS, WP_SHELLL, WP_SHELLR, WP_SPENTL, WP_SPENTR, NWP };
static const char *WPNAME[NWP] = {"w_trigger", "w_hammer", "w_cylinder", "w_gate", "w_barrels", "w_shellL", "w_shellR", "w_spentL", "w_spentR"};
static GLfloat wpart[NWP][16];
static int wpartOk;
static void partPush(int held, int k) { gfxPushMatrix(); if (held && wpartOk) gfxMultMatrixf(wpart[k]); }     /* held: in hand, not lying in the forest */
static void cartridge(const char *part, int k) {
    if (!wpartOk || wpart[k][13] < -1) return;
    partPush(1, k); modelPart(weaponModel(curWeapon), part); gfxPopMatrix();
}

/* single-action Colt, old and rusty. cylA = the cylinder by the rounds fired (degrees, 60 per shot) */
static void pistol(int held, float cylA) {
    Model *m = weaponModel(1);
    oldSteel(0.20f, 22);
    worldShaderDetail(texGet("gun_rust"), 9);                 /* one pattern every ~11 cm */
    worldShaderEnv(0.55f);
    modelPart(m, "frame");
    partPush(held, WP_TRIGGER); gfxTranslatef(0, 0.0315f, -0.0225f);
    modelPart(m, "trigger"); gfxPopMatrix();
    partPush(held, WP_CYLINDER); gfxTranslatef(0, 0.064f, -0.0335f); gfxRotatef(cylA, 0, 0, 1);
    modelPart(m, "cylinder"); gfxPopMatrix();
    partPush(held, WP_HAMMER); gfxTranslatef(0, 0.056f, 0.004f);
    modelPart(m, "hammer"); gfxPopMatrix();
    partPush(held, WP_GATE); gfxTranslatef(0.0165f, 0.055f, -0.006f);
    modelPart(m, "gate"); gfxPopMatrix();
    worldShaderDetail(texGet("old_wood"), 12);
    worldShaderEnv(0.22f);                                    /* oiled walnut */
    modelPart(m, "grip");
    worldShaderDetail(0, 0);
    worldShaderEnv(0);
}

/* wood with grain along Z (stock, forend) instead of along Y */
static void woodAlongZ(int on) {
    gfxMatrixMode(GL_TEXTURE);
    gfxLoadIdentity();
    if (on) gfxRotatef(90, 1, 0, 0);
    gfxMatrixMode(GL_MODELVIEW);
}


/* break-action double barrel. shellsIn = cartridges in the chambers, seen when it is open */
static void shotgun(int held, int shellsIn) {
    Model *m = weaponModel(2);
    oldSteel(0.22f, 26);
    worldShaderDetail(texGet("gun_blue"), 6);
    worldShaderEnv(0.6f);
    modelPart(m, "receiver");
    for (int k = 0; k < 2; k++) {                                 /* front and rear trigger on their pivots; the finger is on the rear one */
        partPush(held && k, WP_TRIGGER); gfxTranslatef(0, 0.025f, k ? 0.030f : -0.002f);
        modelPart(m, k ? "triggerR" : "triggerF"); gfxPopMatrix();
    }
    worldShaderDetail(texGet("walnut"), 4.5f);
    worldShaderEnv(0.25f);
    woodAlongZ(1);
    modelPart(m, "stock");
    partPush(held, WP_BARRELS);                                   /* barrels + forend on the hinge */
    modelPart(m, "forend");
    woodAlongZ(0);
    worldShaderDetail(texGet("gun_blue"), 4);
    worldShaderEnv(0.6f);
    modelPart(m, "barrels");
    worldShaderDetail(0, 0);
    metalSpec();
    if (held && wpartOk && wpart[WP_BARRELS][5] < 0.98f) {        /* open by more than 11 degrees */
        if (shellsIn >= 1) modelPart(m, "rimL");
        if (shellsIn >= 2) modelPart(m, "rimR");
    }
    worldShaderEnv(0);
    gfxPopMatrix();
}

/* Winchester 1300 Defender. The forend slides on the bone of the double's barrels */
static void defender(int held) {
    Model *m = weaponModel(3);
    oldSteel(0.16f, 18);
    worldShaderDetail(texGet("gun_blue"), 6);
    worldShaderEnv(0.35f);                                        /* matte */
    modelPart(m, "receiver");
    modelPart(m, "barrel");
    partPush(held, WP_TRIGGER); gfxTranslatef(0, 0.025f, 0.030f);
    modelPart(m, "trigger"); gfxPopMatrix();
    worldShaderDetail(texGet("walnut"), 4.5f);
    worldShaderEnv(0.25f);
    woodAlongZ(1);
    modelPart(m, "stock");
    partPush(held, WP_BARRELS); modelPart(m, "forend"); gfxPopMatrix();
    woodAlongZ(0);
    worldShaderDetail(0, 0);
    metalSpec();
    worldShaderEnv(0);
}

static void axe(void) {
    Model *m = weaponModel(0);
    oldSteel(0.22f, 26);
    worldShaderDetail(texGet("axe_head"), 1 / 0.32f);         /* one tile is the whole head, the whole handle: AXE_HEAD, AXE_HANDLE in tools/gen_hd_textures.py */
    worldShaderEnv(0.35f);
    modelPart(m, "head");
    worldShaderDetail(texGet("axe_handle"), 1 / 0.64f);
    worldShaderEnv(0.12f);
    modelPart(m, "handle");
    worldShaderDetail(0, 0);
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
    if (w == 1) { gfxTranslatef(0, 0, 0.09f); pistol(0, 0); }
    else if (w == 2) { gfxTranslatef(0, -0.05f, 0.3f); shotgun(0, 0); }
    else if (w == 3) { gfxTranslatef(0, -0.05f, 0.1f); defender(0); }
    else { gfxTranslatef(0, -0.2f, 0.1f); axe(); }
    gfxPopMatrix();
    worldShaderEnd();
    gloveOff();                                                  /* no reflections on the rest of the world */
    gfxDisable(GL_COLOR_MATERIAL);
    gfxDisable(GL_LIGHTING);
    gfxShadeModel(GL_FLAT);
    gfxEnable(GL_TEXTURE_2D);
}

/* lower / draw the weapon: 0 in hand, 1 down */
/* even in time: the clips ease in and out themselves */
static float weaponDown(void) { return wState == WS_DOWN ? fminf(1, weaponT / WEAPON_LOWER) : wState == WS_UP ? fmaxf(0, 1 - weaponT / WEAPON_RAISE) : 0; }

static int leftOwn;                          /* headset: the left hand is the controller's, not the weapon's */
/* the weapon in hand, its parts as the clip moves them */
static void weaponAnim(void) {
    if (curWeapon == 0) axe();
    else if (curWeapon == 1) {
        int fired = MAG_PISTOL - magAmmo[1];
        pistol(1, fired * 60.0f);
        flash(0, 0.078f, -0.262f, 0.09f);
        cartridge("round", WP_SHELLL);
        if (fired > 0) cartridge("round", WP_SPENTL);
        if (fired > 1) cartridge("round", WP_SPENTR);
    } else if (curWeapon == 3) {
        defender(1);
        cartridge("shell", WP_SHELLL); cartridge("shell", WP_SPENTL);
        flash(0, 0.076f, -0.63f, 0.14f);
    } else {
        shotgun(1, wState == WS_RELOAD && (weaponT < 0.35f || weaponT >= 1.02f) ? 2 : magAmmo[2] < 2 ? magAmmo[2] : 2);      /* the times of shotgun_reload (gen_hero_actions.py) */
        cartridge("shell", WP_SHELLL); cartridge("shell", WP_SHELLR);
        cartridge("shell", WP_SPENTL); cartridge("shell", WP_SPENTR);
        flash(0, 0.07f, -0.76f, 0.14f);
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
    float lean, roll, both, twist, hipTwist, hipRoll, hipX;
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
    gp.both += ((curWeapon >= 2 ? (1 - gp.run) * (1 - weaponDown()) : 0) - gp.both) * k;
    gp.twist = 15 * a * c * (1 - 0.75f * gp.both);              /* both hands on an aimed gun: the shoulders stay square to it */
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

void drawViewModel(void) {
    if (state != ST_PLAY || heroLying()) return;              /* on the ground the body has its own arms (fallDraw) */
    static Uint32 lastTick;
    Uint32 now = SDL_GetTicks();
    float dt = lastTick ? fminf(0.05f, (now - lastTick) / 1000.0f) : 0.016f;
    lastTick = now;

    gfxMatrixMode(GL_PROJECTION);
    gfxLoadIdentity();
    /* on the ground the hands use the world's framing and depth: the teeth
     * cover the forearm, the palm rests on the fur */
    float vs = ss(0, 0.6f, fendK), tv = viewTan;              /* the world's perspective: arms and weapon join the body's shoulders and shrink with distance as it does */
    double a = (double)screenW / screenH, n = 0.02 + 0.08 * vs, t_ = n * tv;
    if (eye) gfxFrustum(n * eye->l, n * eye->r, n * eye->d, n * eye->u, n, 10 + 90 * vs);
    else gfxFrustum(-t_ * a, t_ * a, -t_, t_, n, 10 + 90 * vs);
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

    /* look inertia */
    static float lastYaw, lastPitch, swayX, swayY;
    float dy = playerYaw - lastYaw, dp = pitch - lastPitch;
    lastYaw = playerYaw; lastPitch = pitch;
    if (fabsf(dy) > 1) dy = 0;
    swayX += (dy * 0.9f - swayX) * fminf(1, dt * 9);
    swayY += (dp * 0.6f - swayY) * fminf(1, dt * 9);

    /* breathing, pain; steps, jumps and recoil are in the clips */
    gaitPose();
    float breathe = sinf(now / 900.0f) * 0.004f * (2 - stamina);
    float flinch = hurtT > 0 ? -0.05f * hurtT / 0.35f : 0;

    /* lower / draw the weapon; on the ground the weapon drops down out of view */
    float down = fmaxf(weaponDown(), fminf(1, fendK * 1.6f));

    memcpy(shoulderE, SHOULDER, sizeof(shoulderE));
    for (int i = 0; i < 2; i++) shoulderE[i].z -= shoulderE[i].x * sinf(gp.twist / DEG);      /* the shoulders turn with the torso */
    if (bodyShoulderOk) memcpy(shoulderE, bodyShoulder, sizeof(shoulderE));      /* the arm starts where the body's shoulder is */
#ifdef QUEST
    leftOwn = eye && eye->handL && !xrTwoHand();     /* the left hand is free until it closes on the weapon */
#endif
    if (fendK < 0.6f) heroClipArms(swayX, breathe + swayY + flinch, down);   /* hero.blend's clips; in the headset on the controllers */
#ifdef QUEST
    if (leftOwn) {
        /* the hand at the left grip pose. Assumed frame (OpenXR grip): fingers along -Z, thumb up (+Y), the palm
         * facing +X; so index to little finger is -Y and the back of the left hand faces -X. The wrist sits behind
         * the palm centre. shortcut: constants not tried on a headset: adjust them there. */
        gfxPushMatrix();
        gfxLoadIdentity();
        gfxMultMatrixf(eye->handL);
        armAt(v3(0, 0, 0.07f), v3(0, -1, 0), v3(-1, 0, 0), xrLeftSqueeze() ? H_FENDLF : H_FENDL, 1);
        gfxPopMatrix();
    }
#endif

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
    int flags[256], arm[256];                  /* arm: 1 right, 2 left: the meshes of the arm drawn in first person */
    int fore[2], hand[2], finger[2][4][3], thumb[2][3], grip[NHANDS];
    int weapon, wpart[NWP], wclip[NWEAPONS][8], mauled, punch, fall, rise, land;             /* the bone the weapon hangs on; per weapon: hold, down, fire (swing), reload, run, walk, limp, jump; the fight under the dog and the left arm's blow in it (gen_dog_fight.py), the knockdown, the getting up, the hard landing (gen_hero_actions.py) */
    float rgb[256][3];
    GLuint tex[256];                           /* 0: only the colour */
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
    static const char *grips[NHANDS] = {"axe", "stock", "fore", "pisr", "pisl", "load", "fendr", "fendl", "fendlf", "pisf"};   /* tools/gen_hero_grips.py */
    for (int i = 0; i < NHANDS; i++) {
        char n[32];
        snprintf(n, sizeof n, "grip_%s", grips[i]);
        hero.grip[i] = iqmAnim(q, n);
    }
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
    for (int i = 0; i < q->nmesh; i++) {                        /* mesh names: "part:RRGGBB", then ":texture" if it has one */
        const char *name = q->mesh[i].name, *sep = strchr(name, ':');
        unsigned rgb = sep ? (unsigned)strtoul(sep + 1, 0, 16) : 0x808080;
        const char *tex = sep ? strchr(sep + 1, ':') : 0;
        hero.tex[i] = tex ? texGet(tex + 1) : 0;
        for (int k = 0; k < 3; k++) hero.rgb[i][k] = (float)(rgb >> (16 - 8 * k) & 255) / 255;
        for (size_t k = 0; sep && k < sizeof(kinds) / sizeof(*kinds); k++)
            if (strlen(kinds[k].part) == (size_t)(sep - name) && !strncmp(name, kinds[k].part, (size_t)(sep - name))) hero.flags[i] = kinds[k].flags;
    }
    static const char *armNames[] = {"uparmR", "sleeveR", "handR", "uparmL", "forearmL", "handL"};
    for (int i = 0; i < q->nmesh; i++) {
        const char *name = q->mesh[i].name, *sep = strchr(name, ':');
        for (int k = 0; sep && k < 6; k++)
            if (strlen(armNames[k]) == (size_t)(sep - name) && !strncmp(name, armNames[k], (size_t)(sep - name))) hero.arm[i] = k < 3 ? 1 : 2;
    }
    hero.fore[0] = iqmJoint(q, "forearm.R"); hero.fore[1] = iqmJoint(q, "forearm.L");
    for (int l = 0; l < 2; l++) {
        char n[32];
        snprintf(n, sizeof n, "hand.%c", l ? 'L' : 'R'); hero.hand[l] = iqmJoint(q, n);
        static const char *fn[4] = {"index", "middle", "ring", "little"};
        for (int f = 0; f < 4; f++)
            for (int k = 0; k < 3; k++) { snprintf(n, sizeof n, "%s%d.%c", fn[f], k + 1, l ? 'L' : 'R'); hero.finger[l][f][k] = iqmJoint(q, n); }
        for (int k = 0; k < 3; k++) { snprintf(n, sizeof n, "thumb%d.%c", k + 1, l ? 'L' : 'R'); hero.thumb[l][k] = iqmJoint(q, n); }
    }
    hero.weapon = iqmJoint(q, "weapon");
    for (int k = 0; k < NWP; k++) hero.wpart[k] = iqmJoint(q, WPNAME[k]);
    static const char *wn[NWEAPONS] = {"axe", "pistol", "shotgun", "defender"}, *sn[8] = {"hold", "down", "fire", "reload", "run", "walk", "limp", "jump"};
    for (int w = 0; w < NWEAPONS; w++)
        for (int k = 0; k < 8; k++) {
            char n[32];
            snprintf(n, sizeof n, "%s_%s", wn[w], w == 0 && k == 2 ? "swing" : sn[k]);
            hero.wclip[w][k] = iqmAnim(q, n);                  /* -1: the axe has no reload */
        }
    hero.mauled = iqmAnim(q, "mauled");
    hero.punch = iqmAnim(q, "mauled_punch");
    hero.fall = iqmAnim(q, "knockdown");
    hero.rise = iqmAnim(q, "getup");
    hero.land = iqmAnim(q, "hardland");
    hero.q = q;
    return 1;
}

static int heroArmDraw(const IqmMat *skin, int left);

/* the joints the arm l hangs from, as the body has them: skinned with these, the arm's edge lies on the body's */
static void armTrunk(IqmMat *skin, int l) {
    if (!inMirror && !bodyShoulderOk) return;
    IqmMat P, Pi;
    glMat(P);                                                    /* rotations and mirror only: the inverse is the transpose */
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) Pi[r * 4 + c] = P[c * 4 + r];
        Pi[r * 4 + 3] = -(P[r] * P[3] + P[4 + r] * P[7] + P[8 + r] * P[11]);
    }
    for (int j = 0; j < hero.q->njoint; j++)                     /* neck and head */
        if (j == hero.neck || hero.q->joint[j].parent == hero.neck) iqmMul(skin[j], Pi, bodyEye[inMirror][j]);
    for (int j = hero.q->joint[hero.upper[l]].parent; j >= 0; j = hero.q->joint[j].parent) iqmMul(skin[j], Pi, bodyEye[inMirror][j]);
}

/* the arm of hero.blend in first person: the two bones follow shoulder s, elbow e, wrist w (x: the knuckle side), the skin
 * between them blends at the elbow. 0 if the model is not there */
static int heroArm(P3 s, P3 e, P3 w, P3 a, P3 d, int id, int left) {
    P3 x = left ? mul3(d, -1) : d;
    if (!heroLoad() || hero.fore[left] < 0) return 0;
    const Iqm *q = hero.q;
    IqmMat skin[IQM_MAXJOINTS], up, lo;
    const float *ts = q->joint[hero.upper[left ? 1 : 0]].head, *te = q->joint[hero.fore[left]].head;
    P3 pts[2][2] = {{s, e}, {e, w}};
    const float *tops[2] = {ts, te};
    IqmMat *out[2] = {&up, &lo};
    P3 hinge = crs3(sub3(e, s), sub3(w, e));                    /* the elbow bends about this axis: the upper arm rolls with it, not with the hand */
    float hl = sqrtf(dot3(hinge, hinge));
    P3 hx = hl > 0.004f ? mul3(hinge, (dot3(hinge, x) < 0 ? -1.0f : 1.0f) / hl) : x;
    for (int k = 0; k < 2; k++) {
        P3 Y = sub3(pts[k][0], pts[k][1]);
        float len = sqrtf(dot3(Y, Y)) / (k ? FOREARM : UPARM);
        Y = nrm3(Y);
        P3 xr = k ? x : hx, X = nrm3(sub3(xr, mul3(Y, dot3(xr, Y)))), Z = crs3(X, Y), a = pts[k][0];
        Y = mul3(Y, fmaxf(0.7f, fminf(1.6f, len)));       /* the bone spans exactly its two points */
        const float R[3][3] = {{X.x, Y.x, Z.x}, {X.y, Y.y, Z.y}, {X.z, Y.z, Z.z}}, *t = tops[k], av[3] = {a.x, a.y, a.z};
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) (*out[k])[r * 4 + c] = R[r][c];
            (*out[k])[r * 4 + 3] = av[r] - (R[r][0] * t[0] + R[r][1] * t[1] + R[r][2] * t[2]);
        }
    }
    for (int j = 0; j < q->njoint; j++) memcpy(skin[j], up, sizeof(IqmMat));
    armTrunk(skin, left ? 1 : 0);
    /* every joint at or below the forearm follows the forearm */
    for (int j = 0; j < q->njoint; j++)
        for (int p = j; p >= 0; p = q->joint[p].parent)
            if (p == hero.fore[left]) { memcpy(skin[j], lo, sizeof(IqmMat)); break; }
    if (hero.hand[left] >= 0) {                                 /* the hand: back d, fingers f, index to little a; in the model the fingers go to -Y, the index to little is +Z */
        a = nrm3(a);
        d = nrm3(sub3(d, mul3(a, dot3(d, a))));
        P3 f = left ? crs3(a, d) : crs3(d, a), X = left ? mul3(d, -1) : d;
        const float *h = q->joint[hero.hand[left]].head;
        w = add3(add3(w, mul3(d, HAND_D(id))), mul3(f, HAND_F));    /* the hero hand is thicker and longer than the old glove: its palm lies on the handle */
        const float R[3][3] = {{X.x, -f.x, a.x}, {X.y, -f.y, a.y}, {X.z, -f.z, a.z}};
        IqmMat H;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) H[r * 4 + c] = R[r][c];
            H[r * 4 + 3] = (&w.x)[r] - (R[r][0] * h[0] + R[r][1] * h[1] + R[r][2] * h[2]);
        }
        for (int j = 0; j < q->njoint; j++)
            for (int p = j; p >= 0; p = q->joint[p].parent)
                if (p == hero.hand[left]) { memcpy(skin[j], H, sizeof(H)); break; }
        /* the handle of the grip (as gripWrist puts it): centre c, axis hx; the fingers close until their tips touch it */
        float tl = HTILT[id] / DEG, cs = cosf(tl), sn = sinf(tl), rh = HRH[id];
        P3 fh = sub3(mul3(f, cs), mul3(a, sn)), hx = add3(mul3(a, cs), mul3(f, sn));
        P3 wr = sub3(w, add3(mul3(d, HAND_D(id)), mul3(f, HAND_F)));                      /* the wrist as the grip computed it */
        P3 c0 = sub3(add3(wr, mul3(fh, GRIP_Y)), mul3(d, 0.019f + rh));
        int fist = id == H_FENDR || id == H_FENDL || id == H_FENDLF;
        static const float base[3] = {0.9f, 1.1f, 0.8f};
        if (hero.grip[id] >= 0) {                               /* the fingers as hero.blend closed them on this grip */
            float gp[IQM_MAXJOINTS * IQM_POSE];
            IqmMat gs[IQM_MAXJOINTS];
            iqmSample(q, hero.grip[id], 0, 0, gp);
            iqmSkin(q, gp, gs);
            for (int j = 0; j < q->njoint; j++) {
                int on = 0;
                for (int p = q->joint[j].parent; p >= 0; p = q->joint[p].parent)
                    if (p == hero.hand[left]) { on = 1; break; }
                if (on) iqmMul(skin[j], H, gs[j]);
            }
        } else {
        float kf[4], ksum = 0;
        int kn = 0;
        for (int fg = 0; fg < 4; fg++) {                          /* how far each finger closes before its tip touches the handle */
            kf[fg] = -1;
            int jn[3] = {hero.finger[left][fg][0], hero.finger[left][fg][1], hero.finger[left][fg][2]};
            if (jn[0] < 0 || jn[1] < 0 || jn[2] < 0) continue;
            if (fist) { kf[fg] = 1.1f; ksum += 1.1f; kn++; continue; }
            const float *p2 = q->joint[jn[1]].head, *p3 = q->joint[jn[2]].head;
            float tip[3] = {p3[0] + (p3[0] - p2[0]), p3[1] + (p3[1] - p2[1]), p3[2]};
            float best = 0, bd = 1e9f;
            for (float k = 0; k <= 1.5f; k += 0.05f) {
                IqmMat C = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, t, M;
                for (int n = 0; n < 3; n++) {
                    const float *pj = q->joint[jn[n]].head, th = (left ? 1 : -1) * k * base[n], cc = cosf(th), ss_ = sinf(th);
                    const IqmMat Rz = {cc, -ss_, 0, pj[0] - cc * pj[0] + ss_ * pj[1], ss_, cc, 0, pj[1] - ss_ * pj[0] - cc * pj[1], 0, 0, 1, 0};
                    iqmMul(t, C, Rz); memcpy(C, t, sizeof(C));
                }
                iqmMul(M, H, C);
                float tp[3];
                iqmPoint(M, tip, tp);
                P3 tv = sub3(v3(tp[0], tp[1], tp[2]), c0), v = sub3(tv, mul3(hx, dot3(tv, hx)));
                float dist = fabsf(sqrtf(dot3(v, v)) - (rh + 0.006f));
                if (dot3(tv, d) > -0.4f * rh) dist += 1;          /* the tips go round to the far side of the handle */
                if (dist < bd) { bd = dist; best = k; }
            }
            if (bd < 0.5f) { best = fmaxf(best, id == H_FORE ? 1.25f : 0.75f); kf[fg] = best; ksum += best; kn++; }      /* a hand on a grip is always closed */
        }
        for (int fg = 0; fg < 4; fg++) {
            int jn[3] = {hero.finger[left][fg][0], hero.finger[left][fg][1], hero.finger[left][fg][2]};
            if (jn[0] < 0 || jn[1] < 0 || jn[2] < 0) continue;
            float best = kf[fg] >= 0 ? kf[fg] : kn ? ksum / kn : 0.8f;      /* a finger that finds no contact closes like the others */
            IqmMat C = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, t;
            for (int n = 0; n < 3; n++) {
                const float *pj = q->joint[jn[n]].head, th = (left ? 1 : -1) * best * base[n], cc = cosf(th), ss_ = sinf(th);
                const IqmMat Rz = {cc, -ss_, 0, pj[0] - cc * pj[0] + ss_ * pj[1], ss_, cc, 0, pj[1] - ss_ * pj[0] - cc * pj[1], 0, 0, 1, 0};
                iqmMul(t, C, Rz); memcpy(C, t, sizeof(C));
                iqmMul(skin[jn[n]], H, C);
            }
        }
        }
    }
    return heroArmDraw((const IqmMat *)skin, left);
}

/* the surface of mesh i: its own texture, or its flat colour */
static void heroMaterial(int i) {
    if (hero.flags[i] & HM_SKIN) skinOn();
    if (hero.tex[i] || !(hero.flags[i] & HM_SKIN)) worldShaderDetail(0, 0);
    if (!(hero.flags[i] & HM_SKIN)) gloveOff();
    if (hero.tex[i]) { gfxBindTexture(GL_TEXTURE_2D, hero.tex[i]); gfxEnable(GL_TEXTURE_2D); gfxEnable(GL_ALPHA_TEST); gfxAlphaGreater(0.4f); }   /* hair, torn cloth */
    else { gfxDisable(GL_TEXTURE_2D); gfxDisable(GL_ALPHA_TEST); }
    gfxColor3fv(hero.rgb[i]);
    if (hero.arm[i] == 1 && !strncmp(hero.q->mesh[i].name, "hand", 4)) {      /* the steel gauntlet */
        gfxColor3f(hero.rgb[i][0] * 0.5f, hero.rgb[i][1] * 0.5f, hero.rgb[i][2] * 0.5f);
        static const float sp[4] = {0.55f, 0.55f, 0.58f, 1};
        gfxMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, sp);
        gfxMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 38);
        worldShaderDetail(texGet("steel"), 6);
    }
}

/* the meshes of one arm (left: uparmL, forearmL, handL; right: uparmR, sleeveR, the steel gauntlet), skinned by skin */
static int heroArmDraw(const IqmMat *skin, int left) {
    const Iqm *q = hero.q;
    int any = 0;
    for (int i = 0; i < q->nmesh; i++) {
        if (hero.arm[i] != (left ? 2 : 1)) continue;
        const IqmMesh *me = &q->mesh[i];
        for (int v = me->first_vert; v < me->first_vert + me->nvert; v++) iqmVertex(q, skin, v, hero.pos + v * 3, hero.nrm + v * 3);
        any = 1;
    }
    if (!any) return 0;
    gfxArrays(hero.pos, hero.nrm, q->uv, q->nvert);
    if (left) skinOn(); else { worldShaderDetail(0, 0); gloveOff(); }
    for (int i = 0; i < q->nmesh; i++) {
        if (hero.arm[i] != (left ? 2 : 1)) continue;
        heroMaterial(i);
        gfxDrawElements((const unsigned *)(q->tri + q->mesh[i].first_tri * 3), q->mesh[i].ntri * 3);
    }
    gfxArraysEnd();
    gfxDisable(GL_TEXTURE_2D);
    gfxDisable(GL_ALPHA_TEST);
    return 1;
}

/* first person and reflection: arms and weapon as hero.blend's clip of the weapon state has them (tools/gen_hero_actions.py).
 * The clips are posed in front of the eye: the rig's model space is the camera's, with the eye at (0, 1.8, -0.10).
 * dx, dy: sway and breathing; down: 0..1 the weapon lowered. 0 if hero.iqm has no clips */
static P3 jointAt(const IqmMat *skin, int j) {                  /* a joint's head, posed, in model space */
    const float *m = skin[j], *h = hero.q->joint[j].head;
    return v3(m[0] * h[0] + m[1] * h[1] + m[2] * h[2] + m[3], m[4] * h[0] + m[5] * h[1] + m[6] * h[2] + m[7],
              m[8] * h[0] + m[9] * h[1] + m[10] * h[2] + m[11]);
}

/* headset: the clip's arm l re-solved from shoulder s (model space): the hand and the fingers stay as the clip has them,
 * the elbow bends on the clip's side */
static void clipReach(IqmMat *skin, int l, P3 s) {
    const Iqm *q = hero.q;
    int u = hero.upper[l], f = hero.fore[l], h = hero.hand[l];
    if (u < 0 || f < 0 || h < 0) return;
    P3 S = jointAt(skin, u), E = jointAt(skin, f), W = jointAt(skin, h);
    const float *s0 = q->joint[u].head;
    s = add3(s, sub3(S, v3(s0[0], s0[1], s0[2])));               /* the clip's clavicle: the shoulder forward as it reaches */
    float L1 = sqrtf(dot3(sub3(E, S), sub3(E, S))), L2 = sqrtf(dot3(sub3(W, E), sub3(W, E))), d = sqrtf(dot3(sub3(W, s), sub3(W, s)));
    if (d > L1 + L2 - 1e-3f) s = add3(s, mul3(nrm3(sub3(W, s)), d - (L1 + L2 - 1e-3f)));   /* still out of reach: the shoulder goes on, the hand never leaves the wrist */
    P3 sw = sub3(W, s);
    d = fmaxf(fabsf(L1 - L2) + 1e-3f, fminf(L1 + L2 - 1e-3f, sqrtf(dot3(sw, sw))));
    P3 n = nrm3(sw), pole = sub3(E, S);
    pole = sub3(pole, mul3(n, dot3(pole, n)));
    pole = dot3(pole, pole) > 1e-6f ? nrm3(pole) : v3(0, -1, 0);
    float a = (L1 * L1 - L2 * L2 + d * d) / (2 * d);
    P3 E2 = add3(add3(s, mul3(n, a)), mul3(pole, sqrtf(fmaxf(0, L1 * L1 - a * a))));
    IqmMat R, before, t, hand;
    memcpy(hand, skin[h], sizeof hand);
    P3 v0 = sub3(E, S), v1 = sub3(E2, s);
    memcpy(before, skin[u], sizeof before);                      /* the upper arm: shoulder to the new elbow */
    iqmAim(R, (float[3]){v0.x, v0.y, v0.z}, (float[3]){v1.x, v1.y, v1.z}, (float[3]){S.x, S.y, S.z}, (float[3]){s.x, s.y, s.z});
    iqmMul(t, R, skin[u]); memcpy(skin[u], t, sizeof t);
    iqmFollow(q, skin, u, before);
    P3 w0 = sub3(jointAt(skin, h), E2), w1 = sub3(W, E2);
    memcpy(before, skin[f], sizeof before);                      /* the forearm: to the clip's wrist */
    iqmAim(R, (float[3]){w0.x, w0.y, w0.z}, (float[3]){w1.x, w1.y, w1.z}, (float[3]){E2.x, E2.y, E2.z}, (float[3]){E2.x, E2.y, E2.z});
    iqmMul(t, R, skin[f]); memcpy(skin[f], t, sizeof t);
    iqmFollow(q, skin, f, before);
    memcpy(before, skin[h], sizeof before);                      /* the hand as the clip has it, fingers with it */
    memcpy(skin[h], hand, sizeof hand);
    iqmFollow(q, skin, h, before);
}

/* hero.blend's knockdown (up 0), getup (1) or hardland (2) at t seconds, for the camera (src/game.c): drop 0 standing .. 1 lying
 * (the head's height; a little over 1 as the head knocks the ground), tilt the head's turn back (radians, 0.8 lying,
 * below 0 bent forward), both by amount. 0 without the clip, or past its end */
static struct { int kind; float t, amount; } fallNow;            /* the last one played, for the body (fallDraw) */
int heroFall(int up, float t, float amount, float *drop, float *tilt) {
    int c = up == 2 ? hero.land : up ? hero.rise : hero.fall;
    if (!heroLoad() || hero.fall < 0 || c < 0) return 0;
    const Iqm *q = hero.q;
    int h = iqmJoint(q, "head");
    if (h < 0) return 0;
    float pose[IQM_MAXJOINTS * IQM_POSE];
    IqmMat skin[IQM_MAXJOINTS];
    static float endY = -1;
    if (endY < 0) {                                              /* the head lying, once */
        iqmSample(q, hero.fall, (float)(q->anim[hero.fall].n - 1), 0, pose);
        iqmSkin(q, pose, skin);
        endY = jointAt(skin, h).y;
    }
    if (t * 30 > q->anim[c].n - 1) return 0;
    iqmSample(q, c, t * 30, 0, pose);
    iqmSkin(q, pose, skin);
    float y0 = q->joint[h].head[1];
    fallNow.kind = up; fallNow.t = t; fallNow.amount = amount;
    *drop = amount * (y0 - jointAt(skin, h).y) / (y0 - endY);
    *tilt = amount * atan2f(skin[h][9], skin[h][5]);                      /* the head's up (0, 1, 0) turned back, towards +z */
    return 1;
}

#define ARM_DOWN 0.4f                                       /* radians: how far the arms follow the view down; further, the hands end up under the shoulders, against the chest */
/* the weapon clip of this moment, posed (skin) */
static int clipSkin(IqmMat *skin, float down) {
    if (!heroLoad() || hero.weapon < 0 || curWeapon < 0 || curWeapon >= NWEAPONS) return 0;
    const int *c = hero.wclip[curWeapon];
    const Iqm *q = hero.q;
    int clip = c[0];
    float frame = levelTime * 30;
    if (down > 0.001f) { clip = c[1]; frame = down * (float)(q->anim[c[1]].n - 1); }
    else if (wState == WS_FIRE || wState == WS_SWING) { clip = c[2]; frame = weaponT * 60; }   /* the fire and swing clips are keyed at 60 fps */
    else if (wState == WS_RELOAD && curWeapon == 3) {            /* its four pieces lie one after the other in the clip */
        clip = c[3]; frame = weaponT;
        for (int k = 0; k < loadPart; k++) frame += LOAD_T[k];
        frame *= 30;
    }
    else if (wState == WS_RELOAD && c[3] >= 0) { clip = c[3]; frame = weaponT / (curWeapon == 1 ? RELOAD_PISTOL : RELOAD_SHOTGUN) * (float)(q->anim[c[3]].n - 1); }
    if (clip < 0) return 0;
    float pose[IQM_MAXJOINTS * IQM_POSE];
    iqmSample(q, clip, frame, clip == c[0], pose);
    float step = (bobT + 1.5707963f) / 6.2831853f * 20, other[IQM_MAXJOINTS * IQM_POSE];   /* in step with the legs (heroPose) */
    if (clip == c[0] && c[5] >= 0 && gp.amp > 0.01f) {           /* walking: the weapon rides the steps */
        iqmSample(q, c[5], step, 1, other);
        iqmBlend(pose, other, q->njoint, fminf(1, gp.amp) * (1 - gp.load));
    }
    if (clip == c[0] && c[4] >= 0 && gp.run > 0.01f) {           /* sprinting: carried as one runs */
        iqmSample(q, c[4], step, 1, other);
        iqmBlend(pose, other, q->njoint, gp.run);
    }
    float lk = limpK(health) * fminf(1, gp.amp) * (1 - gp.load);
    if (clip == c[0] && c[6] >= 0 && lk > 0.01f) {               /* wounded: the stride breaks on the bad leg */
        iqmSample(q, c[6], step, 1, other);
        iqmBlend(pose, other, q->njoint, lk);
    }
    static float air, vy, landT = 1;                             /* off the ground: the frame by the speed up or down; landing: 8 frames of give */
    static Uint32 last;
    Uint32 now = SDL_GetTicks();
    float dt = last ? fminf(0.05f, (now - last) / 1000.0f) : 0; last = now;
    int up = !playerBody.ground;
    if (!up && air > 0.5f && vy > 0.4f) landT = 0;
    air += ((up ? 1.0f : 0.0f) - air) * fminf(1, dt * 12);
    if (up) vy += (fmaxf(-1, fminf(1, -playerBody.vy / 5)) - vy) * fminf(1, dt * 10);
    landT = fminf(1, landT + dt * 3.5f);
    if (clip == c[0] && c[7] >= 0 && (air > 0.01f || landT < 1)) {
        float w = landT < 1 ? 1 : air;
        iqmSample(q, c[7], landT < 1 ? 20 + 8 * landT : 10 + 10 * vy, 0, other);
        if (landT < 1) w *= 1 - ss(0.75f, 1, landT);
        iqmBlend(pose, other, q->njoint, w);
    }
    iqmSkin(q, pose, skin);
    wpartOk = 1;
    for (int k = 0; k < NWP; k++) {                              /* w^-1 * part: rigid, the inverse is the transpose */
        const float *w = skin[hero.weapon], *p = hero.wpart[k] < 0 ? w : skin[hero.wpart[k]];
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                wpart[k][c * 4 + r] = w[r] * (p[c] - (c == 3 ? w[3] : 0)) + w[4 + r] * (p[4 + c] - (c == 3 ? w[7] : 0)) + w[8 + r] * (p[8 + c] - (c == 3 ? w[11] : 0));
        wpart[k][3] = wpart[k][7] = wpart[k][11] = 0; wpart[k][15] = 1;
    }
    return 1;
}

/* the clip's left arm is the one to draw: the axe and the Colt are one-handed, the body's own arm swings beside them */
static int clipLeft(void) { return (curWeapon >= 2 || (curWeapon == 1 && wState == WS_RELOAD)) && !leftOwn; }

/* 0..1 how much of it is the clip's: around a reload of the Colt and as the shotgun comes and goes it passes from the
 * body's swinging arm to the clip's and back. */
static float leftHold(void) {
    if (curWeapon == 1) return ss(0, 0.30f, weaponT) * (1 - ss(1.28f, RELOAD_PISTOL, weaponT));
    return 1 - ss(0, 1, weaponDown());
}

/* the turn that takes a to b, in a's axes (rotations only) */
static void turnBetween(IqmMat out, const IqmMat a, const IqmMat b) {
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) out[r * 4 + c] = a[r] * b[c] + a[4 + r] * b[4 + c] + a[8 + r] * b[8 + c];
        out[r * 4 + 3] = 0;
    }
}

/* the left arm k of the way from the body's own pose to the clip's (skin), joint by joint: each turns at an even pace
 * about one axis, so the elbow stays a hinge and the wrist between its two poses */
static void leftEase(IqmMat *skin, const IqmMat Pi, float k) {
    const Iqm *q = hero.q;
    const int u = hero.upper[1];
    const float O[3] = {0, 0, 0};
    IqmMat body[IQM_MAXJOINTS], clip[IQM_MAXJOINTS];
    memcpy(clip, skin, sizeof clip);
    for (int j = 0; j < q->njoint; j++) iqmMul(body[j], Pi, bodyEye[inMirror][j]);
    for (int j = u; j < q->njoint; j++) {                        /* parents come before their children */
        int p = j;
        while (p >= 0 && p != u) p = q->joint[p].parent;
        if (p < 0) continue;
        p = q->joint[j].parent;
        const float *h = q->joint[j].head;
        IqmMat a, b, d, r, m;
        if (j == u) { memcpy(a, body[j], sizeof a); memcpy(b, clip[j], sizeof b); }
        else { turnBetween(a, body[p], body[j]); turnBetween(b, clip[p], clip[j]); }
        turnBetween(d, a, b);
        float ax[3] = {d[9] - d[6], d[2] - d[8], d[4] - d[1]}, s = sqrtf(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
        if (s > 1e-5f) {
            for (int i = 0; i < 3; i++) ax[i] /= s;
            iqmRotation(r, ax, atan2f(s, d[0] + d[5] + d[10] - 1) * k, O);
            iqmMul(m, a, r);
        } else memcpy(m, k < 0.5f ? a : b, sizeof m);
        float at[3];
        if (j == u) {                                            /* the shoulder: a little further forward as the clip's arm reaches */
            float s0[3], s1[3];
            iqmPoint(body[j], h, s0); iqmPoint(clip[j], h, s1);
            for (int i = 0; i < 3; i++) at[i] = s0[i] + (s1[i] - s0[i]) * k;
            memcpy(skin[j], m, sizeof m);
        } else {
            iqmPoint(skin[p], h, at);
            iqmMul(skin[j], skin[p], m);
        }
        float *o = skin[j];
        for (int i = 0; i < 3; i++) o[i * 4 + 3] = at[i] - (o[i * 4] * h[0] + o[i * 4 + 1] * h[1] + o[i * 4 + 2] * h[2]);
    }
}

/* arms and weapon of the posed clip in the current frame (the rig's model space); shoulder: the body's, in eye space */
static void clipDraw(IqmMat *skin, const P3 *shoulder) {
    const Iqm *q = hero.q;
    /* the arms hang from the body: its own clavicles, and each arm reaches the clip's hand (headset: the controller's) from
     * the body's shoulder exactly, whatever the smoothing above or the controller do: the hand stays, the arm follows */
    IqmMat P, Pi;
    glMat(P);                                                    /* clip -> eye, rigid: the inverse is the transpose */
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) Pi[r * 4 + c] = P[c * 4 + r];
        Pi[r * 4 + 3] = -(P[r] * P[3] + P[4 + r] * P[7] + P[8 + r] * P[11]);
    }
    for (int l = 0; l < 1 + clipLeft(); l++) {
        P3 b = shoulder[l];
        P3 bl = v3(Pi[0] * b.x + Pi[1] * b.y + Pi[2] * b.z + Pi[3], Pi[4] * b.x + Pi[5] * b.y + Pi[6] * b.z + Pi[7], Pi[8] * b.x + Pi[9] * b.y + Pi[10] * b.z + Pi[11]);
        const float *s0 = q->joint[hero.upper[l]].head;
        P3 off = sub3(jointAt(skin, hero.upper[l]), v3(s0[0], s0[1], s0[2]));   /* clipReach adds the clip's clavicle back: take it off */
        armTrunk(skin, l);
        clipReach(skin, l, sub3(bl, off));
        if (l && leftHold() < 1 && (inMirror || bodyShoulderOk)) leftEase(skin, Pi, leftHold());
    }
    heroArmDraw((const IqmMat *)skin, 0);
    if (clipLeft()) heroArmDraw((const IqmMat *)skin, 1);
    const float *m = skin[hero.weapon];
    const GLfloat g[16] = {m[0], m[4], m[8], 0, m[1], m[5], m[9], 0, m[2], m[6], m[10], 0, m[3], m[7], m[11], 1};
    gfxMultMatrixf(g);
    weaponAnim();
}

static int heroClipArms(float dx, float dy, float down) {
    IqmMat skin[IQM_MAXJOINTS];
    if (!clipSkin(skin, down)) return 0;
    gfxPushMatrix();
    gfxLoadIdentity();                                           /* the clips have the weapon's placement in front of the eye */
    int vr = eye && eye->hand;
    if (vr) {                                                    /* headset: the clip's camera on the controller, less the desktop's offset (gen_hero_actions.py BASE) */
        gfxMultMatrixf(eye->hand);
        gfxTranslatef(-0.16f, 0.115f, 0.40f);
    } else {
        if (eye) gfxTranslatef(-eye->x, 0, 0);                   /* headset: this eye's side of the head */
        /* desktop: the whole clip, rigid, turns about the body's right shoulder as the view pitches: arms and wrists stay as
         * hero.blend has them, the shoulder joint stays on the body (looking ahead the shift is nil: EYE puts the clip's shoulders
         * on the body's); the clavicles below are the body's own */
        P3 S = add3(jointAt(skin, hero.upper[0]), v3(0, -1.786f, 0.10f));   /* the clip's right shoulder, eye space */
        static P3 sh;                                            /* eased in with the pitch and smoothed: the body's shoulder bobs with every step, the weapon must not shake with it */
        static Uint32 last;
        Uint32 now = SDL_GetTicks();
        P3 to = sub3(shoulderE[0], S);                           /* at every pitch: the arm turns about the body's shoulder */
        sh = lerp3(sh, to, fminf(1, (now - last) / 1000.0f * 6)); last = now;
        /* looking down, the arms swing down about the shoulder only so far (ARM_DOWN): further down the eyes go, not the
         * arms; the weapon stays low in front of the body, as a man holds it looking at his feet */
        float over = (fmaxf(0, pitch - ARM_DOWN) - 0.25f * fmaxf(0, -pitch)) * DEG;   /* looking up the weapon rises three quarters as much: shouldered, its stock stays at the shoulder, away from the face */
        gfxTranslatef(dx + sh.x + S.x, dy + sh.y + S.y, sh.z + S.z);
        gfxRotatef(over, 1, 0, 0);
        gfxTranslatef(-S.x, -S.y, -S.z);
    }
    gfxTranslatef(0, -1.786f, 0.10f);                            /* the eye of the clips (EYE, gen_hero_actions.py) */
    clipDraw(skin, bodyShoulderOk ? bodyShoulder : shoulderE);
    gfxPopMatrix();
    worldShaderDetail(0, 0);
    gloveOff();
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

static int heroShown(int f, int mirror, int arms) {
    if (!arms && ((f & HM_HIDE) || ((f & HM_LEFT) && clipLeft()))) return 0;
    return !((f & HM_HEAD) && !mirror) && !((f & HM_BLOOD) && health >= 70 && hurtT <= 0) && !((f & HM_DRIP) && health >= 40);
}

/* the posed body, in the current GL frame; arms: both its own, no weapon in them */
static void heroSkinDraw(IqmMat *skin, int mirror, int arms) {
    const Iqm *q = hero.q;
    /* the weapon arms start from these shoulders */
    GLfloat mv[16];
    gfxGetFloatv(GL_MODELVIEW_MATRIX, mv);
    for (int l = 0; l < 2; l++) {
        float p[3];
        iqmPoint(skin[hero.upper[l]], q->joint[hero.upper[l]].head, p);
        P3 *dst = mirror ? &shoulderE[l] : &bodyShoulder[l];
        *dst = v3(mv[0] * p[0] + mv[4] * p[1] + mv[8] * p[2] + mv[12], mv[1] * p[0] + mv[5] * p[1] + mv[9] * p[2] + mv[13],
                          mv[2] * p[0] + mv[6] * p[1] + mv[10] * p[2] + mv[14]);
    }
    if (!mirror) bodyShoulderOk = 1;
    IqmMat e;
    glMat(e);
    for (int j = 0; j < q->njoint; j++) iqmMul(bodyEye[mirror][j], e, skin[j]);

    for (int i = 0; i < q->nmesh; i++) {                        /* skin the visible meshes, then upload once */
        const IqmMesh *me = &q->mesh[i];
        int f = hero.flags[i];
        if (!heroShown(f, mirror, arms)) continue;
        for (int v = me->first_vert; v < me->first_vert + me->nvert; v++)
            iqmVertex(q, (const IqmMat *)skin, v, hero.pos + v * 3, hero.nrm + v * 3);
    }
    gfxArrays(hero.pos, hero.nrm, q->uv, q->nvert);
    for (int i = 0; i < q->nmesh; i++) {
        const IqmMesh *me = &q->mesh[i];
        int f = hero.flags[i];
        if (!heroShown(f, mirror, arms)) continue;
        heroMaterial(i);
        if (f & HM_BLOOD) metalSpec();                          /* wet */
        gfxPushMatrix();
        if (f & HM_DRIP) gfxTranslatef(0, -0.45f * fmodf(levelTime / 0.75f, 1), 0);
        gfxDrawElements((const unsigned *)(q->tri + me->first_tri * 3), me->ntri * 3);
        gfxPopMatrix();
    }
    gfxArraysEnd();
    gfxDisable(GL_TEXTURE_2D);
    gfxDisable(GL_ALPHA_TEST);
    worldShaderDetail(0, 0);
    gloveOff();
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

    float shrug = curWeapon >= 2 ? 15 * (1 - gp.run) * (1 - ss(0, 1, weaponDown())) : 0;
    if (shrug > 0.1f) {                                         /* the shotgun shouldered: the right shoulder comes up to the stock, as a shooter's does */
        int c = q->joint[hero.upper[0]].parent;
        const float *h = q->joint[c].head;
        IqmMat r, t;
        gfxPushMatrix();
        gfxLoadIdentity();
        gfxTranslatef(h[0], h[1], h[2]); gfxRotatef(shrug, 0, 0, 1); gfxTranslatef(-h[0], -h[1], -h[2]);
        glMat(r);
        gfxPopMatrix();
        iqmMul(t, r, skin[c]);
        heroPut(skin, c, t);
    }
    heroSkinDraw(skin, mirror, 0);
}

/* the weapon and its arms in the reflection: the same clips of hero.blend, on the reflected body */
static void mirrorWeapon(void) {
    IqmMat skin[IQM_MAXJOINTS];
    if (!clipSkin(skin, weaponDown())) return;
    P3 S = jointAt((const IqmMat *)skin, hero.upper[0]);
    float over = fmaxf(0, pitch - ARM_DOWN) - 0.25f * fmaxf(0, -pitch);       /* as in heroClipArms */
    gfxPushMatrix();
    gfxTranslatef(S.x, S.y, S.z);                               /* on the leaning torso, about the shoulder: the weapon points where you look */
    gfxRotatef(-gp.twist, 0, 1, 0);
    gfxRotatef(gp.lean + mirrorLean() - (pitch - over) * DEG, 1, 0, 0);
    gfxTranslatef(-S.x, -S.y, -S.z);
    inMirror = 1;
    clipDraw(skin, shoulderE);
    inMirror = 0;
    gfxPopMatrix();
    worldShaderDetail(0, 0);
    gloveOff();
}

/* ---- on the ground: the body as hero.blend has it (knockdown, the fight under the dog, getup, hardland), the eyes at the camera ---- */
float heldPull[3], fallYaw;
const Mon *pullMon;
static float fight, fightF;                                  /* 0..1 the fight over the knockdown's end; its frame */

int heroLying(void) { return bodyDown && fallNow.kind != 2; }

static int fallSkin(IqmMat *skin, float root[3]) {
    if (!heroLoad() || hero.fall < 0) return 0;
    const Iqm *q = hero.q;
    float pose[IQM_MAXJOINTS * IQM_POSE], other[IQM_MAXJOINTS * IQM_POSE];
    int c = fallNow.kind == 2 ? hero.land : fallNow.kind ? hero.rise : hero.fall;
    iqmSample(q, c, fminf(fallNow.t * 30, (float)(q->anim[c].n - 1)), 0, pose);
    if (fallNow.kind == 2) {
        iqmSample(q, hero.clip[HC_IDLE], levelTime * 30, 1, other);
        iqmBlend(pose, other, q->njoint, 1 - fallNow.amount);
    } else if (fight > 0.01f && hero.mauled >= 0) {
        iqmSample(q, hero.mauled, fightF, 0, other);
        float u = 1 - shoveT / 0.4f;
        if (shoveT > 0 && hero.punch >= 0) {                     /* the blow: the left arm only, the rest goes on struggling */
            float blow[IQM_MAXJOINTS * IQM_POSE], w = fminf(1, fminf(u / 0.15f, (1 - u) / 0.15f));
            iqmSample(q, hero.punch, u * (float)(q->anim[hero.punch].n - 1), 0, blow);
            for (int j = hero.upper[1]; j >= 0 && j < q->njoint; j++) {
                int k = j;
                while (k >= 0 && k != hero.upper[1]) k = q->joint[k].parent;
                if (k >= 0) iqmBlend(other + j * IQM_POSE, blow + j * IQM_POSE, 1, w);
            }
        }
        iqmBlend(pose, other, q->njoint, fight);
    }
    iqmSkin(q, pose, skin);
    static const float EYES[3] = {0, 1.70f, -0.11f};             /* between hero.blend's eyes */
    float e[3], cy = cosf(fallYaw), sy = sinf(fallYaw);
    iqmPoint(skin[iqmJoint(q, "head")], EYES, e);
    root[0] = playerX - (cy * e[0] + sy * e[2]); root[1] = camY - e[1]; root[2] = playerZ - (-sy * e[0] + cy * e[2]);
#ifdef QUEST
    if (eye && eye->view) {                                      /* headset: under the real head */
        const float *v = eye->view;
        float lx = -(v[0] * v[12] + v[1] * v[13] + v[2] * v[14]), lz = -(v[8] * v[12] + v[9] * v[13] + v[10] * v[14]);
        root[0] += cosf(eye->yaw) * lx + sinf(eye->yaw) * lz; root[2] += -sinf(eye->yaw) * lx + cosf(eye->yaw) * lz;
    }
#endif
    return 1;
}

static void fallDraw(int mirror) {
    IqmMat skin[IQM_MAXJOINTS];
    float root[3];
    if (!fallSkin(skin, root)) return;
    gfxTranslatef(root[0], root[1], root[2]);
    gfxRotatef(fallYaw * DEG, 0, 1, 0);
    heroSkinDraw(skin, mirror, heroLying());
}

/* the dog on top of you: puts it (heldPull) where tools/gen_dog_fight.py posed it, in the same frame as the body, so that
 * the forearm is in its jaws. Before drawing the world */
void fendTrack(void) {
    static Uint32 last;
    Uint32 now = SDL_GetTicks();
    float dt = last ? fminf(0.05f, (now - last) / 1000.0f) : 0.016f;
    last = now;
    if (state != ST_PLAY) return;
    Mon *dg = heldDog();
    IqmMat skin[IQM_MAXJOINTS];
    float root[3];
    if (dg) { fight = fightIn(dg); fightF = fightFrame(dg); }
    else fight *= expf(-dt * 9);
    if (dg && fallSkin(skin, root)) {
        static const float D[3] = FIGHT_DOG;
        float cy = cosf(fallYaw), sy = sinf(fallYaw);
        const float at[3] = {root[0] + cy * D[0] + sy * D[2] - dg->x, root[1] + D[1] - 0.02f - dg->y, root[2] - sy * D[0] + cy * D[2] - dg->z};
        /* until then you fall together: its mouth already on the forearm, a hand's breadth past the middle */
        P3 e = jointAt((const IqmMat *)skin, hero.fore[0]), w = jointAt((const IqmMat *)skin, hero.hand[0]), b = lerp3(e, w, 0.7f);
        float mo[3], k = fminf(1, (PIN_TIME - dg->pin) / 0.12f);
        const float arm[3] = {root[0] + cy * b.x + sy * b.z, root[1] + b.y, root[2] - sy * b.x + cy * b.z};
        heldPull[0] = heldPull[1] = heldPull[2] = 0;
        pullMon = dg;
        dogMouth(dg, mo);
        for (int i = 0; i < 3; i++) heldPull[i] = k * ((arm[i] - mo[i]) * (1 - fight) + at[i] * fight);
    } else {                                 /* released: goes back where it really is, without a jump */
        for (int i = 0; i < 3; i++) heldPull[i] *= expf(-dt * 10);
        if (fabsf(heldPull[0]) + fabsf(heldPull[1]) + fabsf(heldPull[2]) < 1e-3f) pullMon = 0;
    }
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
    if (bodyDown) {
        fallDraw(mirror);
        gfxPopMatrix();
        worldShaderEnd();
        gfxDisable(GL_COLOR_MATERIAL);
        gfxDisable(GL_LIGHTING);
        gfxShadeModel(GL_FLAT);
        return;
    }
    float hox = 0, hoz = 0;
#ifdef QUEST
    if (!mirror && eye && eye->view) {          /* headset: the body stands under the real head, not under the room's origin */
        const float *v = eye->view;
        float lx = -(v[0] * v[12] + v[1] * v[13] + v[2] * v[14]), lz = -(v[8] * v[12] + v[9] * v[13] + v[10] * v[14]);
        hox = cosf(eye->yaw) * lx + sinf(eye->yaw) * lz; hoz = -sinf(eye->yaw) * lx + cosf(eye->yaw) * lz;
    }
#endif
    gfxTranslatef(playerX + hox, camY - EYE_H + bodyLift, playerZ + hoz);     /* feet: follows jump and terrain */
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
    float face = playerYaw + 3.14159265f;
    LegFrame fr = {playerX + cosf(playerYaw) * ox + sinf(playerYaw) * (BODYZ + oz), camY - EYE_H + bodyLift, playerZ - sinf(playerYaw) * ox + cosf(playerYaw) * (BODYZ + oz), playerBody.y, face, 0, 0};
    LegPose leg[2], tuck[2];
    float drop = legsWalk(&fr, lg, &gait, 2, bobT, playerBody.vx, playerBody.vz, moving, leg) * (1 - air);
    legsLoose(lg, 2, 0.26f, -0.18f, tuck);
    legsBlend(leg, tuck, 2, air);
    gfxTranslatef(0, -drop, 0);                         /* the pelvis drops, and the whole body with it */
    gfxPushMatrix();
    gfxTranslatef(0, 0, BODYZ);
    heroDraw(mirror, lg, leg, moving);
    gfxPopMatrix();
    if (mirror) {
        gfxPushMatrix();
        gfxTranslatef(0, 0, BODYZ);
        torsoPose(0.04f);
        rotXAt(WAIST, 0.04f, -mirrorLean());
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
