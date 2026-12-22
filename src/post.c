/* POST-PROCESSING — bloom with the fixed pipeline
 *
 * 1. copy the scene into a texture;
 * 2. redraw it at 1/4 resolution and multiply it by itself twice
 *    (c^3): only the bright parts remain (flames, eyes, moon,
 *    muzzle flashes, runes), the darkness of night disappears;
 * 3. blur with two 9-sample passes of growing radius;
 * 4. moon rays: if the moon is on screen, the bright image is
 *    blurred radially from its center (repeated zooms); dark trunks
 *    interrupt it, so the rays pass between the trees;
 * 5. redraw the scene and add glow and rays.
 * Draws in the bottom-left area of the back buffer, then restores it. */
#include "forest.h"

static void quad(float ox, float oy) {
    gfxBegin(GL_QUADS);
    gfxTexCoord2f(0, 0); gfxVertex2f(ox, oy);
    gfxTexCoord2f(1, 0); gfxVertex2f(1 + ox, oy);
    gfxTexCoord2f(1, 1); gfxVertex2f(1 + ox, 1 + oy);
    gfxTexCoord2f(0, 1); gfxVertex2f(ox, 1 + oy);
    gfxEnd();
}

/* quad enlarged by s around (cx,cy) */
static void quadZoom(float cx, float cy, float s) {
    float x0 = cx - cx * s, y0 = cy - cy * s, x1 = cx + (1 - cx) * s, y1 = cy + (1 - cy) * s;
    gfxBegin(GL_QUADS);
    gfxTexCoord2f(0, 0); gfxVertex2f(x0, y0);
    gfxTexCoord2f(1, 0); gfxVertex2f(x1, y0);
    gfxTexCoord2f(1, 1); gfxVertex2f(x1, y1);
    gfxTexCoord2f(0, 1); gfxVertex2f(x0, y1);
    gfxEnd();
}

void texFit(GLuint *t, int *tw, int *th, int w, int h) {
    if (*t && *tw == w && *th == h) return;
    if (!*t) gfxGenTextures(1, t);
    *tw = w; *th = h;
    gfxBindTexture(GL_TEXTURE_2D, *t);
    gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gfxTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
}

void postBloom(int w, int h, float strength) {
    static GLuint tScene, tGlow, tRays;
    static int sw_, sh_, gw_, gh_, rw_, rh_;
    int gw = w / 4 > 1 ? w / 4 : 1, gh = h / 4 > 1 ? h / 4 : 1;
    texFit(&tScene, &sw_, &sh_, w, h);
    texFit(&tGlow, &gw_, &gh_, gw, gh);
    texFit(&tRays, &rw_, &rh_, gw, gh);

    gfxMatrixMode(GL_PROJECTION); gfxPushMatrix(); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxPushMatrix(); gfxLoadIdentity();
    gfxSaveState();
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_FOG); gfxDisable(GL_LIGHTING);
    gfxDisable(GL_CULL_FACE); gfxDisable(GL_ALPHA_TEST);
    gfxDepthMask(GL_FALSE);
    gfxEnable(GL_TEXTURE_2D);

    /* 1 */
    gfxBindTexture(GL_TEXTURE_2D, tScene);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);

    /* 2: soft c^3 threshold at 1/4 resolution */
    gfxViewport(0, 0, gw, gh);
    gfxDisable(GL_BLEND);
    gfxColor3f(1, 1, 1);
    quad(0, 0);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_DST_COLOR, GL_ZERO);
    for (int k = 0; k < 2; k++) quad(0, 0);
    gfxBindTexture(GL_TEXTURE_2D, tGlow);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, gw, gh);

    /* 3: blur */
    static const float off[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                    {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f}};
    for (int pass = 0; pass < 2; pass++) {
        float r = pass ? 3.5f : 1.5f;
        gfxDisable(GL_BLEND);
        gfxColor3f(0, 0, 0);
        gfxDisable(GL_TEXTURE_2D);
        quad(0, 0);                                   /* clear only the small area */
        gfxEnable(GL_TEXTURE_2D);
        gfxEnable(GL_BLEND);
        gfxBlendFunc(GL_ONE, GL_ONE);
        gfxColor3f(1.0f / 9, 1.0f / 9, 1.0f / 9);
        for (int k = 0; k < 9; k++) quad(off[k][0] * r / gw, off[k][1] * r / gh);
        gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, gw, gh);
    }

    /* 4: moon rays (radial blur in two rounds: short, then long) */
    int rays = moonVis > 0.01f && state != ST_DEAD;
    if (rays) {
        for (int pass = 0; pass < 2; pass++) {
            float step = pass ? 0.16f : 0.035f;
            gfxDisable(GL_BLEND); gfxDisable(GL_TEXTURE_2D);
            gfxColor3f(0, 0, 0); quad(0, 0);
            gfxEnable(GL_TEXTURE_2D); gfxEnable(GL_BLEND);
            gfxBlendFunc(GL_ONE, GL_ONE);
            gfxBindTexture(GL_TEXTURE_2D, pass ? tRays : tGlow);
            for (int k = pass ? 0 : 1; k < 9; k++) {          /* without the unshifted copy: the moon does not "burn out" */
                float wgt = (1 - k / 9.0f) * 0.24f;
                gfxColor3f(wgt, wgt, wgt);
                quadZoom(moonSX, moonSY, 1 + k * step);
            }
            gfxBindTexture(GL_TEXTURE_2D, tRays);
            gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, gw, gh);
        }
    }

    /* 5: scene + glow + rays */
    gfxViewport(0, 0, w, h);
    gfxDisable(GL_BLEND);
    gfxColor3f(1, 1, 1);
    gfxBindTexture(GL_TEXTURE_2D, tScene);
    quad(0, 0);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_ONE, GL_ONE);
    gfxColor3f(strength * 0.9f, strength, strength * 1.05f);
    gfxBindTexture(GL_TEXTURE_2D, tGlow);
    quad(0, 0);
    if (rays) {
        float k = moonVis * 0.65f;
        gfxColor3f(k * 0.85f, k * 0.95f, k);
        gfxBindTexture(GL_TEXTURE_2D, tRays);
        quad(0, 0);
    }

    gfxRestoreState();
    gfxDepthMask(GL_TRUE);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxColor4f(1, 1, 1, 1);
    gfxMatrixMode(GL_PROJECTION); gfxPopMatrix();
    gfxMatrixMode(GL_MODELVIEW); gfxPopMatrix();
}

