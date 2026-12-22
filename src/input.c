/* INPUT — the one place that knows the devices. The game asks for what the player wants (walk, look,
 * fire, pause...) and not for keys:
 *   keyboard + mouse   always (WASD / arrows, mouse look, wheel, 1-3, R, H, ESC)
 *   gamepad            any SDL game controller, hot-plugged: sticks, triggers, d-pad, rumble
 * Each system keeps its own habits: full screen is F11 or Alt+Enter, and Ctrl+Cmd+F on the Mac. */
#include "forest.h"

#define DEAD 0.22f                       /* the middle of a stick that does not rest at 0 */
#define LOOKSPEED 2.6f                   /* rad/s at full stick, with mouse sensitivity 10 */

static SDL_Gamepad *pad;
static int trigWas;                      /* right trigger already counted as a press */

/* stick axis -1..1 without the dead zone, 0 inside it (the rest of the range is stretched) */
float inputStick(int v) {
    float x = v / 32767.0f;
    if (x < -1) x = -1;
    float a = fabsf(x);
    if (a < DEAD) return 0;
    a = (a - DEAD) / (1 - DEAD);
    return x < 0 ? -a : a;
}

static void padOpen(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && !pad && i < n; i++) pad = SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
}

void inputInit(void) { padOpen(); touchInit(); }
int inputPadConnected(void) { return pad != NULL; }

void inputRumble(float strength, int ms) {
#ifdef QUEST
    xrRumble(strength, ms);
#endif
    if (!pad || strength <= 0) return;
    if (strength > 1) strength = 1;
    SDL_RumbleGamepad(pad, (Uint16)(strength * 0xFFFF), (Uint16)(strength * 0.6f * 0xFFFF), (Uint32)ms);
}

static float axis(SDL_GamepadAxis a) { return pad ? inputStick(SDL_GetGamepadAxis(pad, a)) : 0; }
static int button(SDL_GamepadButton b) { return pad && SDL_GetGamepadButton(pad, b); }

void inputMove(PlayerInput *in) {
    const bool *kb = SDL_GetKeyboardState(NULL);
    in->fwd = (kb[SDL_SCANCODE_W] || kb[SDL_SCANCODE_UP]) - (kb[SDL_SCANCODE_S] || kb[SDL_SCANCODE_DOWN]);
    in->strafe = (kb[SDL_SCANCODE_D] || kb[SDL_SCANCODE_RIGHT]) - (kb[SDL_SCANCODE_A] || kb[SDL_SCANCODE_LEFT]);
    in->sprint = kb[SDL_SCANCODE_LSHIFT] || kb[SDL_SCANCODE_RSHIFT];
    in->jump = kb[SDL_SCANCODE_SPACE];
    if (pad) {
        in->fwd -= axis(SDL_GAMEPAD_AXIS_LEFTY);
        in->strafe += axis(SDL_GAMEPAD_AXIS_LEFTX);
        in->sprint |= button(SDL_GAMEPAD_BUTTON_LEFT_STICK);
        in->jump |= button(SDL_GAMEPAD_BUTTON_SOUTH);
    }
    touchMove(in);
#ifdef QUEST
    xrMove(in);
#endif
    in->fwd = fmaxf(-1, fminf(1, in->fwd));
    in->strafe = fmaxf(-1, fminf(1, in->strafe));
}

/* right stick: how far to turn this frame (radians); the mouse comes as events */
void inputLook(float dt, float *dyaw, float *dpitch) {
    float k = LOOKSPEED * cfg.sensitivity / 10.0f * dt;
    *dyaw = -axis(SDL_GAMEPAD_AXIS_RIGHTX) * k;
    *dpitch = axis(SDL_GAMEPAD_AXIS_RIGHTY) * (cfg.invertY ? -k : k);
    touchLook(k, dyaw, dpitch);
}

