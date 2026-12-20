/* DARK FOREST — horror FPS in a haunted forest, 7 levels.
 * SDL3 window and events, rendering through src/gfx.c; textures/models/audio in assets/.
 *
 * WASD or left stick = move | MOUSE or right stick = look | CLICK / CTRL / RT = fire
 * SPACE = jump | R = reload (when dead: restart) | 1/2/3 or wheel = switch weapon | ESC = pause
 * F11 / ALT+ENTER = fullscreen | F10 = change resolution
 * Title and pause menus: arrows + ENTER or mouse, ESC goes back
 *
 * Options: --fullscreen  --window  --res 1280x720 (in fullscreen only the height counts)
 * Video and audio choices are kept in settings.cfg (user data folder).
 */
#include "forest.h"
#ifdef QUEST
#include "xrmath.h"
#endif
#ifdef MOBILE
#include <SDL3/SDL_main.h>           /* the activity calls SDL_main */
#endif
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifdef _WIN32
#include <process.h>
#endif

int screenW = 960, screenH = 600, winW = 960, winH = 600;

/* ---- video ----------------------------------------------------------------
 * Window: F10 changes the window size (WINRES list).
 * Fullscreen: always "desktop" (no monitor mode changes, which on
 * macOS do not really happen); F10 changes the internal resolution: the scene
 * is drawn at rW×rH and then scaled up to the whole screen. */
static int rW = 960, rH = 600;                  /* rendering resolution */
static double playTime;                         /* run duration (s): does not restart on death, pause does not count */

/* recompute real pixels, rendering resolution and virtual HUD space */
static void SDLCALL audioFeed(void *u, SDL_AudioStream *s, int need, int total) {
    (void)total;
    Uint8 buf[8192];
    while (need > 0) {
        int n = need < (int)sizeof(buf) ? need : (int)sizeof(buf);
        n &= ~3;                                   /* whole stereo frames */
        if (n <= 0) break;
        audioCB(u, buf, n);
        SDL_PutAudioStreamData(s, buf, n);
        need -= n;
    }
}

static void syncSize(SDL_Window *win) {
    SDL_GetWindowSizeInPixels(win, &winW, &winH);
    if (winW < 1) winW = 1;
    if (winH < 1) winH = 1;
    rW = winW; rH = winH;
    if (cfg.fullscreen && FSH[cfg.fsRes] && FSH[cfg.fsRes] < winH) {
        rH = FSH[cfg.fsRes];
        rW = (int)((float)rH * winW / winH + 0.5f);
    }
    screenH = 600;
    screenW = (int)(600.0f * winW / winH + 0.5f);
    if (screenW < 800) { screenW = 800; screenH = (int)(800.0f * winH / winW + 0.5f); }   /* narrow windows */
    touchSafeArea(win);
}

static void applyVideo(SDL_Window *win) {
    if (cfg.fullscreen) SDL_SetWindowFullscreen(win, true);
    else {
        SDL_SetWindowFullscreen(win, false);
        SDL_SyncWindow(win);
        SDL_SetWindowSize(win, WINRES[cfg.winRes][0], WINRES[cfg.winRes][1]);
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
#if !defined(MOBILE) && !defined(QUEST)
    int iw, ih;                                                    /* Dock (macOS) and title bar (Windows); the .exe has its own icon resource */
    uint8_t *ipx = pngLoad("assets/icon/icon.png", &iw, &ih);
    if (ipx) {
        SDL_Surface *is = SDL_CreateSurfaceFrom(iw, ih, SDL_PIXELFORMAT_RGBA32, ipx, iw * 4);
        if (is) { SDL_SetWindowIcon(win, is); SDL_DestroySurface(is); }
        free(ipx);
    }
#endif
    }
    syncSize(win);
    settingsSave(settingsPath);
}

static void videoMsg(void) {
    char m[64];
    if (cfg.fullscreen) snprintf(m, sizeof(m), "FULLSCREEN %dX%d%s", rW, rH, FSH[cfg.fsRes] ? "" : " NATIVE");
    else snprintf(m, sizeof(m), "WINDOW %dX%d", winW, winH);
    setMsg(m);
}

/* if drawing below screen resolution: copy the scene into a
 * texture and stretch it over the whole window */
static void upscale(void) {
    static GLuint tex;
    static int tw, th;
    if (rW == winW && rH == winH) return;
    if (!tex || tw < winW || th < winH) {
        if (!tex) gfxGenTextures(1, &tex);
        tw = winW; th = winH;
        gfxBindTexture(GL_TEXTURE_2D, tex);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gfxTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    }
    gfxBindTexture(GL_TEXTURE_2D, tex);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, rW, rH);
    gfxViewport(0, 0, winW, winH);
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_FOG); gfxDisable(GL_LIGHTING); gfxDisable(GL_BLEND);
    gfxEnable(GL_TEXTURE_2D);
    gfxColor4f(1, 1, 1, 1);
    float u = (float)rW / tw, v = (float)rH / th;
    gfxBegin(GL_QUADS);
    gfxTexCoord2f(0, 0); gfxVertex2f(0, 0);
    gfxTexCoord2f(u, 0); gfxVertex2f(1, 0);
    gfxTexCoord2f(u, v); gfxVertex2f(1, 1);
    gfxTexCoord2f(0, v); gfxVertex2f(0, 1);
    gfxEnd();
    gfxEnable(GL_DEPTH_TEST);
}

static int running = 1, paused, restart;      /* restart: relaunch after the loop (renderer changed) */

/* ---- the frame ---------------------------------------------------------- */
int stereo;
const Eye *eye;

