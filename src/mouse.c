/* MOUSE — does this machine give us relative mouse motion? */
#include "forest.h"
#include <math.h>

/* Relative mouse motion is the default everywhere. In a VM that hands the guest only an absolute pointer
   (no "optimize for games" capture) set FOREST_ABSMOUSE=1: the game then reads the plain cursor steps. */
int mouseAbsolute(void) {
    const char *env = getenv("FOREST_ABSMOUSE");
    return env && atoi(env);
}

/* Without relative motion the view follows the cursor steps (main.c) and, so that it never runs out of
   screen, keeps turning while the cursor sits in the outer 10% of the window: faster the closer to the edge.
   k = radians per pixel of hand; the very edge turns 800 px/s. */
void mouseLook(SDL_Window *win, float dt, float k, float *dyaw, float *dpitch) {
    float x, y;
    int w, h;
    *dyaw = *dpitch = 0;
    SDL_GetMouseState(&x, &y);
    SDL_GetWindowSize(win, &w, &h);
    if (SDL_GetMouseFocus() != win) return;      /* the cursor left: its last position is stale */
    float nx = (x - w / 2) / (w / 2), ny = (y - h / 2) / (h / 2);
    float ax = fmaxf(0, fabsf(nx) - 0.9f) * 10, ay = fmaxf(0, fabsf(ny) - 0.9f) * 10;   /* 0 inside, 1 on the edge */
    ax = fminf(ax, 1); ay = fminf(ay, 1);
    *dyaw = -(nx < 0 ? -1 : 1) * ax * 800 * dt * k;
    *dpitch = (ny < 0 ? -1 : 1) * ay * 800 * dt * k;
}

/* A VM delivers the cursor in irregular bursts: collect the steps and let them out over ~60 ms, so the view glides. */
static float accX, accY;
void mouseAdd(float dx, float dy) { accX += dx; accY += dy; }
void mouseTake(float dt, float *dx, float *dy) {
    float f = 1 - expf(-dt / 0.06f);
    *dx = accX * f; *dy = accY * f;
    accX -= *dx; accY -= *dy;
}
