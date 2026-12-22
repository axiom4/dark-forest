/* GLOBAL STATE, COMBAT AND UPDATE
 *
 * Actions with realistic timing:
 *  - weapons as state machines: shot → fire rate, emptying magazine, reload
 *    with fixed timings (sounds and animation follow the same timings),
 *    weapon switch (lower / draw), axe with wind-up → impact →
 *    recovery (damage lands on impact, not on click)
 *  - player and monsters choose the wanted velocity, physics.c moves them
 *  - monsters that telegraph the attack (wind up, then strike: if you
 *    move in time you dodge), stagger when hit, get pushed by the
 *    blow, fall in the direction of the blow and stay down. */
#include "forest.h"

/* ------------------------------------------------------------------ */
/* GLOBAL STATE                                                        */

Mon mons[MAXMON];      int nmon;
int horde;
static float hordeT;              /* seconds since the last soul of the previous one */
Pickup picks[MAXPICK]; int npick;
Door doors[MAXDOOR];   int ndoor;
Proj projs[MAXPROJ];   int nproj;

float playerX, playerZ, playerYaw, pitch;
float health, bullets, shells;
int curWeapon;
float atkCd, atkAnim, flashT, bobT, hurtT, levelTime;
GameState state = ST_TITLE;
float musicTension;
float rayHX, rayHY, rayHZ;
float jumpY;
static float eyeY, knee, kneeV;   /* foot height as seen by the eyes; knees: spring */
static float landT = -1, landS;  /* a drop from a height: seconds into hero.blend's hardland, -1 when not playing; how deep 0..1 */
float bodyLift; int bodyDown;                  /* the camera drops 1.45 m when you are knocked down: the body does not go with it */
static float downT, downK;        /* knocked down: seconds left; 0..1 how far down you are (camera) */
float fendK, shoveT, shoveAmp, biteT, struggleK;
static int held;                  /* a hand holds you by the ankle */
Grab grabs[MAXGRAB];
static float grabT = 25;          /* next hands from the ground */
static void knockDown(float ux, float uz);
static int shootGrab(float dx, float dz, float slope, float dist, int dmg);

int wState, nextWeapon, shotSerial;
float weaponT;
int magAmmo[NWEAPONS] = {0, MAG_PISTOL, MAG_SHOTGUN, MAG_DEFENDER};
int loadPart;
const float LOAD_T[4] = {0.4f, 0.6f, 0.8f, 0.4f};
static int loadShot;              /* trigger pressed while loading: finish this shell, then fire */
float viewKick, viewRoll, shake, stamina = 1, speedNow, limpDip;
int sprinting;

char hudMsg[80];
float msgT;

/* ------------------------------------------------------------------ */
/* MONSTER STATS: assets/models/monsters/<name>.stats, key value */

MonStats monStats[NMONTYPES];

int loadMonStats(void) {
    static const char *keys[] = {"health", "speed", "sight", "reach", "projspeed", "windup", "cooldown",
                                 "damage", "knockback", "stagger", "attack", "ghost", "fly", "altitude",
                                 "flutter", "drain", "mass", "radius", "height", "accel", "perch"};
    enum { NK = sizeof(keys) / sizeof(*keys) };
    int ok = 1;
    for (int t = 0; t < NMONTYPES; t++) {
        char path[160], line[256];
        snprintf(path, sizeof(path), "assets/models/monsters/%s.stats", monName(t));
        FILE *f = fopen(path, "r");
        if (!f) { fprintf(stderr, "missing %s\n", path); ok = 0; continue; }
        MonStats *S = &monStats[t];
        float *fv[] = {&S->health, &S->speed, &S->sight, &S->reach, &S->projspeed, &S->windup,
                       &S->cooldown, &S->damage, &S->knockback};
        int seen[NK] = {0}, ln = 0;
        while (fgets(line, sizeof(line), f)) {
            ln++;
            char k[32], v[32];
            int got = sscanf(line, "%31s %31s", k, v);
            if (got < 1 || k[0] == '#') continue;
            if (got < 2) { fprintf(stderr, "%s:%d: '%s' without a value\n", path, ln, k); ok = 0; continue; }
            int i = 0;
            while (i < NK && strcmp(k, keys[i])) i++;
            if (i == NK) { fprintf(stderr, "%s:%d: unknown key '%s'\n", path, ln, k); ok = 0; continue; }
            seen[i] = 1;
            char *e;
            float x = strtof(v, &e);
            int num = *e == 0;
            if (i == 10) {                                    /* attack */
                if (!strcmp(v, "ranged")) S->ranged = 1;
                else if (!strcmp(v, "melee")) S->ranged = 0;
                else { fprintf(stderr, "%s:%d: attack is either ranged or melee\n", path, ln); ok = 0; }
            } else if (!num || !(x >= 0 && x <= 1000)) {         /* the negation also stops nan */
                fprintf(stderr, "%s:%d: invalid value for '%s'\n", path, ln, k); ok = 0;
            } else if (i == 9) S->stagger = x != 0;
            else if (i == 11) S->ghost = x != 0;
            else if (i == 12) S->fly = x != 0;
            else if (i == 13) S->altitude = x;
            else if (i == 14) S->flutter = x;
            else if (i == 15) S->drain = x;
            else if (i == 16) S->mass = x;
            else if (i == 17) S->radius = x;
            else if (i == 18) S->height = x;
            else if (i == 19) S->accel = x;
            else if (i == 20) S->perch = x != 0;
            else *fv[i] = x;
        }
        fclose(f);
        for (int i = 0; i < NK; i++)
            if (!seen[i]) { fprintf(stderr, "%s: missing '%s'\n", path, keys[i]); ok = 0; }
        if (S->health < 1 || S->speed <= 0 || S->windup <= 0 || S->cooldown <= 0 || (S->ranged && S->projspeed <= 0) ||
            S->mass <= 0 || S->height <= 0 || S->accel <= 0 || S->radius <= 0 || S->radius > 1) {
            fprintf(stderr, "%s: health >= 1; speed, windup, cooldown, mass, height, accel (and projspeed if ranged) > 0; "
                            "radius between 0 and 1\n", path);
            ok = 0;
        }
    }
    return ok;
}

/* targetable: out of the ground and (if wraith) not incorporeal */
static int solid(Mon *m) {
    if (!m->alive || m->rise > 0.5f) return 0;
    return !monStats[m->type].ghost || wraithVis(m) > 0.5f;
}

/* ------------------------------------------------------------------ */
/* COMBAT                                                              */

Mon *nearestMon(float x, float z, float maxd) {
    Mon *best = 0; float bd = maxd;
    for (int i = 0; i < nmon; i++) {
        if (!solid(&mons[i])) continue;
        float dx = mons[i].x - x, dz = mons[i].z - z;
        float d = sqrtf(dx * dx + dz * dz);
        if (d < bd) { bd = d; best = &mons[i]; }
    }
    return best;
}

