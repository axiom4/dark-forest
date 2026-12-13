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
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(ox, oy);
    glTexCoord2f(1, 0); glVertex2f(1 + ox, oy);
    glTexCoord2f(1, 1); glVertex2f(1 + ox, 1 + oy);
    glTexCoord2f(0, 1); glVertex2f(ox, 1 + oy);
    glEnd();
}

/* quad enlarged by s around (cx,cy) */
static void quadZoom(float cx, float cy, float s) {
    float x0 = cx - cx * s, y0 = cy - cy * s, x1 = cx + (1 - cx) * s, y1 = cy + (1 - cy) * s;
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(x0, y0);
    glTexCoord2f(1, 0); glVertex2f(x1, y0);
    glTexCoord2f(1, 1); glVertex2f(x1, y1);
    glTexCoord2f(0, 1); glVertex2f(x0, y1);
    glEnd();
}

void texFit(GLuint *t, int *tw, int *th, int w, int h) {
    if (*t && *tw == w && *th == h) return;
    if (!*t) glGenTextures(1, t);
    *tw = w; *th = h;
    glBindTexture(GL_TEXTURE_2D, *t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
}

void postBloom(int w, int h, float strength) {
    static GLuint tScene, tGlow, tRays;
    static int sw_, sh_, gw_, gh_, rw_, rh_;
    int gw = w / 4 > 1 ? w / 4 : 1, gh = h / 4 > 1 ? h / 4 : 1;
    texFit(&tScene, &sw_, &sh_, w, h);
    texFit(&tGlow, &gw_, &gh_, gw, gh);
    texFit(&tRays, &rw_, &rh_, gw, gh);

    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, 1, 0, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_VIEWPORT_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST); glDisable(GL_FOG); glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE); glDisable(GL_ALPHA_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    /* 1 */
    glBindTexture(GL_TEXTURE_2D, tScene);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);

    /* 2: soft c^3 threshold at 1/4 resolution */
    glViewport(0, 0, gw, gh);
    glDisable(GL_BLEND);
    glColor3f(1, 1, 1);
    quad(0, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_ZERO);
    for (int k = 0; k < 2; k++) quad(0, 0);
    glBindTexture(GL_TEXTURE_2D, tGlow);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, gw, gh);

    /* 3: blur */
    static const float off[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                    {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f}};
    for (int pass = 0; pass < 2; pass++) {
        float r = pass ? 3.5f : 1.5f;
        glDisable(GL_BLEND);
        glColor3f(0, 0, 0);
        glDisable(GL_TEXTURE_2D);
        quad(0, 0);                                   /* clear only the small area */
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glColor3f(1.0f / 9, 1.0f / 9, 1.0f / 9);
        for (int k = 0; k < 9; k++) quad(off[k][0] * r / gw, off[k][1] * r / gh);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, gw, gh);
    }

    /* 4: moon rays (radial blur in two rounds: short, then long) */
    int rays = moonVis > 0.01f && state != ST_DEAD;
    if (rays) {
        for (int pass = 0; pass < 2; pass++) {
            float step = pass ? 0.16f : 0.035f;
            glDisable(GL_BLEND); glDisable(GL_TEXTURE_2D);
            glColor3f(0, 0, 0); quad(0, 0);
            glEnable(GL_TEXTURE_2D); glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            glBindTexture(GL_TEXTURE_2D, pass ? tRays : tGlow);
            for (int k = pass ? 0 : 1; k < 9; k++) {          /* without the unshifted copy: the moon does not "burn out" */
                float wgt = (1 - k / 9.0f) * 0.24f;
                glColor3f(wgt, wgt, wgt);
                quadZoom(moonSX, moonSY, 1 + k * step);
            }
            glBindTexture(GL_TEXTURE_2D, tRays);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, gw, gh);
        }
    }

    /* 5: scene + glow + rays */
    glViewport(0, 0, w, h);
    glDisable(GL_BLEND);
    glColor3f(1, 1, 1);
    glBindTexture(GL_TEXTURE_2D, tScene);
    quad(0, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glColor3f(strength * 0.9f, strength, strength * 1.05f);
    glBindTexture(GL_TEXTURE_2D, tGlow);
    quad(0, 0);
    if (rays) {
        float k = moonVis * 0.65f;
        glColor3f(k * 0.85f, k * 0.95f, k);
        glBindTexture(GL_TEXTURE_2D, tRays);
        quad(0, 0);
    }

    glPopAttrib();
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(1, 1, 1, 1);
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
}

