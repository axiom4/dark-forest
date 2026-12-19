/* TOUCH — the on-screen controls of phones and tablets. In the game two pads, one per thumb, do everything that
 * happens during play:
 *   left half:  a floating stick walks (pushed past its ring, it runs); a quick tap jumps
 *   right half: a floating stick looks (it turns while held, like a pad's right stick); a quick tap fires
 * A row of buttons along the top does the rest: reload, next weapon, the guide (H) and pause. They act when the
 * finger lifts on them, so a thumb that slides over one does not press it.
 * In the menus and on the death screen SDL's touch-to-mouse events already do the work (main.c menuEvent).
 * Everything is placed in the 600-high virtual screen of the HUD. */
#include "forest.h"

#define NB 4
enum { B_PAUSE, B_GUIDE, B_WEAPON, B_RELOAD };   /* from the right edge */
#define SLACK 8.0f                       /* a thumb is bigger than the drawing */
#define TAPMOVE 30.0f                    /* a touch that moved farther than this was a drag, not a tap */
#define TAPMS 250                        /* ... and one held longer than this was not a tap either */
#define JUMPMS 150                       /* how long a jump tap holds the jump key */
#define RING 90.0f                       /* stick radius, virtual pixels */
#define LOOKRING 70.0f                   /* the look stick is a little smaller: full speed after a short thumb travel */
#define LOOKGAIN 1.6f                    /* faster than a pad's stick: a thumb on glass cannot push as far */
#define DEAD 0.12f                       /* both sticks: the thumb resting does nothing */

typedef struct { SDL_FingerID id; int on; float x0, y0, x, y; Uint32 t0; } Finger;
static Finger mv, lk, tap;               /* tap: a finger that went down on a button and acts when it lifts inside it */
static int tapB;
static Uint32 jumpUntil;
static int active;                       /* touch is how the player plays now: the controls are drawn */
float safeL, safeR, safeB;               /* notch, rounded corners, home bar: virtual pixels */

static Finger newFinger(SDL_FingerID id, float x, float y) { return (Finger){id, 1, x, y, x, y, SDL_GetTicks()}; }

static void button(int b, float *cx, float *cy, float *r) {
    *cx = screenW - safeR - 50 - 100 * b;
    *cy = 52;
    *r = 44;
}

static int hit(float x, float y) {
    for (int b = 0; b < NB; b++) {
        float cx, cy, r;
        button(b, &cx, &cy, &r);
        if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= (r + SLACK) * (r + SLACK)) return b;
    }
    return -1;
}

static int near(const Finger *f, float x, float y) {          /* lifted close to where it went down */
    float dx = x - f->x0, dy = y - f->y0;
    return dx * dx + dy * dy < TAPMOVE * TAPMOVE;
}
static int isTap(const Finger *f, float x, float y) { return near(f, x, y) && SDL_GetTicks() - f->t0 < TAPMS; }

void touchInit(void) {
    active = getenv("FOREST_TOUCH") != NULL;
#ifdef MOBILE
    active = 1;
#endif
}

/* after the window size changes: keep the controls out of the notch */
void touchSafeArea(SDL_Window *win) {
    SDL_Rect r;
    int w, h;
    safeL = safeR = safeB = 0;
    SDL_GetWindowSize(win, &w, &h);
    if (w > 0 && h > 0 && SDL_GetWindowSafeArea(win, &r) && r.w > 0 && r.h > 0) {
        safeL = (float)r.x * screenW / w;
        safeR = (float)(w - r.x - r.w) * screenW / w;
        safeB = (float)(h - r.y - r.h) * screenH / h;
    }
}

int touchActive(void) { return active; }
void touchOff(void) { if (!getenv("FOREST_TOUCH")) active = 0; }       /* a key, mouse or pad took over */

/* one event → what the player wants; touch devices only (a trackpad also sends fingers) */
int touchEvent(const SDL_Event *ev, int inMenu) {
    if (ev->type != SDL_EVENT_FINGER_DOWN && ev->type != SDL_EVENT_FINGER_MOTION && ev->type != SDL_EVENT_FINGER_UP &&
        ev->type != SDL_EVENT_FINGER_CANCELED) return IA_NONE;
    if (SDL_GetTouchDeviceType(ev->tfinger.touchID) != SDL_TOUCH_DEVICE_DIRECT) return IA_NONE;
    active = 1;
    SDL_FingerID id = ev->tfinger.fingerID;
    float x = ev->tfinger.x * screenW, y = ev->tfinger.y * screenH;
    if (ev->type == SDL_EVENT_FINGER_DOWN) {
        if (inMenu || state == ST_DEAD || state == ST_WIN) return IA_NONE;   /* the mouse events of the tap */
        int b = hit(x, y);
        if (b >= 0) { tap = newFinger(id, x, y); tapB = b; }
        else if (x < screenW * 0.5f) { if (!mv.on) mv = newFinger(id, x, y); }
        else if (!lk.on) lk = newFinger(id, x, y);
    } else if (ev->type == SDL_EVENT_FINGER_MOTION) {
        if (tap.on && tap.id == id) { tap.x = x; tap.y = y; }
        if (mv.on && mv.id == id) { mv.x = x; mv.y = y; }
        if (lk.on && lk.id == id) { lk.x = x; lk.y = y; }
    } else {
        int up = ev->type == SDL_EVENT_FINGER_UP;                          /* a cancelled touch does nothing */
        int ia = IA_NONE;
        if (mv.on && mv.id == id) { mv.on = 0; if (up && isTap(&mv, x, y)) jumpUntil = SDL_GetTicks() + JUMPMS; }
        if (lk.on && lk.id == id) { lk.on = 0; if (up && isTap(&lk, x, y)) ia = IA_FIRE; }
        if (tap.on && tap.id == id) {
            tap.on = 0;
            if (up && hit(x, y) == tapB && near(&tap, x, y))                   /* a button: how long you held it does not matter */
                ia = tapB == B_RELOAD ? IA_RELOAD : tapB == B_WEAPON ? IA_NEXT : tapB == B_GUIDE ? IA_GUIDE : IA_PAUSE;
        }
        return ia;
    }
    return IA_NONE;
}

