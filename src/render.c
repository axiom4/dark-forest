/* DRAWING: monsters, wraiths, ghosts, pickups, held weapon, HUD.
 * Terrain, sky, objects and particles are in world.c. */
#include "forest.h"

/* textured billboard always facing the camera (base at cy) */
static void billboard(float cx, float cy, float cz, float w, float h) {
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    gfxTexCoord2f(0, 1); gfxVertex3f(cx - rx * w, cy, cz - rz * w);
    gfxTexCoord2f(1, 1); gfxVertex3f(cx + rx * w, cy, cz + rz * w);
    gfxTexCoord2f(1, 0); gfxVertex3f(cx + rx * w, cy + h, cz + rz * w);
    gfxTexCoord2f(0, 0); gfxVertex3f(cx - rx * w, cy + h, cz - rz * w);
}

/* mound of loose earth over a still-buried monster */
static void drawMound(Mon *m) {                  /* props/mound.obj: turned at random, swells when something moves below */
    float g = groundH(m->x, m->z), t = levelTime * 3 + m->x;
    float twitch = sinf(t) > 0.9f ? 0.05f : 0;
    gfxPushMatrix();
    gfxTranslatef(m->x, g - 0.05f, m->z);
    gfxRotatef(m->z * 57.3f, 0, 1, 0);
    gfxScalef(1, (0.37f + twitch) / 0.37f, 1);
    gfxTranslatef(0, 0.05f, 0);
    gfxMeshDraw(objList("props/mound"));
    gfxPopMatrix();
}

/* tilt around the feet as physics says */
static void leanRot(Mon *m) {
    if (m->quad && m->pin > 0) return;            /* on top of you it rests on you, not on the slope (like dogToWorld) */
    float a = sqrtf(m->tx * m->tx + m->tz * m->tz);
    if (a > 1e-3f) gfxRotatef(a * 57.29578f, m->tz / a, 0, -m->tx / a);
}

void drawMons(void) {
    /* drawWorld sets the lights (moon, lanterns, muzzle flash) */
    gfxEnable(GL_LIGHTING);
    gfxEnable(GL_COLOR_MATERIAL);
    gfxShadeModel(GL_SMOOTH);
    gfxDisable(GL_TEXTURE_2D);

    for (int i = 0; i < nmon; i++) {
        Mon *m = &mons[i];
        if (!m->alive && m->die <= 0) continue;
        if (m->rise >= 0.999f && !m->rising) { drawMound(m); continue; }
        float g = groundH(m->x, m->z);
        gfxPushMatrix();
        if (m->type == 3) {                                 /* floating wraith */
            gfxTranslatef(m->x, g + 0.35f + 0.18f * sinf(levelTime * 1.7f + m->z), m->z);
            leanRot(m);
            gfxRotatef(m->faceA * 180.0f / 3.14159265f, 0, 1, 0);
            drawWraith(m);
            gfxPopMatrix();
            gfxEnable(GL_COLOR_MATERIAL);
            continue;
        }
        if (m->rise > 0) drawMound(m);
        float y0 = m->y + 0.02f - m->rise * (m->type == 2 ? 1.4f : 2.4f);
        if (!m->alive) {
            /* death: the knees give way while the body collapses (physics.c), stays
             * on the ground on its back or side and in the last 2s sinks */
            float lie = sinf(fminf(1.57f, sqrtf(m->tx * m->tx + m->tz * m->tz)));
            if (m->limp == LIMP_FALL) y0 += (m->type == 1 ? 0.26f : 0.2f) * lie - monFold(m);
            if (m->die < 2.0f) y0 -= (2.0f - m->die) * 0.45f;
        }
        float so[3] = {0, 0, 0};
        monHeld(m, so);                                       /* held dog: shake */
        if (m == pullMon)                                     /* and brought within reach of the arm (player.c) */
            for (int i = 0; i < 3; i++) so[i] += heldPull[i];
        gfxTranslatef(m->x + so[0], y0 + so[1], m->z + so[2]);
        leanRot(m);
        gfxRotatef(m->faceA * 180.0f / 3.14159265f, 0, 1, 0);
        if (m->rise > 0) gfxRotatef(m->rise * 25.0f, 1, 0, 0);   /* comes out bent forward */
        drawMonModel(m);
        gfxPopMatrix();
    }

    /* hands from the ground: burst out, bend towards your ankle and
     * pull in jerks; when they let go they sink slowly */
    for (int k = 0; k < MAXGRAB; k++) {
        const Grab *h = &grabs[k];
        if (!h->on) continue;
        float out = fminf(1, h->t / 0.3f), tug = 0;
        out = 1 - (1 - out) * (1 - out);
        if (h->rel) out *= fmaxf(0, 1 - (h->t - h->rel) / 0.6f);
        else if (h->t > 0.3f) tug = 0.12f * sinf(h->t * 11 + k * 2) + 0.06f * sinf(h->t * 23);
        drawGraspArm(h->x, groundH(h->x, h->z), h->z, h->yaw, 0.35f * out + tug, out);
    }
    gfxEnable(GL_COLOR_MATERIAL);

    gfxShadeModel(GL_FLAT);
    gfxDisable(GL_COLOR_MATERIAL);
    gfxDisable(GL_LIGHTING);

    /* --- ghoul projectiles: skulls ablaze with green light --- */
    GLfloat black[4] = {0, 0, 0, 1}, fogc[4];
    gfxGetFloatv(GL_FOG_COLOR, fogc);
    gfxFogfv(GL_FOG_COLOR, black);
    gfxEnable(GL_TEXTURE_2D);
    gfxBindTexture(GL_TEXTURE_2D, texGet("proj_skull"));
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);
    gfxDepthMask(GL_FALSE);
    for (int i = 0; i < nproj; i++) {
        float p = 0.8f + 0.2f * sinf(levelTime * 25.0f + i);
        float y = groundH(projs[i].x, projs[i].z) + 1.0f;
        gfxColor4f(1, 1, 1, p);
        gfxBegin(GL_QUADS);
        billboard(projs[i].x, y, projs[i].z, 0.38f, 0.76f);
        gfxEnd();
    }
    gfxDepthMask(GL_TRUE);
    gfxFogfv(GL_FOG_COLOR, fogc);
    gfxColor4f(1, 1, 1, 1);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxDisable(GL_BLEND);
}