/* ---- hurt vision ----
 * Below 80 health the sight blurs and closes in: the scene at 1/4
 * resolution is laid back over itself, more towards the edges, then the
 * edges go dark, throbbing like the heart. Same scale as the limp. */
static void ring(float r0, float a0, float r1, float a1) {      /* radius 1 = half screen */
    glBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= 32; i++) {
        float c = cosf(i * 6.2831853f / 32) * 0.5f, s = sinf(i * 6.2831853f / 32) * 0.5f;
        glColor4f(1, 1, 1, a0); glTexCoord2f(0.5f + c * r0, 0.5f + s * r0); glVertex2f(0.5f + c * r0, 0.5f + s * r0);
        glColor4f(1, 1, 1, a1); glTexCoord2f(0.5f + c * r1, 0.5f + s * r1); glVertex2f(0.5f + c * r1, 0.5f + s * r1);
    }
    glEnd();
}

void postHurt(int w, int h) {
    float k = state == ST_PLAY ? limpK(health) : 0;
    if (k <= 0) return;
    static GLuint tScene, tHalf, tSmall;
    static int sw_, sh_, hw_, hh_, qw_, qh_;
    int hw = w / 2 > 1 ? w / 2 : 1, hh = h / 2 > 1 ? h / 2 : 1, qw = w / 4 > 1 ? w / 4 : 1, qh = h / 4 > 1 ? h / 4 : 1;
    texFit(&tScene, &sw_, &sh_, w, h);
    texFit(&tHalf, &hw_, &hh_, hw, hh);
    texFit(&tSmall, &qw_, &qh_, qw, qh);

    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, 1, 0, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_VIEWPORT_BIT | GL_DEPTH_BUFFER_BIT | GL_LIGHTING_BIT);
    glDisable(GL_DEPTH_TEST); glDisable(GL_FOG); glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE); glDisable(GL_ALPHA_TEST); glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor3f(1, 1, 1);

    /* shrink in two halvings: one jump to 1/4 would shimmer */
    glBindTexture(GL_TEXTURE_2D, tScene);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    glViewport(0, 0, hw, hh);
    quad(0, 0);
    glBindTexture(GL_TEXTURE_2D, tHalf);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
    glViewport(0, 0, qw, qh);
    quad(0, 0);
    glBindTexture(GL_TEXTURE_2D, tSmall);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, qw, qh);
    for (int i = 0; i < 4; i++) {                               /* running average of 4 shifted copies */
        glColor4f(1, 1, 1, 1.0f / (i + 1));
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        quad((i & 1 ? 1.5f : -1.5f) / qw, (i & 2 ? 1.5f : -1.5f) / qh);
    }
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, qw, qh);

    glViewport(0, 0, w, h);
    glDisable(GL_BLEND);
    glColor3f(1, 1, 1);
    glBindTexture(GL_TEXTURE_2D, tScene);
    quad(0, 0);
    glEnable(GL_BLEND);                                          /* blur: the center stays readable enough to aim */
    glBindTexture(GL_TEXTURE_2D, tSmall);
    ring(0, 0.45f * k, 0.4f, 0.6f * k);
    ring(0.4f, 0.6f * k, 0.8f, k);
    ring(0.8f, k, 1.5f, k);

    glDisable(GL_TEXTURE_2D);                                    /* tunnel vision */
    glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
    float beat = 0.5f + 0.5f * sinf(levelTime * 7), edge = 0.75f - 0.25f * k - 0.05f * k * beat;
    ring(edge - 0.2f, 0, edge + 0.3f, 0.75f * k);
    ring(edge + 0.3f, 0.75f * k, 1.5f, 0.97f * k);

    glPopAttrib();
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(1, 1, 1, 1);
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
}