void damageMon(Mon *m, int dmg) {
    float g = groundH(m->x, m->z);
    float dx = m->x - playerX, dz = m->z - playerZ, d = sqrtf(dx * dx + dz * dz);
    if (d < 0.01f) d = 0.01f;
    m->hp -= dmg;
    m->seen = 1;
    for (int i = 0; i < nmon; i++) {                  /* a shot wakes the pack around it */
        float ax = mons[i].x - m->x, az = mons[i].z - m->z;
        if (mons[i].alive && ax * ax + az * az < 15 * 15) mons[i].seen = 1;
    }
    /* push in the direction of the blow; strong hits interrupt the attack */
    float push = dmg * monStats[m->type].knockback;
    bodyPush(&m->b, dx / d * push, dz / d * push);
    float v = sqrtf(m->vx * m->vx + m->vz * m->vz);   /* pellets add up: beyond 7 m/s it would fly away */
    if (v > 7) { m->vx *= 7 / v; m->vz *= 7 / v; }
    m->pain = 0.15f + dmg * 0.012f;
    if (dmg >= 9 && m->wind > 0 && rndf() < 0.7f) m->wind = 0;
    if (!monStats[m->type].ghost) fxBurst(FX_ICHOR, m->x, g + 1.2f, m->z, 6 + dmg / 2);
    if (m->hp <= 0) {
        m->alive = 0;
        m->die = monStats[m->type].ghost ? 1.5f : DIE_TIME;
        if (!monStats[m->type].ghost) {               /* limp body: falls with the momentum it has */
            m->limp = m->mode == BODY_FLY ? LIMP_TUMBLE : LIMP_FALL;
            m->ground = m->mode != BODY_FLY;
            m->mode = BODY_WALK; m->brake = 6;
            if (m->limp == LIMP_TUMBLE) m->r = 0.4f;   /* wings spread */
            m->tvx += dx / d * 0.8f; m->tvz += dz / d * 0.8f;
            if (m->quad) {
                float c = cosf(m->faceA), s = -sinf(m->faceA), t = m->tx * c + m->tz * s;
                if ((fabsf(t) > 0.05f ? t : dx * c + dz * s) < 0) { c = -c; s = -s; }
                m->sx = c; m->sz = s;
                m->tvx = c * 1.5f; m->tvz = s * 1.5f;
            }
            m->face = m->faceA;
            if (m->limp == LIMP_FALL) monHead(m->type, m->head, &m->headR, m->horn);
            float shx, shy, arm, fore;
            if (monArm(m->type, &shx, &shy, &arm, &fore)) bodyLimbs(&m->b, arm, fore, shx, shy, m->faceA);
        }
        m->wx = m->wy = m->wz = 0;
        m->wind = 0; m->strike = 0;
        fxBurst(FX_SOUL, m->x, g + 0.4f, m->z, monStats[m->type].ghost ? 40 : 12);
        sfxDie(m->type, m->x, m->z);
    } else {
        if (rndf() < 0.35f) sfxGroan(m->type, m->x, m->z);
    }
}

/* 3D hitscan: starts at the eyes (camY) and drops `slope` m per meter
 * (tangent of pitch: > 0 you look down). Returns the monster hit
 * (or 0); *wall = it touched an obstacle or the ground. Passes over props
 * lower than the shot (tombstones, boulders) and above or below monsters. Impact in
 * rayHX/rayHY/rayHZ. */
#define AIM_PAD 0.15f                                   /* vertical tolerance on the body (m) */
Mon *rayHit(float ox, float oz, float dx, float dz, float slope, float range, int *wall) {
    Mon *best = 0; float bt = range, te = range;     /* te: where the ray enters the body of the nearest one */
    static float spLo[MAXMON], spHi[MAXMON];          /* vertical extent in the current pose */
    for (int i = 0; i < nmon; i++) if (solid(&mons[i])) monSpan(&mons[i], &spLo[i], &spHi[i]);
    *wall = 0;
    rayHX = ox + dx * range; rayHZ = oz + dz * range;
    rayHY = camY - range * slope;
    for (int i = 0; i < nmon; i++) {                  /* the nearest monster on the line (once, not at every step) */
        Mon *m = &mons[i];
        if (!solid(m)) continue;
        float ex = m->x - ox, ez = m->z - oz;
        float t = ex * dx + ez * dz;
        if (t < 0 || t > bt) continue;
        float cx = ox + dx * t - m->x, cz = oz + dz * t - m->z, yt = camY - t * slope;
        if (cx * cx + cz * cz < 0.65f && yt > m->y + spLo[i] - AIM_PAD && yt < m->y + spHi[i] + AIM_PAD) { bt = t; best = m; te = fmaxf(0, t - sqrtf(0.65f - (cx * cx + cz * cz))); }
    }
    for (float s = 0.3f; s < te || (!best && s <= range); s += 0.25f) {   /* walls before the body (or in range) take the shot */       /* a wall before it takes the shot */
        float x = ox + dx * s, z = oz + dz * s, y = camY - s * slope, g = groundH(x, z);
        if (y < g || !cellFreeH(x, z, y - g)) { *wall = 1; rayHX = x; rayHZ = z; rayHY = fmaxf(y, g + 0.05f); best = 0; break; }
    }
    if (best) {
        *wall = 0; rayHX = ox + dx * bt; rayHZ = oz + dz * bt;
        int b = (int)(best - mons);
        rayHY = fminf(best->y + spHi[b], fmaxf(best->y + spLo[b], camY - bt * slope));
    }
    return best;
}

static void impact(Mon *m, int wall) {
    if (m) { sfxHit(rayHX, rayHY, rayHZ); return; }
    if (!wall) return;
    fxBurst(FX_SPARK, rayHX, rayHY, rayHZ, 6);
    sfxImpact(surfaceStone(rayHX, rayHZ), rayHX, rayHY, rayHZ);
}

/* ------------------------------------------------------------------ */
/* WEAPONS                                                             */

static void setW(int s) { wState = s; weaponT = 0; }

int owned[NWEAPONS] = {1, 1};

void requestWeapon(int w) {
    if (w < 0 || w >= NWEAPONS || !owned[w] || state != ST_PLAY || downT > 0) return;   /* on the ground the hands are on the dog */
    /* during a switch or swing it is queued (also to go back to the current weapon) */
    if (wState == WS_DOWN || wState == WS_UP || wState == WS_SWING) { nextWeapon = w; return; }
    if (w == curWeapon) return;
    nextWeapon = w;
    setW(WS_DOWN);                                    /* cancels the reload too */
}

/* magazine size, reserve and reload time of the firearms (1 pistol, 2 shotgun, 3 defender) */
static int capOf(int w) { return w == 1 ? MAG_PISTOL : w == 2 ? MAG_SHOTGUN : MAG_DEFENDER; }
static float *resOf(int w) { return w == 1 ? &bullets : &shells; }

void reloadWeapon(void) {
    if (wState != WS_READY || curWeapon == 0 || downT > 0) return;
    if (magAmmo[curWeapon] >= capOf(curWeapon) || *resOf(curWeapon) <= 0) return;
    setW(WS_RELOAD);
    if (curWeapon == 3) loadPart = loadShot = 0;     /* its sounds come shell by shell (loadShells) */
    else sfxReload(curWeapon);
}

/* the Defender is loaded one shell at a time: each counts once it is in, and the trigger stops the loading */
static void loadShells(float dt) {
    if (loadPart == 2 && weaponT - dt < 0.24f && weaponT >= 0.24f) sfxPump();
    if (weaponT < LOAD_T[loadPart]) return;
    weaponT = 0;
    if (loadPart == 3) {
        setW(WS_READY);
        if (loadShot) fireWeapon();
        return;
    }
    if (loadPart == 1 && magAmmo[3] == 0) { loadPart = 2; return; }     /* empty chamber: the first shell is racked in, the tube then takes 8 more */
    if (loadPart) { magAmmo[3]++; shells--; }
    loadPart = magAmmo[3] == 0 || (magAmmo[3] < MAG_DEFENDER && shells >= 1 && !loadShot) ? 1 : 3;
    if (loadPart == 1) sfxReload(3);
}

Mon *heldDog(void) {
    if (downT <= 0) return 0;
    for (int i = 0; i < nmon; i++)
        if (mons[i].alive && mons[i].quad && mons[i].pin > 0) return &mons[i];
    return 0;
}