/* the 3D scene seen from the current eye (or the flat screen), into the w×h corner of the screen */
static void renderView(int w, int h) {
    gfxViewport(0, 0, w, h);
    gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gfxMatrixMode(GL_PROJECTION);
    gfxLoadIdentity();
    float n = 0.1f, f = 100;
    if (eye) {
        /* culling: the cone is viewTan high and viewTan*screenW/screenH wide, it must hold the eye's view */
        viewTan = fmaxf(fmaxf(eye->u, -eye->d), fmaxf(-eye->l, eye->r) * screenH / screenW);
        gfxFrustum(n * eye->l, n * eye->r, n * eye->d, n * eye->u, n, f);
    } else {
        float fk = fendK * fendK * (3 - 2 * fendK);      /* on the ground with the dog: wider framing, the whole action is visible */
        float a = (float)screenW / screenH, fov = (cfg.fov * 5 + 23 * fk) * 3.14159f / 180;
        viewTan = tanf(fov / 2);
        float tt = n * viewTan, rr = tt * a;
        gfxFrustum(-rr, rr, -tt, tt, n, f);
    }
    gfxMatrixMode(GL_MODELVIEW);
    gfxLoadIdentity();
    if (eye && eye->view) {                              /* headset: the real head pose, on a body that only turns */
        gfxMultMatrixf(eye->view);
        gfxRotatef(-eye->yaw * 180 / 3.14159f, 0, 1, 0);
    } else if (eye) {
        /* no sway, roll, limp dip or shake: a view that moves by itself makes you sick in a headset */
        gfxTranslatef(-eye->x, 0, 0);
        gfxRotatef(pitch * 180 / 3.14159f, 1, 0, 0);
        gfxRotatef(-playerYaw * 180 / 3.14159f, 0, 1, 0);
    } else {
        /* camera: sideways lean, shakes, recoil that raises the view */
        float sh = fminf(shake, 0.6f), tsec = SDL_GetTicks() / 1000.0f;
        if (state == ST_PLAY) headSway();
        gfxTranslatef(-0.14f * limpDip, 0, 0);             /* limp: the head sways and tips over the bad leg */
        gfxRotatef(viewRoll + 10 * limpDip + sh * 3 * sinf(tsec * 53), 0, 0, 1);
        gfxRotatef((pitch - viewKick) * 180 / 3.14159f + sh * 4 * sinf(tsec * 47 + 1), 1, 0, 0);
        gfxRotatef(-playerYaw * 180 / 3.14159f + sh * 3 * sinf(tsec * 41 + 2), 0, 1, 0);
    }
    gfxTranslatef(-playerX, -camY, -playerZ);

    fendTrack();                                         /* before every drawing of the dog (reflection too) */
    drawReflection(w, h);
    drawSky();
    drawWorld();
    drawPickups();
    drawMons();
    drawPlayerBody(0);
    drawWater();
    if (cfg.blending) drawGhosts();
    drawFx();

    /* 2D */
    if (state != ST_TITLE) drawViewModel();
    if (cfg.bloom && !vrNoCopy) postBloom(w, h, 2.0f);                /* before the HUD: text stays sharp */
    postHurt(w, h);
    drawBrightness();
}

/* HUD, menu and end screens, over whatever is on screen */
static void draw2D(void) {
    if (state != ST_TITLE) drawHUD();
    if (state == ST_PLAY && !paused) touchDraw();
    if (state == ST_TITLE || paused)
        drawMenu();
    else if (state == ST_DEAD)
        drawOverlay(7, "YOU DIED", touchActive() ? "TAP TO RETRY" : "R OR CLICK TO RETRY", levelName(level));
    else if (state == ST_WIN) {
        char t[64];
        int m = (int)playTime / 60, s = (int)playTime % 60;   /* the whole run, deaths included */
        snprintf(t, sizeof(t), "TIME %d:%02d", m, s);
        drawOverlay(6, "THE FOREST IS FREE", t, touchActive() ? "TAP TO RESTART" : "PRESS R TO RESTART");
    }
}

/* copy the w×h corner of the screen into a texture of that size */
static void grab(GLuint *tex, int *tw, int *th, int w, int h) {
    if (!*tex || *tw != w || *th != h) {
        if (!*tex) gfxGenTextures(1, tex);
        *tw = w; *th = h;
        gfxBindTexture(GL_TEXTURE_2D, *tex);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gfxTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    }
    gfxBindTexture(GL_TEXTURE_2D, *tex);
    gfxCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
}

static void texQuad(float x0, float y0, float x1, float y1, float z) {
    gfxBegin(GL_QUADS);
    gfxTexCoord2f(0, 0); gfxVertex3f(x0, y0, z);
    gfxTexCoord2f(1, 0); gfxVertex3f(x1, y0, z);
    gfxTexCoord2f(1, 1); gfxVertex3f(x1, y1, z);
    gfxTexCoord2f(0, 1); gfxVertex3f(x0, y1, z);
    gfxEnd();
}

static void flatState(void) {
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_FOG); gfxDisable(GL_LIGHTING);
    gfxDisable(GL_CULL_FACE); gfxDisable(GL_ALPHA_TEST); gfxDisable(GL_BLEND);
    gfxEnable(GL_TEXTURE_2D);
    gfxColor4f(1, 1, 1, 1);
}

/* Menus and the title: the panel hangs in the world and follows your gaze only when you turn well away from it
 * (a panel glued to the head is uncomfortable to read). Playing it stays on the view axis, because the crosshair
 * (center of the area above the status bar) is part of it. */
static float panelTurn;                    /* how far the panel is turned from the gaze, radians */
static float panelHitU, panelHitV;         /* where the controller's ray meets the panel (m, from its center); panelHit = it does */
static int panelHit;
#ifdef QUEST
static void panelFollow(float gaze, float dt, int hang) {
    static float at;                       /* where the panel hangs, in the same angle as the gaze */
    if (!hang) { at = gaze; panelTurn = 0; return; }
    float d = gaze - at;
    d -= 6.2831853f * floorf(d / 6.2831853f + 0.5f);       /* the short way round */
    if (fabsf(d) > 0.35f) at += (d - (d > 0 ? 0.35f : -0.35f)) * fminf(1, dt * 4);   /* 20 degrees of slack, then it catches up */
    panelTurn = gaze - at;
    panelTurn -= 6.2831853f * floorf(panelTurn / 6.2831853f + 0.5f);
}
#endif