/* ------------------------------------------------------------------ */
/* GHOSTS: semi-transparent animated figures wandering the level,
 * passing through walls and fading when the player gets close.
 * Purely decorative: no collision, no damage. */

#define NGHOST 10
static float gx[NGHOST], gz[NGHOST], gph[NGHOST];
static int nghost = -1, ghostLevel = -1;

static void ghostInit(void) {
    nghost = 0; ghostLevel = level;
    for (int tries = 0; tries < 2000 && nghost < NGHOST; tries++) {
        int i = rand() % MAPW, j = rand() % MAPH;
        float x = (i + 0.5f) * T, z = (j + 0.5f) * T;
        if (!cellFree(x, z)) continue;
        gx[nghost] = x; gz[nghost] = z; gph[nghost] = rndf() * 6.2832f;
        nghost++;
    }
}

/* vertex in "camera-aligned" coordinates: u = right, v = up */
static void gv(float cx, float cy, float cz, float u, float v, float a,
               float r, float g, float b) {
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    gfxColor4f(r, g, b, a);
    gfxVertex3f(cx + rx * u, cy + v, cz + rz * u);
}

static void drawGhost(float cx, float cy, float cz, float t, float a) {
    const float R = 0.55f, G = 0.95f, B = 0.88f;
    /* robe: strip widening downwards, frayed hem */
    gfxBegin(GL_TRIANGLE_STRIP);
    for (int k = 0; k <= 10; k++) {
        float v = -k * 0.16f;                         /* from the shoulders down */
        float w = 0.22f + k * 0.035f;
        float sway = sinf(t * 2.2f + k * 0.55f) * 0.05f * k;
        float al = a * (1.0f - k / 10.0f);
        gv(cx, cy, cz, sway - w, v, al * 0.75f, R, G, B);
        gv(cx, cy, cz, sway + w, v, al * 0.75f, R, G, B);
    }
    gfxEnd();
    /* outstretched swaying arms */
    for (int s = -1; s <= 1; s += 2) {
        gfxBegin(GL_TRIANGLE_STRIP);
        for (int k = 0; k <= 6; k++) {
            float u = s * (0.20f + k * 0.09f);
            float v = -0.05f + sinf(t * 3.0f + k * 0.7f + s) * 0.04f * k - k * 0.03f;
            float al = a * 0.6f * (1.0f - k / 7.0f);
            gv(cx, cy, cz, u, v + 0.05f, al, R, G, B);
            gv(cx, cy, cz, u, v - 0.07f, al, R, G, B);
        }
        gfxEnd();
    }
    /* head: disc with soft edge */
    gfxBegin(GL_TRIANGLE_FAN);
    gv(cx, cy, cz, 0, 0.30f, a, 0.85f, 1.0f, 0.95f);
    for (int k = 0; k <= 16; k++) {
        float an = k * 6.2832f / 16;
        gv(cx, cy, cz, cosf(an) * 0.22f, 0.30f + sinf(an) * 0.26f, a * 0.15f, R, G, B);
    }
    gfxEnd();
}