/* you shake the dog off: you hurl it back, it will attack again after a pause */
static void throwDog(Mon *m) {
    float dx = m->x - playerX, dz = m->z - playerZ, d = fmaxf(0.3f, sqrtf(dx * dx + dz * dz));
    m->pin = 0; m->pain = 0.5f; m->atk = fmaxf(m->atk, 1.2f);
    m->x += dx / d * 0.6f; m->z += dz / d * 0.6f;              /* its head was on top of you: move it away at once, or you pass through it getting up */
    if (m == pullMon) { heldPull[0] -= dx / d * 0.6f; heldPull[2] -= dz / d * 0.6f; }   /* no jump where visible: the drawing catches up */
    bodyPush(&m->b, dx / d * 220, dz / d * 220);
    damageMon(m, 4);
    downT = fminf(downT, 0.6f);                  /* you get up */
    shoveT = 0.4f; shoveAmp = 1; struggleK = 0;
    shake += 0.15f;
    sfxShove(1, m->x, m->z);
}

/* on the ground with the dog on top: each attack press is a yank on its neck. The
 * yanks fill the effort (which also rises by itself, slowly): at 1 you
 * throw it off. With no dog, attack is just the arm gesture */
static void shove(void) {
    if (shoveT > 0.2f) return;                   /* one yank at a time, but you can mash */
    Mon *m = heldDog();
    shoveT = 0.4f; shoveAmp = m ? 0.35f : 1;
    sfxShove(0, m ? m->x : 0, m ? m->z : 0);
    if (!m) return;
    struggleK += 0.06f;
    shake += 0.05f;
}

void fireWeapon(void) {
    if (downT > 0) { shove(); return; }
    if (wState == WS_RELOAD && curWeapon == 3) loadShot = 1;
    if (wState != WS_READY || sprinting) return;
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw);

    if (curWeapon == 0) {                       /* AXE: the blow lands on impact */
        setW(WS_SWING);
        sfxAxe();
        return;
    }
    if (cfg.god) magAmmo[curWeapon] = capOf(curWeapon);   /* never empties */
    if (magAmmo[curWeapon] <= 0) {                   /* dry fire: click, then reload */
        sfxDryFire();
        if (curWeapon == 3) reloadWeapon();          /* its fire clip racks the forend: not on a click */
        else setW(WS_FIRE);
        return;
    }
    magAmmo[curWeapon] -= !cfg.god;
    shotSerial++;
    atkAnim = 1;
    int wall;
    float aim = pitch - viewKick, yaw0 = playerYaw;   /* where the crosshair looks now, before this shot's recoil */
#ifdef QUEST
    { float ay, ap; if (xrAim(&ay, &ap)) { yaw0 = ay; aim = ap; } }       /* in the headset the shot goes where the controller points */
#endif
    float steady = 1; int hard = 0;             /* two hands on the weapon: half the spread, a third more damage */
#ifdef QUEST
    if (xrTwoHand()) steady = 0.5f, hard = 1;
#endif
    if (curWeapon == 1) {                       /* PISTOL */
        flashT = 0.06f; sfxShot(); inputRumble(0.35f, 70);
        viewKick += 0.035f; shake += 0.05f;
        float a = yaw0 + (rndf() - 0.5f) * 0.02f * steady, e = aim + (rndf() - 0.5f) * 0.02f * steady;
        Mon *m = rayHit(playerX, playerZ, -sinf(a), -cosf(a), tanf(e), 40, &wall);
        if (shootGrab(-sinf(a), -cosf(a), tanf(e), hypotf(rayHX - playerX, rayHZ - playerZ), 12)) m = 0, wall = 0;   /* the hand is closer */
        if (m) damageMon(m, hard ? 16 : 12);
        impact(m, wall);
    } else {                                    /* SHOTGUN, DEFENDER: 7 pellets */
        flashT = 0.08f; sfxShotgun(); inputRumble(0.9f, 160);
        viewKick += 0.09f; shake += 0.22f;
        bodyPush(&playerBody, -fx * 96, -fz * 96);      /* the recoil pushes you back */
        for (int p = 0; p < 7; p++) {
            float a = yaw0 + (rndf() - 0.5f) * 0.15f * steady, e = aim + (rndf() - 0.5f) * 0.1f * steady;   /* spread wider than tall */
            Mon *m = rayHit(playerX, playerZ, -sinf(a), -cosf(a), tanf(e), 24, &wall);
            if (shootGrab(-sinf(a), -cosf(a), tanf(e), hypotf(rayHX - playerX, rayHZ - playerZ), 8)) m = 0, wall = 0;
            if (m) damageMon(m, hard ? 11 : 8);
            if (p < 3) impact(m, wall);
        }
    }
    setW(WS_FIRE);
}

static void updateWeapon(float dt) {
    weaponT += dt;
    switch (wState) {
    case WS_FIRE: {
        float rate = curWeapon == 1 ? 0.28f : curWeapon == 2 ? 0.42f : FIRE_DEFENDER;
        if (curWeapon == 3 && weaponT - dt < 0.27f && weaponT >= 0.27f) sfxPump();
        if (weaponT >= rate) {
            setW(WS_READY);
            /* empty magazine: automatic reload if you have ammo */
            if (curWeapon && magAmmo[curWeapon] == 0) reloadWeapon();
        }
        break;
    }
    case WS_SWING:
        /* 0.00-0.13 wind-up, 0.13-0.24 swing, impact at 0.18 */
        if (weaponT - dt < 0.18f && weaponT >= 0.18f) {
            float fx = -sinf(playerYaw), fz = -cosf(playerYaw);
            Mon *m = nearestMon(playerX, playerZ, 2.6f);
            int hit = 0;
            if (m) {
                float dx = m->x - playerX, dz = m->z - playerZ, d = sqrtf(dx * dx + dz * dz);
                if (d < 0.01f || (dx * fx + dz * fz) / d > 0.5f) {
                    int axe = 25;
#ifdef QUEST
                    if (xrTwoHand()) axe = 35;   /* the axe in two hands hits harder */
#endif
                    damageMon(m, axe);
                    sfxAxeHit(m->x, m->z);
                    shake += 0.12f; hit = 1;
                }
            }
            for (int k = 0; k < MAXGRAB && !hit; k++) {    /* the axe on the hands at your feet */
                Grab *g = &grabs[k];
                float dx = g->x - playerX, dz = g->z - playerZ, d = sqrtf(dx * dx + dz * dz);
                if (!g->on || g->rel || d > 1.7f || (d > 0.3f && (dx * fx + dz * fz) / d < 0.3f)) continue;
                g->hp -= 30;
                sfxHandHit(g->x, groundH(g->x, g->z) + 0.4f, g->z, 1);
                fxBurst(FX_ICHOR, g->x, groundH(g->x, g->z) + 0.4f, g->z, 8);
                shake += 0.12f; hit = 1;
            }
            if (!hit && !cellFree(playerX + fx * 1.6f, playerZ + fz * 1.6f)) {
                sfxImpact(surfaceStone(playerX + fx * 1.6f, playerZ + fz * 1.6f), playerX + fx * 1.6f, camY - 0.4f, playerZ + fz * 1.6f);
                shake += 0.1f;
            }
        }
        if (weaponT >= SWING_TIME) setW(nextWeapon != curWeapon ? WS_DOWN : WS_READY);   /* switch requested during the swing */
        break;
    case WS_RELOAD: {
        if (curWeapon == 3) { loadShells(dt); break; }
        float dur = curWeapon == 1 ? RELOAD_PISTOL : RELOAD_SHOTGUN;
        if (weaponT >= dur) {
            float *res = resOf(curWeapon);
            int need = capOf(curWeapon) - magAmmo[curWeapon];
            if (need > *res) need = (int)*res;
            magAmmo[curWeapon] += need; *res -= need;
            setW(WS_READY);
        }
        break;
    }
    case WS_DOWN:
        if (weaponT >= WEAPON_LOWER) {
            if (nextWeapon == curWeapon) { setW(WS_UP); break; }      /* second thoughts: raise the same one again */
            curWeapon = nextWeapon; setW(WS_UP); sfxSwitch();
        }
        break;
    case WS_UP:
        if (weaponT >= WEAPON_RAISE) {
            setW(WS_READY);
            if (nextWeapon != curWeapon) setW(WS_DOWN);
        }
        break;
    default: break;
    }
}