/* the HUD as a panel 1.5 m in front of the eye */
static void drawPanel(GLuint tex) {
    float z = 1.5f, side = fminf(-eye->l, eye->r) * 0.9f;              /* never wider than the narrowest half of the view */
    float hw = z * fminf(0.45f * screenW / screenH, side), hh = hw * screenH / screenW, dy = -hh * HUDH / screenH;
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity();
    float n = 0.1f;
    gfxFrustum(n * eye->l, n * eye->r, n * eye->d, n * eye->u, n, 100);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxTranslatef(-eye->x, 0, 0);
    gfxRotatef(-panelTurn * 180 / 3.14159f, 0, 1, 0);
    gfxSaveState();
    flatState();
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);        /* drawn over transparent black: already multiplied by alpha */
    gfxBindTexture(GL_TEXTURE_2D, tex);
    texQuad(-hw, dy - hh, hw, dy + hh, -z);
    if (panelHit) {                                      /* the pointer: a small dot where the ray lands */
        gfxDisable(GL_TEXTURE_2D);
        gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gfxColor4f(0.75f, 1.0f, 0.85f, 0.9f);
        float r = 0.012f;
        gfxBegin(GL_QUADS);
        gfxVertex3f(panelHitU - r, panelHitV - r, -z); gfxVertex3f(panelHitU + r, panelHitV - r, -z);
        gfxVertex3f(panelHitU + r, panelHitV + r, -z); gfxVertex3f(panelHitU - r, panelHitV + r, -z);
        gfxEnd();
        gfxEnable(GL_TEXTURE_2D);
    }
    gfxRestoreState();
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

/* in the menus the right hand or controller points at the panel: the item under the ray is the selected one
 * (pinching or pulling the trigger then presses it, as xrInput does for the buttons) */
#ifdef QUEST
static void panelPointer(const Eye *e0) {
    static int last = -1;
    panelHit = 0;
    if (!e0->hand) { last = -1; return; }
    const float *m = e0->hand;
    float z = 1.5f, side = fminf(-e0->l, e0->r) * 0.9f;
    float hw = z * fminf(0.45f * screenW / screenH, side), hh = hw * screenH / screenW, dy = -hh * HUDH / screenH;
    float a = panelTurn, c = cosf(a), s = sinf(a);
    float ox = m[12] + e0->x, oy = m[13], oz = m[14], dx = -m[8], dyv = -m[9], dz = -m[10];    /* the panel is moved by -x of the eye, then turned */
    float px = ox * c + oz * s, pz = -ox * s + oz * c, qx = dx * c + dz * s, qz = -dx * s + dz * c;
    if (qz >= -1e-4f) { last = -1; return; }
    float t = (-z - pz) / qz;
    if (t <= 0) { last = -1; return; }
    float u = px + t * qx, v = oy + t * dyv;
    if (fabsf(u) > hw || v < dy - hh || v > dy + hh) { last = -1; return; }
    panelHit = 1; panelHitU = u; panelHitV = v;
    float sy = (dy + hh - v) / (2 * hh) * screenH;
    for (int i = 0; i < menuCount(); i++)
        if (sy > MENU_Y(i) - 20 && sy <= MENU_Y(i) + 20) { if (i != last) menuSelect(i); last = i; return; }
    last = -1;
}
#endif

#ifdef QUEST
/* comfort: the edge of the view darkens while you walk or turn (strongest on a snap turn), the usual remedy for
 * motion sickness; the strength is a setting (0 = off). */
static float vignette(float dt) {
    static float lx, lz, lyaw, v;
    float speed = hypotf(playerX - lx, playerZ - lz) / fmaxf(dt, 0.001f), dyaw = fabsf(playerYaw - lyaw) / fmaxf(dt, 0.001f);
    lx = playerX; lz = playerZ; lyaw = playerYaw;
    if (speed > 12) speed = 0;                              /* a jump of position (load, teleport), not a walk */
    float target = (fminf(1, speed / 4) * 0.45f + fminf(1, dyaw / 1.5f) * 0.45f) * cfg.vrComfort / 2.0f;   /* 2 = the usual strength */
    v += (target - v) * fminf(1, dt * 8);
    return v;
}
static void drawVignette(float v) {
    if (v < 0.02f) return;
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxSaveState();
    flatState();
    gfxDisable(GL_TEXTURE_2D);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const float ix = 0.22f, iy = 0.22f;                     /* the clear window in the middle */
    const float X[5] = {0, ix, 1 - ix, 1, 0}, Y[5] = {0, iy, 1 - iy, 1, 0};
    gfxBegin(GL_QUADS);
    for (int side = 0; side < 4; side++) {                  /* bottom, right, top, left: outer edge dark, inner edge clear */
        float ox0, oy0, ox1, oy1, nx0, ny0, nx1, ny1;
        switch (side) {
        case 0: ox0 = 0; oy0 = 0; ox1 = 1; oy1 = 0; nx0 = X[1]; ny0 = Y[1]; nx1 = X[2]; ny1 = Y[1]; break;
        case 1: ox0 = 1; oy0 = 0; ox1 = 1; oy1 = 1; nx0 = X[2]; ny0 = Y[1]; nx1 = X[2]; ny1 = Y[2]; break;
        case 2: ox0 = 1; oy0 = 1; ox1 = 0; oy1 = 1; nx0 = X[2]; ny0 = Y[2]; nx1 = X[1]; ny1 = Y[2]; break;
        default: ox0 = 0; oy0 = 1; ox1 = 0; oy1 = 0; nx0 = X[1]; ny0 = Y[2]; nx1 = X[1]; ny1 = Y[1]; break;
        }
        gfxColor4f(0, 0, 0, v); gfxVertex2f(ox0, oy0);
        gfxColor4f(0, 0, 0, v); gfxVertex2f(ox1, oy1);
        gfxColor4f(0, 0, 0, 0); gfxVertex2f(nx1, ny1);
        gfxColor4f(0, 0, 0, 0); gfxVertex2f(nx0, ny0);
    }
    gfxEnd();
    gfxRestoreState();
}

