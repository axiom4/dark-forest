/* TEXT — two ghostly fonts in a single texture (tools/gen_font.py):
 * a narrow readable one for bar and messages, a thorny one for titles. */
#include "forest.h"
#include "font_data.h"

#define TITLE 6                               /* from this size up: title font */

static int glyph(int c) {
    if (c >= 'a' && c <= 'z') c -= 32;
    return c >= 32 && c < 96 ? c - 32 : -1;
}

/* s: capitals 6*s high; gap = air between letters */
static float capH(int s) { return 6.0f * s; }
static float gap(int s) { return 0.25f * s; }

float textW(int s, const char *str) {
    float w = 0;
    for (; *str; str++) {
        int g = glyph((unsigned char)*str);
        if (g >= 0) w += fontAdv[s >= TITLE][g] * capH(s) + gap(s);
    }
    return w;
}

/* sway: how much each letter wavers, on its own */
static void run(float x, float y, int s, const char *str, float sway) {
    static int filtered;
    GLuint t = texGet("font");
    float k = capH(s) / F_CAP, c = F_CELL * k, now = SDL_GetTicks() / 1000.0f;
    y -= 0.5f * s;
    glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, t);
    if (!filtered) {                          /* the other textures are deliberately pixelated, the letters are not */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, -0.6f);
        filtered = 1;
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBegin(GL_QUADS);
    for (int i = 0; *str; str++, i++) {
        int g = glyph((unsigned char)*str);
        if (g < 0) continue;
        float u = (g % 16) / 16.0f, v = (g / 16 + (s >= TITLE ? 4 : 0)) / 8.0f;
        float gx = x - F_PADX * k, gy = y - F_PADY * k + sway * sinf(now * 1.7f + i * 0.9f);
        glTexCoord2f(u, v); glVertex2f(gx, gy);
        glTexCoord2f(u + 1 / 16.0f, v); glVertex2f(gx + c, gy);
        glTexCoord2f(u + 1 / 16.0f, v + 1 / 8.0f); glVertex2f(gx + c, gy + c);
        glTexCoord2f(u, v + 1 / 8.0f); glVertex2f(gx, gy + c);
        x += fontAdv[s >= TITLE][g] * capH(s) + gap(s);
    }
    glEnd();
    glPopAttrib();
}

void text(float x, float y, int s, const char *str) { run(x, y, s, str, 0); }

void textC(float xc, float y, int s, const char *str) { run(xc - textW(s, str) / 2, y, s, str, 0); }

/* centered, with two transparent echoes floating around it like a ghost */
void textGhost(float xc, float y, int s, const char *str) {
    GLfloat c[4];
    float x = xc - textW(s, str) / 2, t = SDL_GetTicks() / 1000.0f, sway = 0.25f * s;
    glGetFloatv(GL_CURRENT_COLOR, c);
    for (int i = 0; i < 2; i++) {
        float a = t * (0.7f + 0.4f * i) + i * 2.6f;
        glColor4f(c[0], c[1], c[2], 0.20f + 0.08f * sinf(a * 1.3f));
        run(x + s * 0.9f * sinf(a), y - s * (0.5f + 0.5f * cosf(a * 0.8f)), s, str, sway * 2);
    }
    glColor4fv(c);
    run(x, y, s, str, sway);
}