/* the stick adds to the keyboard and the pad */
void touchMove(PlayerInput *in) {
    if (SDL_GetTicks() < jumpUntil) in->jump = 1;
    if (!mv.on) return;
    float dx = (mv.x - mv.x0) / RING, dy = (mv.y - mv.y0) / RING, len = sqrtf(dx * dx + dy * dy);
    if (len < DEAD) return;
    if (len > 1) { dx /= len; dy /= len; }
    in->strafe += dx;
    in->fwd -= dy;
    if (len > 1.5f) in->sprint = 1;
}

/* k: radians per second at full push, already times the frame time (the same as the pad's right stick) */
void touchLook(float k, float *dyaw, float *dpitch) {
    if (!lk.on) return;
    float dx = (lk.x - lk.x0) / LOOKRING, dy = (lk.y - lk.y0) / LOOKRING, len = sqrtf(dx * dx + dy * dy);
    if (len < DEAD) return;
    if (len > 1) { dx /= len; dy /= len; len = 1; }
    k *= LOOKGAIN;
    float a = (len - DEAD) / (1 - DEAD);                 /* dead zone cut out, full push still 1 */
    a = 0.4f * a + 0.6f * a * a;                          /* gentle near the centre to aim, fast at the edge to turn */
    float m = a / len;
    *dyaw -= dx * m * k;
    *dpitch += dy * m * (cfg.invertY ? -k : k);
}

void touchReset(void) { mv.on = lk.on = tap.on = 0; jumpUntil = 0; }   /* menu opened, app in the background */

static void disc(float cx, float cy, float r, float a) {
    gfxBegin(GL_TRIANGLES);
    for (int i = 0; i < 24; i++) {
        float a0 = i * 6.2831853f / 24, a1 = (i + 1) * 6.2831853f / 24;
        gfxColor4f(0.05f, 0.08f, 0.07f, a);
        gfxVertex2f(cx, cy);
        gfxColor4f(0.42f, 0.40f, 0.34f, a + 0.15f);
        gfxVertex2f(cx + cosf(a0) * r, cy + sinf(a0) * r);
        gfxVertex2f(cx + cosf(a1) * r, cy + sinf(a1) * r);
    }
    gfxEnd();
}

static void ring(float cx, float cy, float r, float a) {
    gfxBegin(GL_QUADS);
    gfxColor4f(0.75f, 0.72f, 0.64f, a);
    for (int i = 0; i < 24; i++) {
        float a0 = i * 6.2831853f / 24, a1 = (i + 1) * 6.2831853f / 24;
        gfxVertex2f(cx + cosf(a0) * r, cy + sinf(a0) * r);
        gfxVertex2f(cx + cosf(a1) * r, cy + sinf(a1) * r);
        gfxVertex2f(cx + cosf(a1) * (r - 3), cy + sinf(a1) * (r - 3));
        gfxVertex2f(cx + cosf(a0) * (r - 3), cy + sinf(a0) * (r - 3));
    }
    gfxEnd();
}

/* in the HUD's orthographic state, after the HUD */
void touchDraw(void) {
    if (!active) return;
    static const char *const LABEL[NB] = {"II", "H", "NEXT", "RELOAD"};
    gfxMatrixMode(GL_PROJECTION); gfxLoadIdentity(); gfxOrtho(0, screenW, screenH, 0, -1, 1);
    gfxMatrixMode(GL_MODELVIEW); gfxLoadIdentity();
    gfxDisable(GL_DEPTH_TEST); gfxDisable(GL_TEXTURE_2D); gfxDisable(GL_FOG);
    gfxEnable(GL_BLEND);
    gfxBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (int b = 0; b < NB; b++) {
        float cx, cy, r;
        button(b, &cx, &cy, &r);
        disc(cx, cy, r, tap.on && tapB == b ? 0.75f : 0.40f);
        ring(cx, cy, r, 0.55f);
    }
    for (int i = 0; i < 2; i++) {        /* a pad shows only under its thumb: the ring where it landed and the knob where it is */
        const Finger *f = i ? &lk : &mv;
        float R = i ? LOOKRING : RING;
        if (!f->on) continue;
        float dx = f->x - f->x0, dy = f->y - f->y0, len = sqrtf(dx * dx + dy * dy);
        if (len > R) { dx *= R / len; dy *= R / len; }
        disc(f->x0, f->y0, R, 0.20f);
        ring(f->x0, f->y0, R, 0.45f);
        disc(f->x0 + dx, f->y0 + dy, 34, 0.65f);
    }
    gfxDisable(GL_BLEND);
    gfxColor3f(0.85f, 0.82f, 0.74f);
    for (int b = 0; b < NB; b++) {
        float cx, cy, r;
        button(b, &cx, &cy, &r);
        textC(cx, cy - 7, 2, LABEL[b]);
    }
    gfxEnable(GL_DEPTH_TEST); gfxEnable(GL_FOG);
}
