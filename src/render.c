/* DRAWING: monsters, wraiths, ghosts, pickups, held weapon, HUD.
 * Terrain, sky, objects and particles are in world.c. */
#include "forest.h"

/* textured billboard always facing the camera (base at cy) */
static void billboard(float cx, float cy, float cz, float w, float h) {
    float rx = cosf(playerYaw), rz = -sinf(playerYaw);
    glTexCoord2f(0, 1); glVertex3f(cx - rx * w, cy, cz - rz * w);
    glTexCoord2f(1, 1); glVertex3f(cx + rx * w, cy, cz + rz * w);
    glTexCoord2f(1, 0); glVertex3f(cx + rx * w, cy + h, cz + rz * w);
    glTexCoord2f(0, 0); glVertex3f(cx - rx * w, cy + h, cz - rz * w);
}

/* mound of loose earth over a still-buried monster */
static void drawMound(Mon *m) {                  /* props/mound.obj: turned at random, swells when something moves below */
    float g = groundH(m->x, m->z), t = levelTime * 3 + m->x;
    float twitch = sinf(t) > 0.9f ? 0.05f : 0;
    glPushMatrix();
    glTranslatef(m->x, g - 0.05f, m->z);
    glRotatef(m->z * 57.3f, 0, 1, 0);
    glScalef(1, (0.37f + twitch) / 0.37f, 1);
    glTranslatef(0, 0.05f, 0);
    glCallList(objList("props/mound"));
    glPopMatrix();
}

/* tilt around the feet as physics says */
static void leanRot(Mon *m) {
    if (m->quad && m->pin > 0) return;            /* on top of you it rests on you, not on the slope (like dogToWorld) */
    float a = sqrtf(m->tx * m->tx + m->tz * m->tz);
    if (a > 1e-3f) glRotatef(a * 57.29578f, m->tz / a, 0, -m->tx / a);
}