/* per difficulty: easy, normal (the .stats values), hard */
static const float DIFF_DAMAGE[3] = {0.5f, 1, 1.5f}, DIFF_SPEED[3] = {0.8f, 1, 1.15f}, DIFF_PAUSE[3] = {1.5f, 1, 0.7f};

void hurtPlayer(int dmg) {
    if (cfg.god) return;
    dmg = (int)lroundf(dmg * DIFF_DAMAGE[cfg.difficulty]);      /* every harm passes here */
    health -= dmg;
    hurtT = 0.35f;
    shake += 0.25f + dmg * 0.01f;
    inputRumble(0.4f + dmg * 0.02f, 180);
    sfxPain();
    if (health <= 0) { health = 0; state = ST_DEAD; }
}

/* ------------------------------------------------------------------ */
/* UPDATE                                                              */

void updateDoors(float dt) {
    for (int k = 0; k < ndoor; k++) {
        Door *d = &doors[k];
        float dx = playerX - d->x, dz = playerZ - d->z;
        float near = (dx * dx + dz * dz) < 2.6f * 2.6f;
        float prev = d->open;
        if (near) d->open += dt * 0.9f;               /* a heavy gate */
        else d->open -= dt * 0.7f;
        if (d->open > 1) d->open = 1;
        if (d->open < 0) d->open = 0;
        if ((prev < 0.02f && d->open >= 0.02f) || (prev > 0.98f && d->open <= 0.98f))
            sfxDoor(d->x, d->z);
    }
}

/* wading slows you, player and monsters on the ground alike */
static float wadeSlow(float depth) { return 1 - 0.45f * fminf(1, depth / 0.6f); }

#define LOOK 1.0f            /* how far ahead a walker looks (m) */

/* wanted velocity towards (dx,dz): if there is an obstacle ahead, try to go around it */
static void steer(Mon *m, float dx, float dz, float sp) {
    static const float tries[7] = {0, 0.7f, -0.7f, 1.4f, -1.4f, 2.1f, -2.1f};
    float side = indoor && sinf(m->phase * 0.5f) < 0 ? -1 : 1;       /* rows of pews: a while to one side, then to the other, until it is out */
    for (int k = 0; k < (indoor ? 7 : 5); k++) {
        float c = cosf(tries[k]), s = sinf(tries[k]) * side;
        float ddx = dx * c - dz * s, ddz = dx * s + dz * c;
        if ((m->mode == BODY_WALK || (indoor && m->mode == BODY_FLY)) && !cellFree(m->x + ddx * LOOK, m->z + ddz * LOOK)) continue;
        m->wx = ddx * sp; m->wz = ddz * sp;
        return;
    }
    m->wx = dx * sp; m->wz = dz * sp;        /* boxed in: push, the collision makes it slide sideways */
}

static int inMap(float x, float z) {
    return x > T && z > T && x < (MAPW - 1) * T && z < (MAPH - 1) * T;
}