/* the crosshair where the right controller's shot would land (nearer than 40 m: the wall or monster it hits).
 * It is drawn in the eye's space at that distance, always the same size to the eye. */
static float reticle[3];
static int reticleAt(void) {
    float ay, ap;
    if (!xrAim(&ay, &ap)) return 0;
    int wall;
    rayHit(playerX, playerZ, -sinf(ay), -cosf(ay), tanf(ap), 40, &wall);
    float x = rayHX - playerX, y = rayHY - camY, z = rayHZ - playerZ;
    worldToEye(eye->view, eye->yaw, x, y, z, reticle);
    return reticle[2] < -0.3f;
}
static void drawReticle(void) {
    float d = -reticle[2], u = d * 0.006f;              /* about 0.35 degrees per bar */
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity();
    gfxFrustum(0.1f * eye->l, 0.1f * eye->r, 0.1f * eye->d, 0.1f * eye->u, 0.1f, 100);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxSaveState();
    flatState();
    gfxDisable(GL_TEXTURE_2D);
    gfxColor4f(0.75f, 0.9f, 0.8f, 1);
    float cx = reticle[0], cy = reticle[1], z = reticle[2];
    const float R[5][4] = {{-0.5f, -0.5f, 0.5f, 0.5f}, {-4, -0.5f, -1.5f, 0.5f}, {1.5f, -0.5f, 4, 0.5f}, {-0.5f, 1.5f, 0.5f, 4}, {-0.5f, -4, 0.5f, -1.5f}};
    gfxBegin(GL_QUADS);
    for (int i = 0; i < 5; i++) {
        gfxVertex3f(cx + R[i][0] * u, cy + R[i][1] * u, z); gfxVertex3f(cx + R[i][2] * u, cy + R[i][1] * u, z);
        gfxVertex3f(cx + R[i][2] * u, cy + R[i][3] * u, z); gfxVertex3f(cx + R[i][0] * u, cy + R[i][3] * u, z);
    }
    gfxEnd();
    gfxRestoreState();
}

/* one headset frame: the HUD once, then for each eye the scene, the panel and the copy to the compositor */
static void drawHeadset(const Eye e[2], float dt) {
    static GLuint hudTex, eyeTex;
    static int hw, hh, ew, eh;
    int w, h, ok = 1;
    xrSceneBegin(&w, &h);
    int ph = w * screenH / screenW;
    if (ph > h) ph = h;
    gfxClearColor(0, 0, 0, 0);
    gfxViewport(0, 0, w, ph);
    gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    float ay, ap;
    vrReticle = state == ST_PLAY && !paused && xrAim(&ay, &ap);       /* the controller aims: the crosshair leaves the panel */
    draw2D();
    grab(&hudTex, &hw, &hh, w, ph);
    gfxClearColor(0.05f, 0.08f, 0.10f, 1);
    float vig = state == ST_PLAY && !paused ? vignette(dt) : 0;
    int inMenus = !(state == ST_PLAY && !paused);
    panelFollow(playerYaw - e[0].yaw, dt, inMenus);
    if (inMenus) panelPointer(&e[0]); else panelHit = 0;
    int room = inMenus && cfg.vrPassthrough && xrPassthroughOn();     /* the room behind the menus: only the panel is drawn */
    xrPassthrough(room);
    if (xrMultiview()) {                             /* both eyes in one pass: the first eye's matrices, the second's shift in the shader */
        Eye ue = e[0];                               /* one view that holds both: its frustum and culling cover the two */
        ue.l = fminf(e[0].l, e[1].l); ue.r = fmaxf(e[0].r, e[1].r); ue.d = fminf(e[0].d, e[1].d); ue.u = fmaxf(e[0].u, e[1].u);
        float inv[16], d1[16], tn[2][4] = {{e[0].l, e[0].r, e[0].d, e[0].u}, {e[1].l, e[1].r, e[1].d, e[1].u}};
        rigidInverse(e[0].view, inv);
        mul4(e[1].view, inv, d1);
        if (xrMvBegin()) {
            xrEyeSize(&w, &h);
            eye = &ue;
            gfxMultiview(1, tn, d1);
            if (room) { gfxClearColor(0, 0, 0, 0); gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); } else renderView(w, h);
            gfxMultiview(0, tn, d1);
            for (int i = 0; i < 2; i++) {
                xrMvLayer(i);
                gfxViewport(0, 0, w, h);
                eye = &e[i];
                drawPanel(hudTex);
                if (vrReticle && reticleAt()) drawReticle();
                drawVignette(vig);
            }
            eye = NULL;
            xrMvEnd();
        } else ok = 0;
    } else for (int i = 0; i < 2; i++) {
        if (vrDirect) {                              /* foveation: the eye's image is the framebuffer, no copy */
            if (!xrEyeBegin(i)) { ok = 0; break; }
            xrEyeSize(&w, &h);
            eye = &e[i];
            if (room) { gfxClearColor(0, 0, 0, 0); gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); } else renderView(w, h);
            drawPanel(hudTex);
            if (vrReticle && reticleAt()) drawReticle();
            drawVignette(vig);
            eye = NULL;
            xrEyeEnd(i);
            continue;
        }
        xrSceneBegin(&w, &h);
        eye = &e[i];
        if (room) { gfxClearColor(0, 0, 0, 0); gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); } else renderView(w, h);
        drawPanel(hudTex);
        if (vrReticle) { eye = &e[i]; if (reticleAt()) drawReticle(); }
        drawVignette(vig);
        eye = NULL;
        grab(&eyeTex, &ew, &eh, w, h);
        if (!xrEyeBegin(i)) { ok = 0; break; }
        gfxViewport(0, 0, w, h);
        gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
        gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
        gfxSaveState();
        flatState();
        gfxBindTexture(GL_TEXTURE_2D, eyeTex);
        texQuad(0, 0, 1, 1, 0);
        gfxRestoreState();
        xrEyeEnd(i);
    }
    xrFrameFinish(ok);
}
#endif