void drawMons(void) {
    /* drawWorld sets the lights (moon, lanterns, muzzle flash) */
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glShadeModel(GL_SMOOTH);
    glDisable(GL_TEXTURE_2D);

    for (int i = 0; i < nmon; i++) {
        Mon *m = &mons[i];
        if (!m->alive && m->die <= 0) continue;
        if (m->rise >= 0.999f && !m->rising) { drawMound(m); continue; }
        float g = groundH(m->x, m->z);
        glPushMatrix();
        if (m->type == 3) {                                 /* floating wraith */
            glTranslatef(m->x, g + 0.35f + 0.18f * sinf(levelTime * 1.7f + m->z), m->z);
            leanRot(m);
            glRotatef(m->faceA * 180.0f / 3.14159265f, 0, 1, 0);
            drawWraith(m);
            glPopMatrix();
            glEnable(GL_COLOR_MATERIAL);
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
        glTranslatef(m->x + so[0], y0 + so[1], m->z + so[2]);
        leanRot(m);
        glRotatef(m->faceA * 180.0f / 3.14159265f, 0, 1, 0);
        if (m->rise > 0) glRotatef(m->rise * 25.0f, 1, 0, 0);   /* comes out bent forward */
        drawMonModel(m);
        glPopMatrix();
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
    glEnable(GL_COLOR_MATERIAL);

    glShadeModel(GL_FLAT);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_LIGHTING);

    /* --- ghoul projectiles: skulls ablaze with green light --- */
    GLfloat black[4] = {0, 0, 0, 1}, fogc[4];
    glGetFloatv(GL_FOG_COLOR, fogc);
    glFogfv(GL_FOG_COLOR, black);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texGet("proj_skull"));
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    for (int i = 0; i < nproj; i++) {
        float p = 0.8f + 0.2f * sinf(levelTime * 25.0f + i);
        float y = groundH(projs[i].x, projs[i].z) + 1.0f;
        glColor4f(1, 1, 1, p);
        glBegin(GL_QUADS);
        billboard(projs[i].x, y, projs[i].z, 0.38f, 0.76f);
        glEnd();
    }
    glDepthMask(GL_TRUE);
    glFogfv(GL_FOG_COLOR, fogc);
    glColor4f(1, 1, 1, 1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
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
    glColor4f(r, g, b, a);
    glVertex3f(cx + rx * u, cy + v, cz + rz * u);
}

static void drawGhost(float cx, float cy, float cz, float t, float a) {
    const float R = 0.55f, G = 0.95f, B = 0.88f;
    /* robe: strip widening downwards, frayed hem */
    glBegin(GL_TRIANGLE_STRIP);
    for (int k = 0; k <= 10; k++) {
        float v = -k * 0.16f;                         /* from the shoulders down */
        float w = 0.22f + k * 0.035f;
        float sway = sinf(t * 2.2f + k * 0.55f) * 0.05f * k;
        float al = a * (1.0f - k / 10.0f);
        gv(cx, cy, cz, sway - w, v, al * 0.75f, R, G, B);
        gv(cx, cy, cz, sway + w, v, al * 0.75f, R, G, B);
    }
    glEnd();
    /* outstretched swaying arms */
    for (int s = -1; s <= 1; s += 2) {
        glBegin(GL_TRIANGLE_STRIP);
        for (int k = 0; k <= 6; k++) {
            float u = s * (0.20f + k * 0.09f);
            float v = -0.05f + sinf(t * 3.0f + k * 0.7f + s) * 0.04f * k - k * 0.03f;
            float al = a * 0.6f * (1.0f - k / 7.0f);
            gv(cx, cy, cz, u, v + 0.05f, al, R, G, B);
            gv(cx, cy, cz, u, v - 0.07f, al, R, G, B);
        }
        glEnd();
    }
    /* head: disc with soft edge */
    glBegin(GL_TRIANGLE_FAN);
    gv(cx, cy, cz, 0, 0.30f, a, 0.85f, 1.0f, 0.95f);
    for (int k = 0; k <= 16; k++) {
        float an = k * 6.2832f / 16;
        gv(cx, cy, cz, cosf(an) * 0.22f, 0.30f + sinf(an) * 0.26f, a * 0.15f, R, G, B);
    }
    glEnd();
}

void drawGhosts(void) {
    if (nghost < 0 || ghostLevel != level) ghostInit();
    float t = levelTime + (float)SDL_GetTicks() / 1000.f * (state != ST_PLAY);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glShadeModel(GL_SMOOTH);                          /* faded alpha */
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
        glGetFloatv(GL_FOG_COLOR, fogc);
        glFogfv(GL_FOG_COLOR, black);                 /* additive + fog */
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);            /* glow */
        drawGhost(x, y, z, t + ph, a);
        glFogfv(GL_FOG_COLOR, fogc);
        /* empty sockets: dark eyes over the glow */
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBegin(GL_QUADS);
        for (int s = -1; s <= 1; s += 2) {
            float u = s * 0.08f, v = 0.34f;
            gv(x, y, z, u - 0.04f, v - 0.05f, a * 1.4f, 0.02f, 0.04f, 0.05f);
            gv(x, y, z, u + 0.04f, v - 0.05f, a * 1.4f, 0.02f, 0.04f, 0.05f);
            gv(x, y, z, u + 0.04f, v + 0.04f, a * 1.4f, 0.02f, 0.04f, 0.05f);
            gv(x, y, z, u - 0.04f, v + 0.04f, a * 1.4f, 0.02f, 0.04f, 0.05f);
        }
        glEnd();
    }
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glColor4f(1, 1, 1, 1);
    glShadeModel(GL_FLAT);
    glEnable(GL_TEXTURE_2D);
}

void drawPickups(void) {
    float t = (float)SDL_GetTicks() / 1000.f;
    glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (int i = 0; i < npick; i++) {
        Pickup *p = &picks[i];
        if (p->taken) continue;
        float bob = sinf(t * 2.5f + i) * 0.12f + 0.2f + groundH(p->x, p->z);
        if (p->type >= 2) {                       /* weapons: 3D model */
            drawWeaponPickup(p->type - 1, p->x, bob, p->z, t + i);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            continue;
        }
        glBindTexture(GL_TEXTURE_2D,
                      texGet(p->type ? "pick_ammo" : "pick_health"));
        glColor4f(1, 1, 1, 1);
        glEnable(GL_ALPHA_TEST);                  /* transparent edges must not cover the water, drawn later */
        glAlphaFunc(GL_GREATER, 0.1f);
        glBegin(GL_QUADS);
        billboard(p->x, bob, p->z, 0.5f, 1.0f);
        glEnd();
        glDisable(GL_ALPHA_TEST);
    }
    glDisable(GL_BLEND);
}

/* ------------------------------------------------------------------ */
/* HUD — the 3D held weapon is in player.c                            */

static const char *wname[3] = {"AXE", "PISTOL", "SHOTGUN"};