/* an event → what the player wants. Pad plugging comes through here too. */
int inputAction(const SDL_Event *ev, int inMenu) {
    if ((ev->type == SDL_EVENT_KEY_DOWN && ev->key.scancode != SDL_SCANCODE_AC_BACK) ||
        ev->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
        (ev->type == SDL_EVENT_MOUSE_MOTION && ev->motion.which != SDL_TOUCH_MOUSEID)) touchOff();
    switch (ev->type) {
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED:
        return touchEvent(ev, inMenu);
#ifdef QUEST
    case SDL_EVENT_USER: return ev->user.code;       /* a headset controller (xr.c) */
#endif
    case SDL_EVENT_GAMEPAD_ADDED: padOpen(); return IA_NONE;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (pad && ev->gdevice.which == SDL_GetGamepadID(pad)) {
            SDL_CloseGamepad(pad); pad = NULL; padOpen();
        }
        return IA_NONE;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Scancode k = ev->key.scancode;
        Uint16 mod = ev->key.mod;
        if (k == SDL_SCANCODE_F11 || (k == SDL_SCANCODE_RETURN && (mod & SDL_KMOD_ALT))) return IA_FULLSCREEN;
#ifdef __APPLE__
        if (k == SDL_SCANCODE_F && (mod & SDL_KMOD_GUI) && (mod & SDL_KMOD_CTRL)) return IA_FULLSCREEN;
#endif
        if (k == SDL_SCANCODE_F10) return IA_RESOLUTION;
        if (k == SDL_SCANCODE_AC_BACK) return inMenu ? IA_BACK : IA_PAUSE;       /* Android back button or gesture */
        if (inMenu) {
            if (k == SDL_SCANCODE_UP || k == SDL_SCANCODE_W) return IA_UP;
            if (k == SDL_SCANCODE_DOWN || k == SDL_SCANCODE_S) return IA_DOWN;
            if (k == SDL_SCANCODE_LEFT || k == SDL_SCANCODE_A) return IA_LEFT;
            if (k == SDL_SCANCODE_RIGHT || k == SDL_SCANCODE_D) return IA_RIGHT;
            if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_SPACE) return IA_OK;
            if (k == SDL_SCANCODE_ESCAPE) return IA_BACK;
            return IA_NONE;
        }
        if (k == SDL_SCANCODE_ESCAPE) return IA_PAUSE;
        if (k == SDL_SCANCODE_R) return IA_RELOAD;
        if (k == SDL_SCANCODE_H) return IA_GUIDE;
        if (k == SDL_SCANCODE_1) return IA_WEAPON0;
        if (k == SDL_SCANCODE_2) return IA_WEAPON1;
        if (k == SDL_SCANCODE_3) return IA_WEAPON2;
        if (k == SDL_SCANCODE_4) return IA_WEAPON3;
        if (k == SDL_SCANCODE_LCTRL) return IA_FIRE;
        return IA_NONE;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (ev->button.which == SDL_TOUCH_MOUSEID && !inMenu && state == ST_PLAY) return IA_NONE;   /* fingers have their own buttons */
        return ev->button.button == SDL_BUTTON_LEFT ? IA_FIRE : IA_NONE;
    case SDL_EVENT_MOUSE_WHEEL: return ev->wheel.y > 0 ? IA_PREV : ev->wheel.y < 0 ? IA_NEXT : IA_NONE;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (ev->gaxis.axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) return IA_NONE;
        if (ev->gaxis.value > 16000 && !trigWas) { trigWas = 1; return inMenu ? IA_NONE : IA_FIRE; }
        if (ev->gaxis.value < 8000) trigWas = 0;
        return IA_NONE;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        switch (ev->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return inMenu ? IA_OK : IA_CONFIRM;      /* jump is polled; when dead or at the end it restarts */
        case SDL_GAMEPAD_BUTTON_EAST: return inMenu ? IA_BACK : IA_NONE;
        case SDL_GAMEPAD_BUTTON_START: return inMenu ? IA_BACK : IA_PAUSE;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return inMenu ? IA_UP : IA_NONE;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return inMenu ? IA_DOWN : IA_NONE;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return inMenu ? IA_LEFT : IA_PREV;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return inMenu ? IA_RIGHT : IA_NEXT;
        case SDL_GAMEPAD_BUTTON_WEST: return inMenu ? IA_NONE : IA_RELOAD;
        case SDL_GAMEPAD_BUTTON_NORTH: return inMenu ? IA_NONE : IA_NEXT;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return inMenu ? IA_NONE : IA_PREV;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return inMenu ? IA_NONE : IA_NEXT;
        case SDL_GAMEPAD_BUTTON_BACK: return inMenu ? IA_NONE : IA_GUIDE;
        default: return IA_NONE;
        }
    default: return IA_NONE;
    }
}