/* side by side on the desktop; the headset will render each eye the same way into its own image */
static void drawStereo(void) {
    static GLuint hudTex, eyeTex[2];
    static int hw, hh, ew[2], eh[2];
    int w = rW / 2, h = rH, ph = w * screenH / screenW;
    if (ph > h) ph = h;

    gfxClearColor(0, 0, 0, 0);
    gfxViewport(0, 0, w, ph);
    gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    draw2D();
    grab(&hudTex, &hw, &hh, w, ph);
    gfxClearColor(0.05f, 0.08f, 0.10f, 1);

    float tv = tanf(cfg.fov * 5 * 3.14159f / 360), th = tv * w / h;
    for (int i = 0; i < 2; i++) {
        Eye e = {-th, th, -tv, tv, i ? 0.032f : -0.032f, NULL, 0, NULL, NULL};
        eye = &e;
        renderView(w, h);
        drawPanel(hudTex);
        grab(&eyeTex[i], &ew[i], &eh[i], w, h);
        eye = NULL;
    }

    gfxViewport(0, 0, winW, winH);
    gfxClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, 1, 0, 1, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxSaveState();
    flatState();
    for (int i = 0; i < 2; i++) {
        gfxBindTexture(GL_TEXTURE_2D, eyeTex[i]);
        texQuad(i * 0.5f, 0, i * 0.5f + 0.5f, 1, 0);
    }
    gfxRestoreState();
}


static void startGame(void) { level = 0; playTime = 0; resetLevel(); state = ST_PLAY; paused = 0; }
static void toTitle(void) {
    level = 0; playTime = 0; resetLevel(); state = ST_TITLE; paused = 0;
    menuReset(PG_TITLE);
}

static void menuChange(SDL_Window *win, int item, int dir) {
    if (item >= SET_N) return;
    settingsChange(item, dir);
    if (item == SET_DISPLAY || item == SET_RES) applyVideo(win);    /* also saves */
    else if (item == SET_WEATHER) { if (state != ST_TITLE) weatherReset(); }
    else {
        if (item == SET_VSYNC) gfxVsync(cfg.vsync);
        settingsSave(settingsPath);
        if (item == SET_BACKEND) { restart = 1; running = 0; }      /* the renderer is fixed when the window is created */
    }
    sfxClick();                                 /* lets you hear the new volume */
}

/* a slot of the save or load page; writing over a save takes a second press */
static void slotPick(int slot) {
    if (menuPage() == PG_LOAD) {
        if (loadGame(slot, &playTime)) { state = ST_PLAY; paused = 0; }
    } else if (saveUsed(slot) && saveArmed != slot) saveArmed = slot;
    else {
        saveArmed = -1;
        setMsg(saveGame(slot, playTime) ? "GAME SAVED" : "SAVE FAILED");
        paused = 0;
    }
}

static void menuEnter(SDL_Window *win) {
    int item = menuItem(menuSel());
    if (item < SET_N) { menuChange(win, item, 1); return; }
    sfxClick();
    int act = menuActivate();
    if (act >= ACT_SLOT && act <= ACT_SLOT_LAST) { slotPick(act - ACT_SLOT); return; }
    switch (act) {
    case ACT_PLAY:    startGame(); break;
    case ACT_RESUME:  paused = 0; break;
    case ACT_RESTART: resetLevel(); state = ST_PLAY; paused = 0; break;
    case ACT_TITLE:   toTitle(); break;
    case ACT_EXIT:    running = 0; break;
    }
}

static void menuAct(SDL_Window *win, int ia) {
    if (ia == IA_UP) { menuMove(-1); sfxClick(); }
    else if (ia == IA_DOWN) { menuMove(1); sfxClick(); }
    else if (ia == IA_LEFT) menuChange(win, menuItem(menuSel()), -1);
    else if (ia == IA_RIGHT) menuChange(win, menuItem(menuSel()), 1);
    else if (ia == IA_OK) menuEnter(win);
    else if (ia == IA_BACK && !menuBack()) {
        if (paused) paused = 0;
        else menuQuit();                    /* ESC on the title asks to quit */
    }
}

static void menuEvent(SDL_Window *win, const SDL_Event *ev) {
    if (ev->type == SDL_EVENT_MOUSE_MOTION || (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev->button.button == SDL_BUTTON_LEFT)) {
        int w, h, motion = ev->type == SDL_EVENT_MOUSE_MOTION;
        SDL_GetWindowSize(win, &w, &h);
        float x = (motion ? ev->motion.x : ev->button.x) * (float)screenW / w - screenW / 2;
        float y = (motion ? ev->motion.y : ev->button.y) * (float)screenH / h;
        for (int i = 0; i < menuCount(); i++)
            if (y > MENU_Y(i) - 20 && y <= MENU_Y(i) + 20) {
                menuSelect(i);
                if (motion) break;
                if (menuItem(i) >= SET_N) menuEnter(win);
                else menuChange(win, menuItem(i), x > 50 && x < 130 ? -1 : 1);    /* on "<" */
                break;
            }
    }
}

/* sleeps out the rest of the frame; the last millisecond is spun, SDL_Delay is too coarse */
static void limitFps(void) {
    static Uint64 next;
    int limit = FPS_LIMITS[cfg.fpsLimit];
    if (!limit) return;
    Uint64 freq = SDL_GetPerformanceFrequency(), step = freq / limit, t = SDL_GetPerformanceCounter();
    next += step;
    if (next < t || next > t + step) next = t;          /* first frame, or running late: no catching up */
    while ((t = SDL_GetPerformanceCounter()) < next) {
        Uint64 ms = (next - t) * 1000 / freq;
        if (ms > 1) SDL_Delay((Uint32)ms - 1);
    }
}