void drawHUD(void) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, screenW, screenH, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_FOG);

    /* vignette: breathing dark edges (tighter if hurt) */
    {
        float v = 0.38f + 0.10f * sinf(levelTime * 1.2f) + (health < 35 ? 0.3f : 0);
        float b = 160, h = screenH - HUDH;
        float r = health < 35 ? 0.15f : 0;
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glShadeModel(GL_SMOOTH);
        glBegin(GL_QUADS);
        glColor4f(r, 0.02f, 0.03f, v); glVertex2f(0, 0); glVertex2f(0, h);
        glColor4f(r, 0.02f, 0.03f, 0); glVertex2f(b, h); glVertex2f(b, 0);
        glColor4f(r, 0.02f, 0.03f, v); glVertex2f(screenW, h); glVertex2f(screenW, 0);
        glColor4f(r, 0.02f, 0.03f, 0); glVertex2f(screenW - b, 0); glVertex2f(screenW - b, h);
        glColor4f(r, 0.02f, 0.03f, v); glVertex2f(screenW, 0); glVertex2f(0, 0);
        glColor4f(r, 0.02f, 0.03f, 0); glVertex2f(0, b); glVertex2f(screenW, b);
        glColor4f(r, 0.02f, 0.03f, v); glVertex2f(0, h); glVertex2f(screenW, h);
        glColor4f(r, 0.02f, 0.03f, 0); glVertex2f(screenW, h - b); glVertex2f(0, h - b);
        glEnd();
        glShadeModel(GL_FLAT);
        glDisable(GL_BLEND);
    }

    /* status bar: dark iron with bone border */
    glColor3f(0.05f, 0.06f, 0.06f);
    glRectf(0, screenH - HUDH, screenW, screenH);
    glColor3f(0.42f, 0.40f, 0.34f);
    glRectf(0, screenH - HUDH, screenW, screenH - HUDH + 2);
    glColor3f(0.16f, 0.30f, 0.24f);
    glRectf(0, screenH - HUDH + 2, screenW, screenH - HUDH + 4);

    int y = screenH - HUDH + 14;
    char num[32];
    /* health */
    glColor3f(0.70f, 0.68f, 0.60f);
    text(24, y, 3, "HEALTH");
    float pulse = health < 35 ? 0.6f + 0.4f * sinf(levelTime * 8) : 1;
    glColor3f(0.85f * pulse, 0.10f, 0.08f);
    snprintf(num, sizeof(num), "%d", (int)health);
    text(24, y + 24, 4, num);

    /* current weapon + ammo */
    int ax = 160;
    glColor3f(0.70f, 0.68f, 0.60f);
    text(ax, y, 3, wname[curWeapon]);
    glColor3f(0.55f, 0.95f, 0.70f);
    if (curWeapon) {                                   /* magazine / reserve */
        int res = (int)(curWeapon == 1 ? bullets : shells);
        if (magAmmo[curWeapon] == 0) glColor3f(0.9f, 0.3f, 0.2f);
        snprintf(num, sizeof(num), "%d", magAmmo[curWeapon]);
        text(ax, y + 24, 4, num);
        glColor3f(0.45f, 0.6f, 0.5f);
        float rx = ax + textW(4, num) + 3;
        snprintf(num, sizeof(num), "/%d", res);
        text(rx, y + 30, 3, num);
        rx += textW(3, num) + 8;                        /* after the reserve, even with 3 digits */
        if (wState == WS_RELOAD) { glColor3f(0.75f, 0.72f, 0.64f); text(rx, y + 30, 2, "RELOADING"); }
    }

    /* weapon selector */
    int wx = 330;
    for (int i = 0; i < 3; i++) {
        int len = (int)textW(2, wname[i]);
        if (i == curWeapon) glColor3f(0.30f, 0.60f, 0.45f);
        else glColor3f(0.16f, 0.18f, 0.17f);
        glRectf(wx - 5, y - 5, wx + len + 3, y + 15);
        float k = owned[i] ? 1 : 0.6f;                /* weapon not found yet: dimmed */
        glColor3f(i == curWeapon ? 0.02f : 0.55f * k, i == curWeapon ? 0.05f : 0.55f * k,
                  i == curWeapon ? 0.04f : 0.50f * k);
        text(wx, y, 2, wname[i]);
        wx += len + 18;
    }

    /* souls left + level */
    glColor3f(0.70f, 0.68f, 0.60f);
    snprintf(num, sizeof(num), "SOULS %d", soulsLeft());
    text(330, y + 30, 3, num);
    snprintf(num, sizeof(num), "LEVEL %d", level + 1);
    text(520, y + 30, 3, num);

    /* total ammo on the right */
    glColor3f(0.70f, 0.68f, 0.60f);
    text(screenW - 290, y, 3, "BULLETS");
    text(screenW - 290, y + 26, 3, "SHELLS");
    glColor3f(0.55f, 0.95f, 0.70f);
    snprintf(num, sizeof(num), "%d", (int)bullets); text(screenW - 90, y, 3, num);
    snprintf(num, sizeof(num), "%d", (int)shells);  text(screenW - 90, y + 26, 3, num);

    /* crosshair */
    glColor3f(0.75f, 0.85f, 0.80f);
    int cx = screenW / 2, cy = (screenH - HUDH) / 2;
    glRectf(cx - 1, cy - 1, cx + 1, cy + 1);
    glRectf(cx - 9, cy - 1, cx - 5, cy + 1);
    glRectf(cx + 5, cy - 1, cx + 9, cy + 1);
    glRectf(cx - 1, cy + 5, cx + 1, cy + 9);

    /* messages */
    if (msgT > 0) {
        glColor3f(0.60f, 1.0f, 0.75f);
        textGhost(screenW / 2, screenH - HUDH - 90, 3, hudMsg);
    }

    /* red damage flash */
    if (hurtT > 0) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4f(0.5f, 0.0f, 0.02f, hurtT * 1.1f);
        glRectf(0, 0, screenW, screenH - HUDH);
        glDisable(GL_BLEND);
    }
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FOG);
}