void updateMons(float dt) {
    int alive = 0;
    float tension = 0;
    for (int i = 0; i < nmon; i++) {
        Mon *m = &mons[i];
        if (!m->alive) {
            if (m->die > 0) {
                float before = m->die;
                m->die -= dt;
                if (before > 2.0f && m->die <= 2.0f && !monStats[m->type].ghost)   /* sinks: the soul leaves */
                    fxBurst(FX_SOUL, m->x, groundH(m->x, m->z) + 0.2f, m->z, 25);
            }
            continue;
        }
        alive++;
        if (m->pain > 0) m->pain -= dt;
        if (m->atk > 0) m->atk -= dt;
        if (m->strike > 0) m->strike -= dt;
        m->phase += dt;

        const MonStats *st = &monStats[m->type];
        m->wx = m->wy = m->wz = 0;
        float dx = playerX - m->x, dz = playerZ - m->z;
        float d = sqrtf(dx * dx + dz * dz);
        if (d < 0.01f) d = 0.01f;

        /* buried: they emerge when the player gets close */
        if (m->rise > 0) {
            if (!m->rising && (d < 7 || (d < 16 && losFree(m->x, m->z, playerX, playerZ)))) {
                m->rising = 1;
                fxBurst(FX_DIRT, m->x, groundH(m->x, m->z), m->z, 30);
                sfxRise(m->x, m->z);
            }
            if (m->rising) {
                m->rise -= dt / 1.8f;
                if (rndf() < dt * 12) fxBurst(FX_DIRT, m->x, groundH(m->x, m->z), m->z, 2);
                if (m->rise <= 0) { m->rise = 0; m->rising = 0; m->seen = 1; }
            }
            m->faceA = atan2f(dx, dz);
            continue;
        }

        /* random moans, more frequent if it is chasing you */
        m->groanT -= dt * (m->seen ? 1.8f : 1.0f);
        if (m->groanT <= 0) {
            m->groanT = 3 + rndf() * 6;
            if (d < 30) sfxGroan(m->type, m->x, m->z);
        }

        float speed = st->speed * DIFF_SPEED[cfg.difficulty];
        /* staggering gait: advances in lurches, in time with the steps */
        if (st->stagger) speed *= 0.45f + 0.9f * fabsf(cosf(m->walkT * 0.8f));
        if (m->pain > 0) speed *= 0.2f;                  /* staggers when hit */
        float wade = st->ghost || st->fly ? 0 : waterDepth(m->x, m->z);
        speed *= wadeSlow(wade);

        int sees;
        float sight = st->sight * wx.sight;      /* fog, rain and snow hide you too */
        if (st->ghost) sees = d < sight;         /* the wraith senses you through everything */
        else sees = (d < sight) && losFree(m->x, m->z, playerX, playerZ);
        if (sees) m->seen = 1;
        if (sees && m->seen && d < 18) tension += 1;

        /* dog: runs at you, crouches, pounces and knocks you down */
        if (m->quad) {
            if (m->pin > 0) {                        /* on top of you: pins you, bites at intervals, until you throw it off */
                float el = PIN_TIME - m->pin;
                m->pin -= dt;
                downT = fmaxf(downT, 0.5f);          /* you stay down as long as the struggle lasts */
                struggleK += dt * 0.28f;
                if (floorf(el + dt - 0.4f) > floorf(el - 0.4f)) {          /* a bite at 0.4 s and then every second */
                    m->strike = STRIKE_TIME; sfxBite(m->x, m->z); biteT = 0.3f;
                    struggleK = fmaxf(0, struggleK - 0.08f);               /* the hands slip */
                    hurtPlayer(5);
                    if (state != ST_PLAY) return;
                }
                if (floorf((el + dt - 0.12f) / 0.55f) > floorf((el - 0.12f) / 0.55f)) sfxShake(m->x, m->z);   /* at every shake */
                if (struggleK >= 1) { throwDog(m); continue; }
                float lo = 1.1f + 0.1f * struggleK;                       /* the arms stay bent: the dog moves away only a little */
                if (d < lo) steer(m, -dx / d, -dz / d, 1.5f);              /* the muzzle is long: the neck stays at arm's length */
                else if (d > lo + 0.15f) steer(m, dx / d, dz / d, 1.5f);
                m->faceA += remainderf(fallYaw - m->faceA, 6.2831853f) * fminf(1, dt * 14);   /* it stands over you along your body: the muzzle comes down towards you, across the forearm */
                continue;
            }
            if (m->leapT > 0) {                      /* airborne: no footing, just momentum */
                m->leapT -= dt;
                m->wx = m->wz = 0;
                if (d < 0.95f && m->y < playerBody.y + 1.4f && downT <= 0) {
                    knockDown(dx / d, dz / d);
                    if (state != ST_PLAY) return;
                    m->leapT = 0; m->pin = PIN_TIME; struggleK = 0; m->strike = STRIKE_TIME;
                    m->vx *= 0.2f; m->vz *= 0.2f;
                    sfxBite(m->x, m->z);
                } else if (m->ground && m->leapT < 0.6f) { m->leapT = 0; sfxMonStep(m->type, m->x, m->z); }   /* landed without catching you */
                continue;
            }
            if (m->crouch > 0) {                     /* crouched: stares at you, then lunges */
                m->crouch -= dt;
                m->faceA = atan2f(dx, dz);
                if (m->crouch <= 0) {
                    float tx = playerX + playerBody.vx * 0.35f - m->x, tz = playerZ + playerBody.vz * 0.35f - m->z;   /* where you will be */
                    float L = fmaxf(0.5f, sqrtf(tx * tx + tz * tz)), vh = fminf(9, fmaxf(5, L / 0.55f));
                    m->vx = tx / L * vh; m->vz = tz / L * vh; m->vy = 3.4f; m->ground = 0;
                    m->leapT = LEAP_TIME; m->atk = 3.0f;
                    sfxPounce(m->x, m->z);
                }
                continue;
            }
            if (sees && m->seen && d > 2.2f && d < 6.5f && m->atk <= 0 && m->wind <= 0 && m->ground && m->pain <= 0 && downT <= 0 &&
                wade < 0.05f && fabsf(m->y - playerBody.y) < 1) {
                m->crouch = CROUCH_TIME;
                sfxGroan(m->type, m->x, m->z);
                continue;
            }
            if (m->seen) speed *= 1.35f;                     /* hunting you: runs */
        }

        /* telegraphed attack: wind-up → strike (dodgeable) */
        if (m->wind > 0) {
            m->wind -= dt;
            if (m->wind <= 0) {
                m->wind = 0;
                m->strike = STRIKE_TIME;
                m->atk = st->cooldown * DIFF_PAUSE[cfg.difficulty];     /* pause between attacks */
                if (st->ranged) {            /* hurls the skull */
                    if (nproj < MAXPROJ) {
                        projs[nproj].x = m->x; projs[nproj].z = m->z;
                        projs[nproj].dx = dx / d * st->projspeed; projs[nproj].dz = dz / d * st->projspeed;
                        projs[nproj].dmg = (int)st->damage;
                        projs[nproj].alive = 1; nproj++;
                    }
                    sfxThrow(m->x, m->z);
                } else {
                    sfxSwingMon(m->x, m->z);
                    if (st->ghost) sfxShriek(m->x, m->z);
                    /* hits only if you are still in front of it (dodge sideways) with no walls between */
                    int ahead = cosf(m->faceA - atan2f(dx, dz)) > 0.5f;
                    if (d < st->reach + 0.5f && ahead &&
                        (st->ghost ? wraithVis(m) > 0.5f : losFree(m->x, m->z, playerX, playerZ))) {
                        hurtPlayer((int)st->damage);
                        m->hp = fminf(m->maxhp, m->hp + st->damage * st->drain);   /* the vampire feeds */
                        bodyPush(&playerBody, dx / d * st->damage * 16, dz / d * st->damage * 16);   /* the blow throws you off balance */
                        if (state != ST_PLAY) return;
                    }
                }
            }
        } else if (m->seen) {                                 /* once it has seen you it does not give up */
            if (st->ranged) {
                /* ranged: closes to half range, backs off if you are too close */
                if (d > st->reach * 0.55f) steer(m, dx / d, dz / d, speed);
                else if (d < st->reach * 0.27f) steer(m, -dx / d, -dz / d, speed * 0.6f);
                if (sees && d < st->reach && m->atk <= 0 && m->strike <= 0) {
                    m->wind = m->windMax = st->windup;
                    sfxGroan(m->type, m->x, m->z);
                }
            } else {
                float reach = st->reach;
                if (d > reach) {
                    steer(m, dx / d, dz / d, speed);
                } else if (m->atk <= 0 && m->strike <= 0 && m->pain <= 0) {
                    m->wind = m->windMax = st->windup;
                }
            }
        } else {
            /* wandering */
            m->wanderT -= dt;
            if (m->wanderT <= 0) {
                m->wanderT = 1.5f + rndf() * 2.5f;
                m->wanderA = rndf() * 6.28f;
            }
            float cx = cosf(m->wanderA), cz = sinf(m->wanderA), nx = m->x + cx * LOOK, nz = m->z + cz * LOOK;
            if ((st->ghost || st->fly || cellFree(nx, nz)) && inMap(nx, nz)) { m->wx = cx * speed * 0.4f; m->wz = cz * speed * 0.4f; }
            else m->wanderA += 2.4f;
        }

        /* altitude: circles high, comes down to face height when near you,
         * dives during the attack */
        if (st->fly) {
            if (st->perch) {                 /* perches on the ground when it does not see you; takes off if it does */
                if (sees && m->seen) { if (m->roost > 0) m->roost = -8; }
                else if (m->roost <= 0) {
                    m->roost += dt;
                    if (m->roost > 0) m->roost = waterDepth(m->x, m->z) <= 0 ? 4 + rndf() * 8 : -3;
                } else if ((m->roost -= dt) <= 0) m->roost = -(10 + rndf() * 15);
                if (m->roost > 0) { m->wx *= 0.15f; m->wz *= 0.15f; }   /* on the ground it hops slowly */
            }
            float tgt = st->altitude + 0.3f * sinf(levelTime * 1.3f + m->x);
            if (m->roost > 0) tgt = 0;
            if (sees && m->seen && d < st->reach * 5) tgt = 1.75f + 0.15f * sinf(levelTime * 3 + m->z);   /* at face height */
            if (m->wind > 0 || m->strike > 0) tgt = 1.55f;
            if (st->flutter > 0) {           /* jerky flight: jolts and sideways swerves */
                tgt += st->flutter * 0.3f * sinf(levelTime * 7.3f + m->phase * 3);
                float s = st->flutter * speed * 0.7f * sinf(levelTime * 4.1f + m->phase * 7);
                m->wx += cosf(m->faceA) * s; m->wz -= sinf(m->faceA) * s;
            }
            m->wy = (tgt - (m->y - groundH(m->x, m->z))) * 2.5f;
        }

        /* looks where it goes; at you, if backing off, attacking or standing still */
        float sp = sqrtf(m->vx * m->vx + m->vz * m->vz);
        float targetA = atan2f(cosf(m->wanderA), sinf(m->wanderA));
        if (m->seen) {
            targetA = atan2f(dx, dz);
            if (sp > 0.8f && m->wind <= 0 && m->pain <= 0 && d > st->reach && !st->ranged &&
                m->vx * dx + m->vz * dz > 0) targetA = atan2f(m->vx, m->vz);
        }
        float da = targetA - m->faceA;
        while (da > 3.14159265f) da -= 6.2831853f;
        while (da < -3.14159265f) da += 6.2831853f;
        float turn = m->strike > 0 ? 0 : (m->wind > 0 ? 3.0f : 6.0f);   /* no correction during the strike */
        m->faceA += da * fminf(1.0f, dt * turn);
    }
    musicTension += ((tension > 0 ? 1.0f : 0.0f) - musicTension) * fminf(1, dt * 0.8f);

    /* all souls freed: the next horde comes; after the last one the portal opens */
    const char *wave = levelWave(level, horde);
    if (alive == 0 && wave && state == ST_PLAY) {
        if (hordeT == 0) { setMsg("A HORDE IS COMING"); msgT = 4; }
        hordeT += dt;
        if (hordeT >= 5) {
            int total = horde;
            while (levelWave(level, total)) total++;
            spawnHorde(wave);
            char t[32];
            snprintf(t, sizeof(t), "HORDE %d OF %d", ++horde, total);
            setMsg(t);
            msgT = 3;
            hordeT = 0;
        }
    } else if (alive == 0 && !portalOpen && state == ST_PLAY) {
        portalOpen = 1;
        setMsg("THE PORTAL HAS OPENED");
        msgT = 4;
        sfxPortal();
    }
}