float viewTan = 0.7673f;                     /* tan(37.5°), see forest.h */

/* retry after dying, or a new run after the end */
static void restartRun(void) {
    if (state == ST_WIN) { level = 0; playTime = 0; }
    resetLevel(); state = ST_PLAY;
}

int main(int argc, char **argv) {
    srand(12345);
    /* the full path of this program, taken before the chdir below: the renderer-change relaunch needs it */
    char self0[4096];
    snprintf(self0, sizeof self0, "%s", argv[0]);
#ifdef _WIN32
    if (!_fullpath(self0, argv[0], sizeof self0)) snprintf(self0, sizeof self0, "%s", argv[0]);
#elif !defined(MOBILE)
    { char r[4096]; ssize_t n = readlink("/proc/self/exe", r, sizeof r - 1);       /* Linux: right even when started through the PATH */
      if (n > 0) { r[n] = 0; snprintf(self0, sizeof self0, "%s", r); }
      else if (strchr(argv[0], '/') && realpath(argv[0], r)) snprintf(self0, sizeof self0, "%s", r);
#ifdef __APPLE__
      else { uint32_t sz = sizeof r; char t[4096]; if (!_NSGetExecutablePath(t, &sz) && realpath(t, r)) snprintf(self0, sizeof self0, "%s", r); }   /* started through the PATH */
#endif
    }
#endif
    /* assets and settings.cfg are relative: start from the binary's folder, from Finder too */
#if defined(SDL_PLATFORM_ANDROID)
    if (!androidAssets()) return 1;
#elif defined(SDL_PLATFORM_IOS)
    if (!iosAssets()) return 1;
#else
    const char *base = SDL_GetBasePath();
    if (base && chdir(base)) perror(base);
#endif
    if (!singleAcquire()) return 0;
    userDataInit();
    settingsLoad("video.cfg");                       /* the old name: keeps the choices of those who have it */
    settingsLoad(settingsPath);
    int arg = 1;
    while (arg < argc) {
        const char *opt = argv[arg++];
        int rw, rh;
        if (!strcmp(opt, "--fullscreen")) cfg.fullscreen = 1;
        else if (!strcmp(opt, "--window")) cfg.fullscreen = 0;
        else if (!strcmp(opt, "--weather") && arg < argc) {   /* fixed phase, for trying it out */
            weatherForce = weatherKind(argv[arg++]);
            if (weatherForce < 0) fprintf(stderr, "unknown weather: use clear, fog, rain, storm or snow\n");
        }
        else if (!strcmp(opt, "--res") && arg < argc && sscanf(argv[arg++], "%dx%d", &rw, &rh) == 2) {
            int ok = 0;                            /* window: size; fullscreen: internal height */
            for (int k = 0; k < NWIN; k++) if (WINRES[k][0] == rw && WINRES[k][1] == rh) { cfg.winRes = k; ok = 1; }
            for (int k = 1; k < NFS; k++) if (FSH[k] == rh) { cfg.fsRes = k; ok = 1; }
            if (!ok) fprintf(stderr, "resolution %dx%d not in the list\n", rw, rh);
        }
    }
#ifdef MOBILE
    cfg.fullscreen = 1;                                 /* a phone has no windows */
#endif
    if (argc > 1) settingsSave(settingsPath);                   /* command-line options remain */
    if (!loadMonStats()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DARK FOREST",
                                 "Missing or invalid monster stats in assets/models/monsters/*.stats (details in the terminal)", NULL);
        return 1;
    }
    if (!loadLevels()) {
        fprintf(stderr, "no valid map in assets/maps/ (01.map, 02.map, ...)\n");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DARK FOREST",
                                 "No valid map in assets/maps/ (01.map, 02.map, ...)", NULL);
        return 1;
    }
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
#ifdef QUEST
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");       /* OpenXR events must keep flowing */
#endif
#ifdef MOBILE
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD);
    inputInit();
    const char *backend = getenv("FOREST_BACKEND");              /* opengl or gpu (Metal / Vulkan through SDL GPU); default: gpu on macOS and iOS, opengl elsewhere */
    if (cfg.backend == 2 && !gfxGpuOk()) cfg.backend = 0;           /* a saved choice this machine cannot run */
    if (!backend) backend = cfg.backend == 1 ? "opengl" : cfg.backend == 2 ? "gpu" : NULL;     /* chosen in the menu */
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_MACOS)
    if (!backend) backend = "gpu";                                /* iOS: OpenGL ES is deprecated. macOS: OpenGL runs on top of Metal, slower and with hitches */
#endif
    if (backend && !strcmp(backend, "gpu") && !gfxGpuOk()) backend = "opengl";   /* also the macOS / iOS default */
    if (backend && !gfxSelect(backend)) fprintf(stderr, "unknown FOREST_BACKEND %s: use opengl or gpu\n", backend);
    SDL_Window *win = NULL;
    /* antialiasing is fixed when the window is created; if the driver refuses it, go without */
#ifdef QUEST
    const int winSamples = 0;                      /* the window is never shown: the headset's own framebuffer is the one with MSAA */
#else
    const int winSamples = cfg.msaa ? 1 << cfg.msaa : 0;
#endif
    for (int samples = winSamples; !win; samples = 0) {
        gfxPreWindow(samples);
        win = SDL_CreateWindow("DARK FOREST", WINRES[cfg.winRes][0], WINRES[cfg.winRes][1],
                               gfxWindowFlags() | SDL_WINDOW_RESIZABLE |
                               SDL_WINDOW_HIGH_PIXEL_DENSITY);   /* without it macOS caps at half resolution */
        if (!samples) break;
    }
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
#ifdef QUEST
    gfxMvWanted = cfg.vrMultiview;                                 /* every program also gets its two-view twin */
#endif
    if (!gfxAttach(win)) {                                         /* context or device, shaders */
        if (cfg.backend) { cfg.backend = 0; settingsSave(settingsPath); fprintf(stderr, "renderer reset to the default: start again\n"); }
        return 1;
    }
    gfxVsync(cfg.vsync);