void drawOverlay(int s, const char *l1, const char *l2, const char *l3) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, screenW, screenH, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_FOG);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0, 0.02f, 0.02f, 0.5f);
    glRectf(0, 0, screenW, screenH);
    glDisable(GL_BLEND);
    float fl = 0.85f + 0.15f * sinf((float)SDL_GetTicks() / 130.0f);
    glColor3f(0.05f, 0.1f, 0.08f);                     /* shadow */
    textC(screenW / 2 + 4, screenH / 2 - 60 - s * 6 + 4, s, l1);
    glColor3f(0.45f * fl, 1.0f * fl, 0.70f * fl);
    textGhost(screenW / 2, screenH / 2 - 60 - s * 6, s, l1);
    glColor3f(0.75f, 0.72f, 0.64f);
    if (l2 && *l2) textC(screenW / 2, screenH / 2 + 20, s - 1 > 3 ? 3 : s - 1, l2);
    if (l3 && *l3) textC(screenW / 2, screenH / 2 + 60, 2, l3);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FOG);
}

int saveArmed = -1;

void drawMenu(void) {
    static const char *const HEAD[PG_N] = {"DARK FOREST", "PAUSED", "SETTINGS", "VIDEO", "EFFECTS", "AUDIO", "CONTROLS", "GAME", "SAVE GAME", "LOAD GAME", "QUIT THE GAME?"};
    int page = menuPage(), n = menuCount(), s = page == PG_TITLE ? 11 : 6;
    drawOverlay(6, "", "", "");                        /* dims the scene, sets up 2D */
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_FOG);
    glColor3f(0.45f, 1.0f, 0.70f);
    textGhost(screenW / 2, MENU_Y(0) - 60 - s * 6, s, HEAD[page]);
    for (int i = 0; i < n; i++) {
        int item = menuItem(i), on = i == menuSel();
        float y = MENU_Y(i) - 9;
        if (on) glColor3f(0.45f, 1.0f, 0.70f);
        else glColor3f(0.75f, 0.72f, 0.64f);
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
    glColor3f(0.75f, 0.72f, 0.64f);
    textC(screenW / 2, MENU_Y(n) + 10, 2, "ARROWS AND ENTER, OR MOUSE  -  ESC TO GO BACK");
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FOG);
}

void drawBrightness(void) {
    float k = cfg.brightness / 10.0f;
    if (cfg.brightness == 10) return;
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, 1, 0, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_TEXTURE_2D); glDisable(GL_FOG);
    glEnable(GL_BLEND);
    /* multiply, so black stays black: dst * k, or dst * 1 + dst * (k - 1) */
    if (k < 1) { glBlendFunc(GL_ZERO, GL_SRC_COLOR); glColor3f(k, k, k); }
    else { glBlendFunc(GL_DST_COLOR, GL_ONE); glColor3f(k - 1, k - 1, k - 1); }
    glRectf(0, 0, 1, 1);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST); glEnable(GL_TEXTURE_2D); glEnable(GL_FOG);
}

void drawFps(int fps) {
    char s[16];
    snprintf(s, sizeof(s), "%d FPS", fps);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, screenW, screenH, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_FOG);
    glColor3f(0.75f, 0.72f, 0.64f);
    text(10, 8, 2, s);
    glEnable(GL_DEPTH_TEST); glEnable(GL_FOG);
}