void updateProjs(float dt) {
    for (int i = 0; i < nproj; i++) {
        Proj *p = &projs[i];
        if (!p->alive) continue;
        p->x += p->dx * dt; p->z += p->dz * dt;
        if (rndf() < dt * 20) fxBurst(FX_SOUL, p->x, groundH(p->x, p->z) + 0.9f, p->z, 1);
        if (!cellFreeH(p->x, p->z, 0.85f)) {          /* flies at ~0.9 m: over low stumps and boulders */
            p->alive = 0;
            fxBurst(FX_SOUL, p->x, groundH(p->x, p->z) + 0.6f, p->z, 10);
            sfxSkullHit(p->x, p->z);
            continue;
        }
        float dx = playerX - p->x, dz = playerZ - p->z;
        /* you can jump over it */
        if (dx * dx + dz * dz < 0.55f && playerBody.y - groundH(playerX, playerZ) < 0.7f) {
            p->alive = 0;
            sfxSkullHit(p->x, p->z);
            hurtPlayer(p->dmg);
        }
    }
    int w = 0;
    for (int i = 0; i < nproj; i++)
        if (projs[i].alive) projs[w++] = projs[i];
    nproj = w;
}

void updatePickups(float dt) {
    for (int i = 0; i < npick; i++) {
        Pickup *p = &picks[i];
        if (p->taken) {
            p->respawn -= dt;
            if (p->respawn <= 0) p->taken = 0;
            continue;
        }
        float dx = playerX - p->x, dz = playerZ - p->z;
        if (dx * dx + dz * dz < 1.1f) {
            if (p->type == 0) {
                if (health >= 100) continue;
                health += 25; if (health > 100) health = 100;
                setMsg("+25 HEALTH");
            } else if (p->type == 1) {
                bullets += 16; shells += 8;
                setMsg("+16 BULLETS  +8 SHELLS");
            } else {                                  /* weapon: a new one you wield, a duplicate gives ammo */
                int w = p->type - 1;
                if (w == 1) bullets += 16; else shells += 8;
                if (!owned[w]) {
                    owned[w] = 1;
                    setMsg(w == 1 ? "YOU FOUND THE PISTOL" : w == 2 ? "YOU FOUND THE SHOTGUN" : "YOU FOUND THE WINCHESTER DEFENDER");
                    requestWeapon(w);
                } else setMsg(w == 1 ? "+16 BULLETS" : "+8 SHELLS");
            }
            p->taken = 1; p->respawn = p->type >= 2 ? 1e9f : 20;
            sfxPickup(p->type);
        }
    }
}

/* the dog jumps on you: you fall backwards, the camera goes down, you get up */
static void knockDown(float ux, float uz) {
    if (downT > 0) return;
    downT = 1.6f;
    if (wState == WS_RELOAD) { setW(WS_READY); sfxReloadStop(); }          /* reload lost: rounds only go in at the end */
    bodyPush(&playerBody, ux * 260, uz * 260);
    hurtPlayer(12);
}

/* Hands from the ground: every 25-50 s of walking (three times as often near
 * tombstones) one or two hands come out at your feet and hold you until
 * you hit them or they let go by themselves (~3.4 s). If you are pushed away, they lose their grip. */
static void updateGrabs(float dt) {
    held = 0;
    int any = 0;
    for (int k = 0; k < MAXGRAB; k++) {
        Grab *g = &grabs[k];
        if (!g->on) continue;
        g->t += dt;
        float dx = playerX - g->x, dz = playerZ - g->z;
        if (!g->rel && (g->hp <= 0 || g->t > 3.4f || dx * dx + dz * dz > 0.8f * 0.8f)) g->rel = g->t;
        if (g->rel && g->t - g->rel > 0.6f) { g->on = 0; continue; }
        any = 1;
        if (!g->rel && g->t > 0.15f) held = 1;
    }
    if (any || state != ST_PLAY || !playerBody.ground || speedNow < 1 || downT > 0 || waterDepth(playerX, playerZ) > 0) return;
    float rate = 1;
    for (int i = 0; i < nprop; i++)
        if (props[i].type == PR_GRAVE && (props[i].x - playerX) * (props[i].x - playerX) + (props[i].z - playerZ) * (props[i].z - playerZ) < 9) { rate = 3; break; }
    if ((grabT -= dt * rate) > 0) return;
    grabT = 25 + rndf() * 25;
    float fx = -sinf(playerYaw), fz = -cosf(playerYaw), rx = cosf(playerYaw), rz = -sinf(playerYaw);
    int n = rndf() < 0.5f ? 2 : 1;
    for (int k = 0; k < n; k++) {
        float side = n == 2 ? (k ? 0.2f : -0.2f) : (rndf() - 0.5f) * 0.2f;
        Grab *g = &grabs[k];
        g->x = playerX + fx * 0.15f + rx * side; g->z = playerZ + fz * 0.15f + rz * side;
        g->yaw = atan2f(playerX - g->x, playerZ - g->z);
        g->t = 0; g->hp = 14; g->rel = 0; g->on = 1;
        fxBurst(FX_DIRT, g->x, groundH(g->x, g->z), g->z, 25);
    }
    sfxGrab(grabs[0].x, grabs[0].z);
    shake += 0.2f;
    setMsg("SOMETHING HAS YOUR ANKLE");
}

/* shot at the hands: the ray passes within 25 cm of the arm above ground,
 * before dist (the monster or wall hit) */
static int shootGrab(float dx, float dz, float slope, float dist, int dmg) {
    for (int k = 0; k < MAXGRAB; k++) {
        Grab *g = &grabs[k];
        if (!g->on || g->rel) continue;
        float ex = g->x - playerX, ez = g->z - playerZ, t = ex * dx + ez * dz;
        if (t < 0 || t > dist) continue;
        float cx = ex - dx * t, cz = ez - dz * t, y = camY - t * slope, gy = groundH(g->x, g->z);
        if (cx * cx + cz * cz > 0.25f * 0.25f || y < gy - 0.05f || y > gy + 0.75f) continue;
        g->hp -= dmg;
        fxBurst(FX_ICHOR, g->x, y, g->z, 6);
        sfxHandHit(g->x, y, g->z, 0);
        return 1;
    }
    return 0;
}