/* ---- hurt vision ----
 * Below 80 health the sight blurs, doubles and closes in: the scene at 1/4
 * resolution is laid back over itself, more towards the edges, then the
 * edges go darker, throbbing like the heart. Same scale as the limp. */
static void ring(float r0, float a0, float r1, float a1) {      /* radius 1 = half screen */
    gfxBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= 32; i++) {
        float c = cosf(i * 6.2831853f / 32) * 0.5f, s = sinf(i * 6.2831853f / 32) * 0.5f;
        gfxColor4f(1, 1, 1, a0); gfxTexCoord2f(0.5f + c * r0, 0.5f + s * r0); gfxVertex2f(0.5f + c * r0, 0.5f + s * r0);
        gfxColor4f(1, 1, 1, a1); gfxTexCoord2f(0.5f + c * r1, 0.5f + s * r1); gfxVertex2f(0.5f + c * r1, 0.5f + s * r1);
    }
    gfxEnd();
}

void postHurt(int w, int h) {
    float k = state == ST_PLAY ? limpK(health) : 0;
    if (k <= 0) return;
    if (vrNoCopy) {                                              /* no copy of the scene to blur: a red frame and a veil that pulse instead */
        float a = k * (0.55f + 0.25f * sinf(SDL_GetTicks() * 0.006f));
        gfxMatrixMode(GL_PROJECTION); gfxPushMatrix(); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
        gfxMatrixMode(GL_MODELVIEW); gfxPushMatrix(); gfxLoadIdentity();
        gfxSaveState();
        gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_FOG); gfxDisable(GL_LIGHTING); gfxDisable(GL_TEXTURE_2D);
        gfxDisable(GL_CULL_FACE); gfxDisable(GL_ALPHA_TEST);
        gfxDepthMask(GL_FALSE);
        gfxEnable(GL_BLEND);
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        float mist = k * (0.16f + 0.09f * sinf(SDL_GetTicks() * 0.0021f));      /* and the sight clouds over: a grey veil that comes and goes */
        gfxColor4f(0.30f, 0.32f, 0.34f, mist);
        gfxBegin(GL_QUADS); gfxVertex2f(0, 0); gfxVertex2f(1, 0); gfxVertex2f(1, 1); gfxVertex2f(0, 1); gfxEnd();
        const float i0 = 0.30f;                                  /* the clear window: the middle stays readable to aim */
        gfxBegin(GL_QUADS);
        for (int s = 0; s < 4; s++) {                            /* bottom, right, top, left */
            float x0, y0, x1, y1, x2, y2, x3, y3;
            switch (s) {
            case 0: x0 = 0; y0 = 0; x1 = 1; y1 = 0; x2 = 1 - i0; y2 = i0; x3 = i0; y3 = i0; break;
            case 1: x0 = 1; y0 = 0; x1 = 1; y1 = 1; x2 = 1 - i0; y2 = 1 - i0; x3 = 1 - i0; y3 = i0; break;
            case 2: x0 = 1; y0 = 1; x1 = 0; y1 = 1; x2 = i0; y2 = 1 - i0; x3 = 1 - i0; y3 = 1 - i0; break;
            default: x0 = 0; y0 = 1; x1 = 0; y1 = 0; x2 = i0; y2 = i0; x3 = i0; y3 = 1 - i0; break;
            }
            gfxColor4f(0.6f, 0, 0, a); gfxVertex2f(x0, y0);
            gfxColor4f(0.6f, 0, 0, a); gfxVertex2f(x1, y1);
            gfxColor4f(0.6f, 0, 0, 0); gfxVertex2f(x2, y2);
            gfxColor4f(0.6f, 0, 0, 0); gfxVertex2f(x3, y3);
        }
        gfxEnd();
        gfxRestoreState();
        gfxMatrixMode(GL_PROJECTION); gfxPopMatrix();
        gfxMatrixMode(GL_MODELVIEW); gfxPopMatrix();
        return;
    }
    static GLuint tScene, tHalf, tSmall;
    static int sw_, sh_, hw_, hh_, qw_, qh_;
    int hw = w / 2 > 1 ? w / 2 : 1, hh = h / 2 > 1 ? h / 2 : 1, qw = w / 4 > 1 ? w / 4 : 1, qh = h / 4 > 1 ? h / 4 : 1;
    texFit(&tScene, &sw_, &sh_, w, h);
    texFit(&tHalf, &hw_, &hh_, hw, hh);
    texFit(&tSmall, &qw_, &qh_, qw, qh);

    gfxMatrixMode(GL_PROJECTION); gfxPushMatrix(); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxPushMatrix(); gfxLoadIdentity();
    gfxSaveState();
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_FOG); gfxDisable(GL_LIGHTING);
    gfxDisable(GL_CULL_FACE); gfxDisable(GL_ALPHA_TEST); gfxDisable(GL_BLEND);
    gfxDepthMask(GL_FALSE);
    gfxShadeModel(GL_SMOOTH);
    gfxEnable(GL_TEXTURE_2D);
    gfxColor3f(1, 1, 1);

    /* shrink in two halvings: one jump to 1/4 would shimmer */
    gfxBindTexture(GL_TEXTURE_2D, tScene);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    gfxViewport(0, 0, hw, hh);
    quad(0, 0);
    gfxBindTexture(GL_TEXTURE_2D, tHalf);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
    gfxViewport(0, 0, qw, qh);
    quad(0, 0);
    gfxBindTexture(GL_TEXTURE_2D, tSmall);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, qw, qh);
    for (int pass = 0; pass < 3; pass++) {
        float o = (pass + 0.5f) * (0.4f + 0.6f * k);
        for (int i = 0; i < 4; i++) {                           /* running average of 4 shifted copies, wider at every pass */
            gfxColor4f(1, 1, 1, 1.0f / (i + 1));
            gfxEnable(GL_BLEND);
            gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            quad((i & 1 ? o : -o) / qw, (i & 2 ? o : -o) / qh);
        }
        gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, qw, qh);
    }

    gfxViewport(0, 0, w, h);
    gfxDisable(GL_BLEND);
    gfxColor3f(1, 1, 1);
    gfxBindTexture(GL_TEXTURE_2D, tScene);
    quad(0, 0);
    gfxEnable(GL_BLEND);
    /* the eyes do not hold: every 3 s the focus slips and the sight doubles, then you blink it back enough to aim */
    float slip = 0.5f + 0.5f * sinf(levelTime * 2.1f), mid = k * (0.45f + 0.40f * slip);
    gfxColor4f(1, 1, 1, k * (0.20f + 0.25f * slip));
    quad(k * (0.006f + 0.014f * slip), k * 0.005f * sinf(levelTime * 1.3f));
    gfxBindTexture(GL_TEXTURE_2D, tSmall);
    ring(0, mid, 0.35f, fmaxf(mid, 0.70f * k));
    ring(0.35f, fmaxf(mid, 0.70f * k), 0.7f, k);
    ring(0.7f, k, 1.5f, k);

    gfxDisable(GL_TEXTURE_2D);                                    /* tunnel vision */
    gfxBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
    float beat = 0.5f + 0.5f * sinf(levelTime * 7), edge = 0.75f - 0.25f * k - 0.05f * k * beat;
    ring(edge - 0.2f, 0, edge + 0.4f, 0.30f * k);
    ring(edge + 0.4f, 0.30f * k, 1.5f, 0.50f * k);

    gfxRestoreState();
    gfxDepthMask(GL_TRUE);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gfxColor4f(1, 1, 1, 1);
    gfxMatrixMode(GL_PROJECTION); gfxPopMatrix();
    gfxMatrixMode(GL_MODELVIEW); gfxPopMatrix();
}