#ifdef QUEST
    worldInitShaders();                                            /* before the headset: whether every program has its twin decides multiview */
    if (!xrStart()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DARK FOREST", "OpenXR headset not available", NULL);
        return 1;
    }
#endif
    const SDL_DisplayMode *dmp = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(win));
    if (dmp) {
        SDL_DisplayMode dm = *dmp;
        int pw, ph, ww, wh;
        SDL_GetWindowSizeInPixels(win, &pw, &ph);
        SDL_GetWindowSize(win, &ww, &wh);
        float scale = ww > 0 ? (float)pw / ww : 1;               /* pixels per point */
        settingsScreen(dm.w, dm.h, (int)(dm.w * scale + 0.5f), (int)(dm.h * scale + 0.5f));
    }
    startHandBuild();
    texPreloadAll();
#ifndef QUEST
    worldInitShaders();
#endif
    gfxWarmup();
    if (cfg.fullscreen) applyVideo(win); else syncSize(win);

#ifdef QUEST
    stereo = 1;
#else
    stereo = getenv("FOREST_STEREO") != NULL;
#endif
    level = 0;
    resetLevel();

    /* test hook: FOREST_AUTOPLAY[="x,z,yaw"] starts straight in game
     * (and optionally teleports) — used for screenshots */
    {
        const char *auto_ = getenv("FOREST_AUTOPLAY");
        if (auto_ && *auto_) {
            /* format: "L<level>[,x,z,yaw]" or "x,z,yaw" */
            float ax = 0, az = 0, ay = 0;
            int lv = 0, n = sscanf(auto_, "L%d,%f,%f,%f", &lv, &ax, &az, &ay);
            if (n >= 1 && nlevels) level = (lv % nlevels + nlevels) % nlevels;
            resetLevel(); state = ST_PLAY;
            if (n == 4 || (n < 1 && sscanf(auto_, "%f,%f,%f", &ax, &az, &ay) == 3)) {
                if (isfinite(ax) && isfinite(az) && isfinite(ay) && ax > 0 && az > 0 && ax < MAPW * T && az < MAPH * T) { playerX = ax; playerZ = az; playerYaw = ay; }
            }
        }
    }

    modelWarm();
    texWarm();
    gfxWarmMeshes();                  /* hero, weapons and monsters exist now */

    /* audio */
    audioLoad();
    /* if the hardware differs SDL converts: audioCB stays 44.1k stereo s16 */
    SDL_AudioSpec want = {SDL_AUDIO_S16, 2, 44100};
    audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, audioFeed, NULL);
    if (audioStream) SDL_ResumeAudioStreamDevice(audioStream);
    else fprintf(stderr, "audio: %s\n", SDL_GetError());

    gfxEnable(GL_DEPTH_TEST);
    gfxEnable(GL_TEXTURE_2D);
    gfxEnable(GL_FOG);
    /* fog: color and distance per level, set by drawSky */
    gfxClearColor(0.05f, 0.08f, 0.10f, 1);

    menuReset(PG_TITLE);
    int absMouse = mouseAbsolute();
    int captured = -1;                          /* mouse captured while playing, free in the menus */

    Uint64 lastPc = SDL_GetPerformanceCounter();
#if defined(MOBILE) && !defined(QUEST)
    int background = 0;                      /* the app is not on screen: no drawing, no game time */
#endif
    int quitFromPlay = 0;                    /* the quit question interrupted the game, not a menu */
    while (running) {
        SDL_Event ev;
#ifdef QUEST
        if (!xrPoll()) running = 0;
        if (!xrRunning() && state == ST_PLAY && !paused) { paused = 1; menuReset(PG_PAUSE); }   /* headset taken off */
        xrInput(state == ST_TITLE || paused);
#endif
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {               /* window closed or Cmd+Q: asks; again, goes back */
                if ((state == ST_TITLE || paused) && menuPage() == PG_CONFIRM) menuBack();
                else {
                    if (state != ST_TITLE && !paused) { paused = 1; menuReset(PG_PAUSE); quitFromPlay = 1; }
                    menuQuit();
                }
            }
#if defined(MOBILE) && !defined(QUEST)             /* on the desktop these events only mean "lost the focus" */
            if (ev.type == SDL_EVENT_WILL_ENTER_BACKGROUND && state == ST_PLAY && !paused) { paused = 1; menuReset(PG_PAUSE); }
            if (ev.type == SDL_EVENT_DID_ENTER_BACKGROUND) background = 1;     /* iOS kills an app that still draws */
            if (ev.type == SDL_EVENT_DID_ENTER_FOREGROUND) background = 0;
#endif
            if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
                syncSize(win);                       /* also when resizing with the mouse */
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.repeat) continue;   /* key held down: no rapid-fire pause/video nor autofire */
            int inMenu = state == ST_TITLE || paused;
            int ia = inputAction(&ev, inMenu);
            if (ia == IA_FULLSCREEN) {
                cfg.fullscreen = !cfg.fullscreen;
                applyVideo(win); videoMsg();
                continue;                            /* ALT+ENTER must not start the game */
            }
            if (ia == IA_RESOLUTION) {               /* next resolution of the current mode */
                settingsChange(SET_RES, 1);
                applyVideo(win); videoMsg();
            }
            if (inMenu) { menuAct(win, ia); menuEvent(win, &ev); continue; }
            switch (ia) {
            case IA_PAUSE:
                if (state == ST_PLAY) { paused = 1; menuReset(PG_PAUSE); }
                else toTitle();
                break;
            case IA_RELOAD: if (state == ST_PLAY) reloadWeapon(); else if (state == ST_DEAD || state == ST_WIN) restartRun(); break;
            case IA_CONFIRM: if (state == ST_DEAD || state == ST_WIN) restartRun(); break;
            case IA_GUIDE: if (state == ST_PLAY) showGuide = !showGuide; break;
            case IA_WEAPON0: case IA_WEAPON1: case IA_WEAPON2: requestWeapon(ia - IA_WEAPON0); break;
            case IA_FIRE: if (state == ST_PLAY) fireWeapon(); else if (state == ST_DEAD || state == ST_WIN) restartRun(); break;
            case IA_NEXT: case IA_PREV:
                if (state == ST_PLAY) {
                    int w = curWeapon, d = ia == IA_NEXT ? 1 : 2;      /* 2 = back, round 3 */
                    do w = (w + d) % 3; while (!owned[w]);
                    requestWeapon(w);
                }
                break;
            default: break;
            }
            if (ev.type == SDL_EVENT_MOUSE_MOTION && ev.motion.which != SDL_TOUCH_MOUSEID && state == ST_PLAY && !heldDog()) {   /* with the dog on top you are pinned: the view stays on the dog */
                float k = 0.00025f * cfg.sensitivity;
                if (absMouse) mouseAdd(ev.motion.xrel, ev.motion.yrel);      /* applied smoothed, below */
                else {
                    playerYaw -= ev.motion.xrel * k;
                    pitch += ev.motion.yrel * (cfg.invertY ? -k : k);
                    if (pitch > 1.5f) pitch = 1.5f;
                    if (pitch < -1.5f) pitch = -1.5f;
                }
            }
        }