void updatePlayer(float dt, const PlayerInput *in) {
    if (atkAnim > 0) atkAnim -= dt * 4;
    if (flashT > 0) flashT -= dt;
    if (hurtT > 0) hurtT -= dt;
    if (msgT > 0) msgT -= dt;
    updateWeapon(dt);
    updateGrabs(dt);
    if (downT > 0) downT -= dt;
    if (shoveT > 0) shoveT -= dt;
    if (biteT > 0) biteT -= dt;
    fendK += ((downT > 0 || heroLying() ? 1.0f : 0.0f) - fendK) * fminf(1, dt * (downT > 0 ? 7 : 3));   /* the weapon is back once you are up */
    if (downT > 0) playerYaw = fallYaw + fmaxf(-0.6f, fminf(0.6f, remainderf(playerYaw - fallYaw, 6.2831853f)));   /* pinned, only the head turns */
    else fallYaw += remainderf(playerYaw - fallYaw, 6.2831853f) * (heroLying() ? fminf(1, dt * 4) : 1);

    /* view recoil: kicks up sharply, settles back softly */
    if (!heldDog()) viewKick *= expf(-dt * 7);    /* with the dog on top the view follows it (below): recovery would hold it halfway */
    shake *= expf(-dt * 6);

    float fx = -sinf(playerYaw), fz = -cosf(playerYaw);
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    float ix = fx * in->fwd + rx * in->strafe, iz = fz * in->fwd + rz * in->strafe;
    if (downT > 0) ix = iz = 0;                       /* on the ground you do not walk */
    float l = sqrtf(ix * ix + iz * iz);
    if (l > 1) { ix /= l; iz /= l; }                  /* keys give 1 (or 1.4 on the diagonal), a stick anything up to 1 */

    /* sprint (SHIFT): forward only, uses up breath */
    int fwd = in->fwd > 0.3f;
    static int winded;
    if (stamina < 0.05f) winded = 1;
    if (stamina > 0.35f) winded = 0;
    sprinting = in->sprint && fwd && !winded && !held && downT <= 0 &&
                playerBody.ground && (wState == WS_READY || wState == WS_UP || wState == WS_DOWN);
    stamina += (sprinting ? -0.2f : 0.14f) * dt;
    stamina = fminf(1, fmaxf(0, stamina));
    float target = sprinting ? 8.2f : (wState == WS_RELOAD ? 4.2f : 5.4f);
    float wade = playerBody.ground ? waterDepth(playerX, playerZ) - (playerBody.y - groundH(playerX, playerZ)) : 0;
    /* limping lurches: you drag yourself along on the sound leg, then fall quickly over the bad one */
    target *= wadeSlow(fmaxf(0, wade)) * (1 - limpK(health) * (sinf(bobT) < 0 ? 0.05f : 0.45f));
    if (held) { target *= 0.06f; shake = fmaxf(shake, 0.06f); }   /* the hand pulls: you struggle in place */

    playerBody.wx = ix * target; playerBody.wz = iz * target;

    /* jump (SPACE): clears stumps, logs and low boulders, or gets you on top */
    static int spaceWas;
    int space = in->jump;
    if (space && !spaceWas && playerBody.ground && stamina > 0.1f && !held && downT <= 0) {
        playerBody.vy = 4.2f; playerBody.ground = 0;                        /* 0.9 m */
        stamina -= 0.08f;
        sfxJump();
    }
    spaceWas = space;
}

/* after physics: steps, landing, eyes, portal */
static void playerMoved(float dt, float oy) {
    float moved = sqrtf((playerBody.x - playerX) * (playerBody.x - playerX) + (playerBody.z - playerZ) * (playerBody.z - playerZ));
    playerX = playerBody.x; playerZ = playerBody.z;
    speedNow = sqrtf(playerBody.vx * playerBody.vx + playerBody.vz * playerBody.vz);
    jumpY = playerBody.ground ? 0 : fmaxf(0.001f, playerBody.y - bodyFloor(&playerBody, 0));

    if (playerBody.land > 0) {                                       /* landing: the knees absorb the impact */
        if (playerBody.land > 1.5f) { sfxLand(fminf(1.2f, playerBody.land * 0.28f)); shake += 0.02f * playerBody.land; }
        if (playerBody.land > 5.5f && downT <= 0) { landT = 0; landS = fminf(1, (playerBody.land - 4.5f) / 4); }   /* past a jump's 4.2 m/s: the legs fold under you */
        else kneeV -= 0.3f * playerBody.land;
        playerBody.land = 0;
    }
    kneeV += (-knee * 160 - kneeV * 20) * dt;
    knee = fmaxf(-0.35f, knee + kneeV * dt);

    if (playerBody.ground && speedNow > 0.05f) {
        float before = sinf(bobT), wade = fmaxf(0, waterDepth(playerX, playerZ) - (playerBody.y - groundH(playerX, playerZ)));
        /* footsteps paced by distance travelled; limping, the bad leg (sin < 0) is left in a hurry */
        bobT += moved * 1.55f * (1 + limpK(health) * (before < 0 ? 0.5f : -0.25f));
        if ((before < 0) != (sinf(bobT) < 0)) {
            if (wade > 0.08f) { sfxWade(playerX, playerZ); fxBurst(FX_SPLASH, playerX, groundH(playerX, playerZ) + wade, playerZ, 8); }
            else { sfxStep(); footprint(playerX, playerZ, -sinf(playerYaw), -cosf(playerYaw), sinf(bobT) < 0, 1, 0); }
            if (sinf(bobT) < 0 && limpK(health) > 0) sfxLand(0.45f * limpK(health));   /* the bad leg comes down heavy */
        }
    }

    /* sideways lean when you strafe */
    float side = playerBody.vx * cosf(playerYaw) - playerBody.vz * sinf(playerYaw);
    /* limp: the whole weight drops onto the bad leg */
    limpDip = limpK(health) * fmaxf(0, -sinf(bobT)) * (playerBody.ground ? fminf(1, speedNow / 1.5f) : 0);
    viewRoll += (-fmaxf(-1, fminf(1, side / 5)) * 1.6f + 3 * downK - viewRoll) * fminf(1, dt * 6);

    /* the eyes follow the feet: soft on the ground, exact in the air */
    if (playerBody.ground) eyeY += (playerBody.y - eyeY) * fminf(1, dt * 14);
    else eyeY += playerBody.y - oy;
    static float bobAmp;                                     /* gradual: no jolts when the sprint starts or ends */
    bobAmp += (fminf(1, speedNow / 5.4f) * (sprinting ? 0.085f : 0.05f) - bobAmp) * fminf(1, dt * 8);
    /* knocked down: onto your back in an instant, thud, you look up at the dog;
     * then you get up more slowly */
    float wasK = downK, drop, tilt = 0;
    static float fallT = -1, riseT = -1;                     /* seconds into hero.blend's knockdown / getup, -1 when not playing */
    if (downT > 0 && wasK < 0.01f && fallT < 0) fallT = 0;
    if (fallT >= 0) fallT = downT > 0 && fallT < 0.7f ? fallT + dt : -1;
    if (downT <= 0 && wasK > 0.9f && riseT < 0) riseT = 0;  /* the dog let go: up from the ground */
    if (riseT >= 0) riseT = downT > 0 ? -1 : riseT + dt;
    if (fallT >= 0 && heroFall(0, fallT, 1, &drop, &tilt)) downK = fminf(1.08f, fmaxf(0, drop));   /* the camera rides the head: knocked back, the knees give, onto the back */
    else if (riseT >= 0 && heroFall(1, riseT, 1, &drop, &tilt)) downK = fminf(1, fmaxf(0, drop));  /* sit up, a foot under you, push up */
    else if (riseT >= 0) { riseT = -1; downK = 0; }
    else if (landT >= 0 && downT <= 0 && heroFall(2, landT += dt, landS, &drop, &tilt)) downK = fmaxf(0, drop);   /* crouched deep, head down, and up */
    else if (landT >= 0) { landT = -1; downK = 0; }
    else downK += ((downT > 0 ? 1.0f : 0.0f) - fminf(1, downK)) * fminf(1, dt * (downT > 0 ? 9 : 2.2f));
    if (wasK < 0.8f && downK >= 0.8f) { sfxLand(1.1f); shake += 0.35f; }
    if (downK > 0.01f) {
        float tgt = fallT >= 0 || riseT >= 0 || landT >= 0 ? 0.55f * tilt / 0.8f : 0.55f * fminf(1, downK);   /* falling: the head's turn back, lying it ends looking up */
        Mon *hd = heldDog();
        if (hd && (fallT < 0 || fallT > 0.45f)) {         /* the dog is on top of you (once you are down): the view points at its mouth */
            float mo[3];
            dogMouth(hd, mo);
            float hx = mo[0] - playerX, hz = mo[2] - playerZ;
            tgt = atan2f(mo[1] - camY, sqrtf(hx * hx + hz * hz)) + pitch;
        }
        if (hd || fallT >= 0 || riseT >= 0 || landT >= 0 || tgt > viewKick) viewKick += (tgt - viewKick) * fminf(1, dt * 8);
    }
    float gm = groundH(playerX, playerZ);                    /* lying, the eye clears the ground around the head: on a slope 0.35 m above the feet sank into the bank */
    for (int i = 0; i < 6; i++) gm = fmaxf(gm, groundH(playerX + 0.6f * cosf(i * 1.047f), playerZ + 0.6f * sinf(i * 1.047f)));
    bodyLift = fmaxf(0, fminf(1.45f, eyeY + EYE_H - gm - 0.58f)) * downK; bodyDown = downK > 0.05f;
#ifdef QUEST
    camY = eyeY + EYE_H - bodyLift;       /* headset: knocked onto your back as on desktop (the dog on you, on the ground); no knee or limp dip */
    (void)knee;
#else
    camY = eyeY + EYE_H - bodyLift + knee + sinf(bobT) * sinf(bobT) * bobAmp * (1 - limpK(health)) - 0.32f * limpDip;
#endif

    /* portal open: on to the next level */
    if (portalOpen) {
        float dx = playerX - portalX, dz = playerZ - portalZ;
        if (dx * dx + dz * dz < 1.6f * 1.6f) {
            if (level + 1 >= nlevels) { state = ST_WIN; sfxPortal(); }
            else {
                float h = health, b = bullets, s = shells;
                int w = curWeapon, mag[NWEAPONS], own[NWEAPONS];
                memcpy(mag, magAmmo, sizeof mag); memcpy(own, owned, sizeof own);
                level++;
                resetLevel();
                health = h; bullets = b; shells = s;       /* you carry everything with you */
                memcpy(magAmmo, mag, sizeof mag); memcpy(owned, own, sizeof own); curWeapon = nextWeapon = w;
                sfxPortal();
            }
        }
    }
}