void drawGhosts(void) {
    if (nghost < 0 || ghostLevel != level) ghostInit();
    float t = levelTime + (float)SDL_GetTicks() / 1000.f * (state != ST_PLAY);
    gfxDisable(GL_TEXTURE_2D);
    gfxEnable(GL_BLEND);
    gfxDepthMask(GL_FALSE);
    gfxShadeModel(GL_SMOOTH);                          /* faded alpha */
    for (int i = 0; i < nghost; i++) {
        float ph = gph[i];
        float x = gx[i] + sinf(t * 0.21f + ph) * 2.6f;
        float z = gz[i] + cosf(t * 0.17f + ph * 1.3f) * 2.6f;
        float y = groundH(x, z) + 1.9f + sinf(t * 1.3f + ph) * 0.25f;
        float d = sqrtf((x - playerX) * (x - playerX) + (z - playerZ) * (z - playerZ));
        /* appears and disappears slowly; fades if you approach */
        float a = 0.5f + 0.5f * sinf(t * 0.4f + ph * 2.0f);
        a *= fminf(1.0f, fmaxf(0.0f, (d - 2.5f) / 4.0f)) * 0.55f;
        if (a <= 0.01f) continue;
        GLfloat black[4] = {0, 0, 0, 1}, fogc[4];
        gfxGetFloatv(GL_FOG_COLOR, fogc);
        gfxFogfv(GL_FOG_COLOR, black);                 /* additive + fog */
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE);            /* glow */
        drawGhost(x, y, z, t + ph, a);
        gfxFogfv(GL_FOG_COLOR, fogc);
        /* empty sockets: dark eyes over the glow */
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gfxBegin(GL_QUADS);
        for (int s = -1; s <= 1; s += 2) {
            float u = s * 0.08f, v = 0.34f;
            gv(x, y, z, u - 0.04f, v - 0.05f, a * 1.4f, 0.02f, 0.04f, 0.05f);
            gv(x, y, z, u + 0.04f, v - 0.05f, a * 1.4f, 0.02f, 0.04f, 0.05f);
            gv(x, y, z, u + 0.04f, v + 0.04f, a * 1.4f, 0.02f, 0.04f, 0.05f);
            gv(x, y, z, u - 0.04f, v + 0.04f, a * 1.4f, 0.02f, 0.04f, 0.05f);
        }
        gfxEnd();
    }
    gfxDepthMask(GL_TRUE);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxDisable(GL_BLEND);
    gfxColor4f(1, 1, 1, 1);
    gfxShadeModel(GL_FLAT);
    gfxEnable(GL_TEXTURE_2D);
}

void drawPickups(void) {
    float t = (float)SDL_GetTicks() / 1000.f;
    gfxDisable(GL_LIGHTING);
    gfxEnable(GL_TEXTURE_2D);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (int i = 0; i < npick; i++) {
        Pickup *p = &picks[i];
        if (p->taken) continue;
        float bob = sinf(t * 2.5f + i) * 0.12f + 0.2f + groundH(p->x, p->z);
        if (p->type >= 2) {                       /* weapons: 3D model */
            drawWeaponPickup(p->type - 1, p->x, bob, p->z, t + i);
            gfxEnable(GL_BLEND);
            gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            continue;
        }
        gfxBindTexture(GL_TEXTURE_2D,
                      texGet(p->type ? "pick_ammo" : "pick_health"));
        gfxColor4f(1, 1, 1, 1);
        gfxEnable(GL_ALPHA_TEST);                  /* transparent edges must not cover the water, drawn later */
        gfxAlphaGreater(0.1f);
        gfxBegin(GL_QUADS);
        billboard(p->x, bob, p->z, 0.5f, 1.0f);
        gfxEnd();
        gfxDisable(GL_ALPHA_TEST);
    }
    gfxDisable(GL_BLEND);
}

