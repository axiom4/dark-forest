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