static void monMoved(Mon *m, float dt, float ox, float oz) {
    const MonStats *st = &monStats[m->type];
    float moved = sqrtf((m->x - ox) * (m->x - ox) + (m->z - oz) * (m->z - oz));
    int walk = m->pain <= 0 && moved > 0.15f * dt && (m->ground || m->mode != BODY_WALK);   /* pushed, not walking */
    m->moving += ((float)walk - m->moving) * fminf(1, dt * 10);
    if (!walk) return;
    float before = sinf(m->walkT * 0.8f);
    int hop = m->roost > 0 && m->y - groundH(m->x, m->z) < 0.12f;   /* perched flyer: 30 cm hops */
    m->walkT += moved * (hop ? 13 : m->type < 3 ? 6.2831853f / (0.8f * monGait[m->type].cycle) : 2.6f);   /* steps paced by distance: the feet do not slide */
    if (hop && (before < 0) != (sinf(m->walkT * 0.8f) < 0)) {      /* feet together: two prints side by side */
        float fx = sinf(m->faceA), fz = cosf(m->faceA), sc = m->r / 0.35f;
        for (int side = 0; side < 2; side++) footprint(m->x, m->z, fx, fz, side, sc, 2);
    }
    if ((before < 0) != (sinf(m->walkT * 0.8f) < 0) && !st->ghost && !st->fly) {
        int near = (m->x - playerX) * (m->x - playerX) + (m->z - playerZ) * (m->z - playerZ) < 16 * 16;   /* sounds and splashes only nearby; prints everywhere */
        float wade = waterDepth(m->x, m->z);
        if (wade > 0.08f) { if (near) { sfxWade(m->x, m->z); fxBurst(FX_SPLASH, m->x, groundH(m->x, m->z) + wade, m->z, 8); } }
        else {
            if (near) sfxMonStep(m->type, m->x, m->z);
            float fx = sinf(m->faceA), fz = cosf(m->faceA), sc = m->r / 0.35f;
            int side = sinf(m->walkT * 0.8f) < 0;
            if (m->quad)                                 /* dog: front and hind paw on the same side */
                for (int e = -1; e <= 1; e += 2)
                    footprint(m->x + fx * 0.3f * e * sc, m->z + fz * 0.3f * e * sc, fx, fz, side, sc, 1);
            else footprint(m->x, m->z, fx, fz, side, sc, 0);
        }
    }
}

/* Flyers and wraiths cross walls, but over one they cannot see you: unaware they would stay hidden there
 * forever and the level would never end. So while unaware they turn back at walls; one already inside comes for you */
static void keepInSight(Mon *m, float ox, float oz) {
    if (m->mode == BODY_WALK || m->seen || !cellWall((int)(m->x / T), (int)(m->z / T))) return;
    if (cellWall((int)(ox / T), (int)(oz / T))) { m->seen = 1; return; }
    m->x = ox; m->z = oz; m->vx = -m->vx; m->vz = -m->vz; m->wanderA += 3.14159265f;
}

void updateMotion(float dt) {
    Body *b[MAXMON + 1];
    Mon *who[MAXMON + 1];
    float ox[MAXMON + 1], oz[MAXMON + 1];
    int n = 1;
    if (fabsf(playerBody.x - playerX) > 1e-4f || fabsf(playerBody.z - playerZ) > 1e-4f) {          /* moved from outside (FOREST_AUTOPLAY) */
        playerBody.x = playerX; playerBody.z = playerZ; playerBody.y = eyeY = groundH(playerX, playerZ);
    }
    float oy = playerBody.y;
    b[0] = &playerBody;
    for (int i = 0; i < nmon; i++) {
        Mon *m = &mons[i];
        if (m->rise > 0 || (!m->alive && m->die <= 1.5f)) continue;      /* sinking: no more collisions */
        who[n] = m; ox[n] = m->x; oz[n] = m->z; b[n++] = &m->b;
    }
    physicsStep(b, n, dt);
    for (int i = 1; i < n; i++)
        if (who[i]->alive) { keepInSight(who[i], ox[i], oz[i]); monMoved(who[i], dt, ox[i], oz[i]); }
        else if (who[i]->arm > 0) who[i]->faceA = who[i]->face;      /* rolling on the ground it switched flank */
    playerMoved(dt, oy);                     /* last: the portal recreates the level */
}

/* called by resetLevel */
void resetPlayerMotion(void) {
    memset(&playerBody, 0, sizeof(playerBody));
    playerBody.x = playerX; playerBody.z = playerZ; playerBody.y = eyeY = groundH(playerX, playerZ);
    playerBody.mass = 80; playerBody.r = 0.35f; playerBody.h = 1.8f; playerBody.ground = 1;
    playerBody.accel = 16; playerBody.brake = 20;                  /* more than a real person (~9), or you cannot dodge */
    jumpY = knee = kneeV = 0; landT = -1;
    viewKick = viewRoll = shake = limpDip = 0; stamina = 1;
    downT = downK = 0; held = 0; grabT = 25;
    horde = 0; hordeT = 0;
    fendK = shoveT = shoveAmp = biteT = struggleK = 0;
    memset(grabs, 0, sizeof(grabs));
    magAmmo[1] = MAG_PISTOL; magAmmo[2] = MAG_SHOTGUN; magAmmo[3] = MAG_DEFENDER;
    wState = WS_READY; weaponT = 0; nextWeapon = curWeapon;
}