/* ------------------------------------------------------------------ */
/* HUD — the 3D held weapon is in player.c                            */

int vrReticle, vrDirect, vrNoCopy;
static const char *wname[3] = {"AXE", "PISTOL", "SHOTGUN"};

void drawHUD(void) {
    gfxMatrixMode(GL_PROJECTION);
    gfxLoadIdentity();
    gfxOrtho(0, screenW, screenH, 0, -1, 1);
    gfxMatrixMode(GL_MODELVIEW);
    gfxLoadIdentity();
    gfxDisable(GL_DEPTH_TEST);
    gfxDisable(GL_TEXTURE_2D);
    gfxDisable(GL_FOG);

    /* vignette: breathing dark edges (tighter if hurt); not on the stereo panel, it would frame a box in mid air */
    if (!stereo) {
        float v = 0.38f + 0.10f * sinf(levelTime * 1.2f) + (health < 35 ? 0.3f : 0);
        float b = 160, h = screenH - BARH;
        float r = health < 35 ? 0.15f : 0;
        gfxEnable(GL_BLEND);
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gfxShadeModel(GL_SMOOTH);
        gfxBegin(GL_QUADS);
        gfxColor4f(r, 0.02f, 0.03f, v); gfxVertex2f(0, 0); gfxVertex2f(0, h);
        gfxColor4f(r, 0.02f, 0.03f, 0); gfxVertex2f(b, h); gfxVertex2f(b, 0);
        gfxColor4f(r, 0.02f, 0.03f, v); gfxVertex2f(screenW, h); gfxVertex2f(screenW, 0);
        gfxColor4f(r, 0.02f, 0.03f, 0); gfxVertex2f(screenW - b, 0); gfxVertex2f(screenW - b, h);
        gfxColor4f(r, 0.02f, 0.03f, v); gfxVertex2f(screenW, 0); gfxVertex2f(0, 0);
        gfxColor4f(r, 0.02f, 0.03f, 0); gfxVertex2f(0, b); gfxVertex2f(screenW, b);
        gfxColor4f(r, 0.02f, 0.03f, v); gfxVertex2f(0, h); gfxVertex2f(screenW, h);
        gfxColor4f(r, 0.02f, 0.03f, 0); gfxVertex2f(screenW, h - b); gfxVertex2f(0, h - b);
        gfxEnd();
        gfxShadeModel(GL_FLAT);
        gfxDisable(GL_BLEND);
    }

    /* status bar: dark iron with bone border */
    gfxColor3f(0.05f, 0.06f, 0.06f);
    gfxRectf(0, screenH - BARH, screenW, screenH);
    gfxColor3f(0.42f, 0.40f, 0.34f);
    gfxRectf(0, screenH - BARH, screenW, screenH - BARH + 2);
    gfxColor3f(0.16f, 0.30f, 0.24f);
    gfxRectf(0, screenH - BARH + 2, screenW, screenH - BARH + 4);

    int y = screenH - BARH + 14;
    char num[32];
    /* health */
    gfxColor3f(0.70f, 0.68f, 0.60f);
    text(24 + safeL, y, 3, "HEALTH");
    float pulse = health < 35 ? 0.6f + 0.4f * sinf(levelTime * 8) : 1;
    gfxColor3f(0.85f * pulse, 0.10f, 0.08f);
    snprintf(num, sizeof(num), "%d", (int)health);
    text(24 + safeL, y + 24, 4, num);

    /* current weapon + ammo */
    int ax = 160 + safeL;
    gfxColor3f(0.70f, 0.68f, 0.60f);
    text(ax, y, 3, wname[curWeapon]);
    gfxColor3f(0.55f, 0.95f, 0.70f);
    if (curWeapon) {                                   /* magazine / reserve */
        int res = (int)(curWeapon == 1 ? bullets : shells);
        if (magAmmo[curWeapon] == 0) gfxColor3f(0.9f, 0.3f, 0.2f);
        snprintf(num, sizeof(num), "%d", magAmmo[curWeapon]);
        text(ax, y + 24, 4, num);
        gfxColor3f(0.45f, 0.6f, 0.5f);
        float rx = ax + textW(4, num) + 3;
        snprintf(num, sizeof(num), "/%d", res);
        text(rx, y + 30, 3, num);
        rx += textW(3, num) + 8;                        /* after the reserve, even with 3 digits */
        if (wState == WS_RELOAD) { gfxColor3f(0.75f, 0.72f, 0.64f); text(rx, y + 30, 2, "RELOADING"); }
    }

    /* weapon selector */
    int wx = 330 + safeL;
    for (int i = 0; i < 3; i++) {
        int len = (int)textW(2, wname[i]);
        if (i == curWeapon) gfxColor3f(0.30f, 0.60f, 0.45f);
        else gfxColor3f(0.16f, 0.18f, 0.17f);
        gfxRectf(wx - 5, y - 5, wx + len + 3, y + 15);
        float k = owned[i] ? 1 : 0.6f;                /* weapon not found yet: dimmed */
        gfxColor3f(i == curWeapon ? 0.02f : 0.55f * k, i == curWeapon ? 0.05f : 0.55f * k,
                  i == curWeapon ? 0.04f : 0.50f * k);
        text(wx, y, 2, wname[i]);
        wx += len + 18;
    }

    /* souls left + level */
    gfxColor3f(0.70f, 0.68f, 0.60f);
    snprintf(num, sizeof(num), "SOULS %d", soulsLeft());
    text(330 + safeL, y + 30, 3, num);
    snprintf(num, sizeof(num), "LEVEL %d", level + 1);
    text(520 + safeL, y + 30, 3, num);

    /* total ammo on the right */
    gfxColor3f(0.70f, 0.68f, 0.60f);
    text(screenW - safeR - 290, y, 3, "BULLETS");
    text(screenW - safeR - 290, y + 26, 3, "SHELLS");
    gfxColor3f(0.55f, 0.95f, 0.70f);
    snprintf(num, sizeof(num), "%d", (int)bullets); text(screenW - safeR - 90, y, 3, num);
    snprintf(num, sizeof(num), "%d", (int)shells);  text(screenW - safeR - 90, y + 26, 3, num);

    /* crosshair */
    gfxColor3f(0.75f, 0.85f, 0.80f);
    int cx = screenW / 2, cy = (screenH - HUDH) / 2;
    if (!vrReticle) {
        gfxRectf(cx - 1, cy - 1, cx + 1, cy + 1);
        gfxRectf(cx - 9, cy - 1, cx - 5, cy + 1);
        gfxRectf(cx + 5, cy - 1, cx + 9, cy + 1);
        gfxRectf(cx - 1, cy + 5, cx + 1, cy + 9);
    }

    /* messages */
    if (msgT > 0) {
        gfxColor3f(0.60f, 1.0f, 0.75f);
        textGhost(screenW / 2, screenH - BARH - 90, 3, hudMsg);
    }

    /* red damage flash */
    if (hurtT > 0) {
        gfxEnable(GL_BLEND);
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gfxColor4f(0.5f, 0.0f, 0.02f, hurtT * 1.1f);
        gfxRectf(0, 0, screenW, screenH - BARH);
        gfxDisable(GL_BLEND);
    }
    gfxEnable(GL_DEPTH_TEST);
    gfxEnable(GL_FOG);
}