#if defined(MOBILE) && !defined(QUEST)
        if (background) { SDL_Delay(50); lastPc = SDL_GetPerformanceCounter(); continue; }
#endif
        if (quitFromPlay && menuPage() != PG_CONFIRM) paused = quitFromPlay = 0;   /* cancelled: straight back to the game */

        int inMenu = state == ST_TITLE || paused;
        if (captured == inMenu || captured < 0) {
            captured = !inMenu;
#ifndef MOBILE
            SDL_SetWindowRelativeMouseMode(win, captured && !absMouse);
            if (captured && !absMouse) SDL_HideCursor(); else SDL_ShowCursor();   /* in a VM the cursor is the stick: keep it visible */
#endif
        }
        if (inMenu) touchReset();

        Uint32 now = SDL_GetTicks();
        Uint64 pc = SDL_GetPerformanceCounter();          /* sub-ms: at 120 Hz ms ticks make dt jump 8/9 ms and the motion judder */
        float dt = (float)((double)(pc - lastPc) / SDL_GetPerformanceFrequency());
        lastPc = pc;
        if (state == ST_PLAY && !paused) playTime += dt;     /* real time: before the limit below */
        if (dt > 0.1f) dt = 0.1f;

#ifdef QUEST
        if (!xrRunning()) { SDL_Delay(20); continue; }
        Eye headEyes[2];
        int headDraw = xrFrameStart(headEyes);       /* before the game moves: it walks and aims where you look */
#endif
        PlayerInput in;
        inputMove(&in);
        if (state == ST_PLAY && !paused) {
            float dyaw, dpitch;
            inputLook(dt, &dyaw, &dpitch);                     /* right stick */
            if (absMouse) {
                float my, mp;
                float k = 0.00025f * cfg.sensitivity, sx, sy;
                mouseLook(win, dt, k, &my, &mp);
                mouseTake(dt, &sx, &sy);
                dyaw += my - sx * k; dpitch += (cfg.invertY ? -mp : mp) + sy * (cfg.invertY ? -k : k);
            }
            if (!heldDog()) { playerYaw += dyaw; pitch = fmaxf(-1.5f, fminf(1.5f, pitch + dpitch)); }
            levelTime += dt;
            updatePlayer(dt, &in);
            updateDoors(dt);
            updateMons(dt);
            updateMotion(dt);
            updateProjs(dt);
            updatePickups(dt);
            if (stereo) viewKick = 0;      /* the view does not kick, so the aim must not either */
        } else if (state == ST_TITLE) {
#ifndef QUEST
            playerYaw += dt * 0.12f;      /* panoramic camera on the title (a turning world is sickening in a headset) */
#endif
            camY = groundH(playerX, playerZ) + 1.8f;
        }
        if (!paused) updateFx(dt);

#ifdef QUEST
        gfxFrameBegin();
        if (headDraw) drawHeadset(headEyes, dt);
        else xrFrameFinish(0);
        continue;                                    /* the compositor shows and paces the frame */
#endif
        gfxViewport(0, 0, rW, rH);
        gfxFrameBegin();
        if (stereo) drawStereo();
        else {
            renderView(rW, rH);
            draw2D();
        }

        /* frames counted over half a second */
        static int frames, fps;
        static Uint32 fpsFrom;
        frames++;
        if (now - fpsFrom >= 500) { fps = (int)(frames * 1000u / (now - fpsFrom)); frames = 0; fpsFrom = now; }
        if (cfg.showFps) drawFps(fps);

        if (!stereo) upscale();
        /* test hook: FOREST_SHOT=file.ppm saves the frame after 6 s and exits */
        static float shotT;
        const char *shot = getenv("FOREST_SHOT");
        if (shot && (shotT += dt) > 6) {
            int w = winW, h = winH;
            unsigned char *px = malloc((size_t)w * h * 3);
            FILE *f = px ? fopen(shot, "wb") : NULL;
            if (f) {
                gfxPixelStorei(GL_PACK_ALIGNMENT, 1);
                gfxReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
                fprintf(f, "P6 %d %d 255\n", w, h);
                for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 3, w, f);
                fclose(f);
            }
            free(px);
            break;
        }
        gfxPresent();
        limitFps();
    }

    if (audioStream) SDL_DestroyAudioStream(audioStream);
    SDL_Quit();
    if (restart) {
        singleRelease();
        char *self[] = {self0, NULL};
#ifdef _WIN32
        _execv(self0, (const char *const *)self);
#else
        execv(self0, self);
#endif
        fprintf(stderr, "restart failed: start the game again\n");
    }
    return 0;
}