void drawOverlay(int s, const char *l1, const char *l2, const char *l3) {
    gfxMatrixMode(GL_PROJECTION);
    gfxLoadIdentity();
    gfxOrtho(0, screenW, screenH, 0, -1, 1);
    gfxMatrixMode(GL_MODELVIEW);
    gfxLoadIdentity();
    gfxDisable(GL_DEPTH_TEST);
    gfxDisable(GL_TEXTURE_2D);
    gfxDisable(GL_FOG);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxColor4f(0, 0.02f, 0.02f, 0.5f);
    gfxRectf(0, 0, screenW, screenH);
    gfxDisable(GL_BLEND);
    float fl = 0.85f + 0.15f * sinf((float)SDL_GetTicks() / 130.0f);
    gfxColor3f(0.05f, 0.1f, 0.08f);                     /* shadow */
    textC(screenW / 2 + 4, screenH / 2 - 60 - s * 6 + 4, s, l1);
    gfxColor3f(0.45f * fl, 1.0f * fl, 0.70f * fl);
    textGhost(screenW / 2, screenH / 2 - 60 - s * 6, s, l1);
    gfxColor3f(0.75f, 0.72f, 0.64f);
    if (l2 && *l2) textC(screenW / 2, screenH / 2 + 20, s - 1 > 3 ? 3 : s - 1, l2);
    if (l3 && *l3) textC(screenW / 2, screenH / 2 + 60, 2, l3);
    gfxEnable(GL_DEPTH_TEST);
    gfxEnable(GL_FOG);
}

int saveArmed = -1;

void drawMenu(void) {
    static const char *const HEAD[PG_N] = {"DARK FOREST", "PAUSED", "SETTINGS", "VIDEO", "EFFECTS", "AUDIO", "CONTROLS", "GAME", "SAVE GAME", "LOAD GAME", "QUIT THE GAME?"};
    int page = menuPage(), n = menuCount(), s = page == PG_TITLE ? 11 : 6;
    drawOverlay(6, "", "", "");                        /* dims the scene, sets up 2D */
    gfxDisable(GL_DEPTH_TEST);
    gfxDisable(GL_FOG);
    gfxColor3f(0.45f, 1.0f, 0.70f);
    textGhost(screenW / 2, MENU_Y(0) - 60 - s * 6, s, HEAD[page]);
    for (int i = 0; i < n; i++) {
        int item = menuItem(i), on = i == menuSel();
        float y = MENU_Y(i) - 9;
        if (on) gfxColor3f(0.45f, 1.0f, 0.70f);
        else gfxColor3f(0.75f, 0.72f, 0.64f);
        if (item >= ACT_SLOT && item <= ACT_SLOT_LAST) {
            int slot = item - ACT_SLOT;
            if (saveArmed == slot && (!on || page != PG_SAVE)) saveArmed = -1;   /* moved away: not confirmed */
            textC(screenW / 2, y, 3, saveArmed == slot ? "PRESS AGAIN TO OVERWRITE" : saveLabel(slot));
            if (on) {
                textC(screenW / 2 - 320, y, 3, ">");
                textC(screenW / 2 + 320, y, 3, "<");
            }
        } else if (item >= SET_N) {
            textC(screenW / 2, y, 3, settingsLabel(item));
            if (on) {
                textC(screenW / 2 - 130, y, 3, ">");
                textC(screenW / 2 + 130, y, 3, "<");
            }
        } else {
            char v[32];
            settingsValue(item, v, sizeof(v));
            text(screenW / 2 - 260, y, 3, settingsLabel(item));
            textC(screenW / 2 + 180, y, 3, v);
            if (on) {
                textC(screenW / 2 + 80, y, 3, "<");
                textC(screenW / 2 + 280, y, 3, ">");
            }
        }
    }
    if (page != PG_SAVE) saveArmed = -1;
    gfxColor3f(0.75f, 0.72f, 0.64f);
    textC(screenW / 2, MENU_Y(n) + 10, 2, touchActive() ? "TAP AN ITEM  -  CHOOSE BACK TO RETURN" : "ARROWS AND ENTER, OR MOUSE  -  ESC TO GO BACK");
    gfxEnable(GL_DEPTH_TEST);
    gfxEnable(GL_FOG);
}

void drawBrightness(void) {
    float k = cfg.brightness / 10.0f;
    if (cfg.brightness == 10) return;
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_TEXTURE_2D); gfxDisable(GL_FOG);
    gfxEnable(GL_BLEND);
    /* multiply, so black stays black: dst * k, or dst * 1 + dst * (k - 1) */
    if (k < 1) { gfxBlendFunc(GL_ZERO, GL_SRC_COLOR); gfxColor3f(k, k, k); }
    else { gfxBlendFunc(GL_DST_COLOR, GL_ONE); gfxColor3f(k - 1, k - 1, k - 1); }
    gfxRectf(0, 0, 1, 1);
    gfxDisable(GL_BLEND);
    gfxEnable(GL_DEPTH_TEST); gfxEnable(GL_TEXTURE_2D); gfxEnable(GL_FOG);
}

void drawFps(int fps) {
    char s[16];
    snprintf(s, sizeof(s), "%d FPS", fps);
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, screenW, screenH, 0, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_FOG);
#ifdef MOBILE
    int sc = 4;                                           /* a phone is held at arm's length */
#else
    int sc = 2;
#endif
    float x = 10 + safeL, w = textW(sc, s);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxColor4f(0.02f, 0.03f, 0.03f, 0.6f);               /* a dark plate: the thin letters vanish on a bright scene */
    gfxRectf(x - 6, 4, x + w + 6, 8 + 8 * sc + 4);
    gfxDisable(GL_BLEND);
    gfxColor3f(0.85f, 0.95f, 0.85f);
    text(x, 8, sc, s);
    gfxEnable(GL_DEPTH_TEST); gfxEnable(GL_FOG);
}
