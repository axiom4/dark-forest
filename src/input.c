/* INPUT — the one place that knows the devices. The game asks for what the player wants (walk, look,
 * fire, pause...) and not for keys:
 *   keyboard + mouse   always (WASD / arrows, mouse look, wheel, 1-3, R, H, ESC)
 *   gamepad            any SDL game controller, hot-plugged: sticks, triggers, d-pad, rumble
 * Each system keeps its own habits: full screen is F11 or Alt+Enter, and Ctrl+Cmd+F on the Mac. */
#include "forest.h"

#define DEAD 0.22f                       /* the middle of a stick that does not rest at 0 */
#define LOOKSPEED 2.6f                   /* rad/s at full stick, with mouse sensitivity 10 */

static SDL_GameController *pad;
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
    for (int i = 0; !pad && i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
}

void inputInit(void) { padOpen(); }
int inputPadConnected(void) { return pad != NULL; }

void inputRumble(float strength, int ms) {
#if SDL_VERSION_ATLEAST(2, 0, 9)
    if (!pad || strength <= 0) return;
    if (strength > 1) strength = 1;
    SDL_GameControllerRumble(pad, (Uint16)(strength * 0xFFFF), (Uint16)(strength * 0.6f * 0xFFFF), (Uint32)ms);
#else
    (void)strength; (void)ms;
#endif
}

static float axis(SDL_GameControllerAxis a) { return pad ? inputStick(SDL_GameControllerGetAxis(pad, a)) : 0; }
static int button(SDL_GameControllerButton b) { return pad && SDL_GameControllerGetButton(pad, b); }

void inputMove(PlayerInput *in) {
    const Uint8 *kb = SDL_GetKeyboardState(NULL);
    in->fwd = (kb[SDL_SCANCODE_W] || kb[SDL_SCANCODE_UP]) - (kb[SDL_SCANCODE_S] || kb[SDL_SCANCODE_DOWN]);
    in->strafe = (kb[SDL_SCANCODE_D] || kb[SDL_SCANCODE_RIGHT]) - (kb[SDL_SCANCODE_A] || kb[SDL_SCANCODE_LEFT]);
    in->sprint = kb[SDL_SCANCODE_LSHIFT] || kb[SDL_SCANCODE_RSHIFT];
    in->jump = kb[SDL_SCANCODE_SPACE];
    if (pad) {
        in->fwd -= axis(SDL_CONTROLLER_AXIS_LEFTY);
        in->strafe += axis(SDL_CONTROLLER_AXIS_LEFTX);
        in->sprint |= button(SDL_CONTROLLER_BUTTON_LEFTSTICK);
        in->jump |= button(SDL_CONTROLLER_BUTTON_A);
    }
    in->fwd = fmaxf(-1, fminf(1, in->fwd));
    in->strafe = fmaxf(-1, fminf(1, in->strafe));
}

/* right stick: how far to turn this frame (radians); the mouse comes as events */
void inputLook(float dt, float *dyaw, float *dpitch) {
    float k = LOOKSPEED * cfg.sensitivity / 10.0f * dt;
    *dyaw = -axis(SDL_CONTROLLER_AXIS_RIGHTX) * k;
    *dpitch = axis(SDL_CONTROLLER_AXIS_RIGHTY) * (cfg.invertY ? -k : k);
}

/* an event → what the player wants. Pad plugging comes through here too. */
int inputAction(const SDL_Event *ev, int inMenu) {
    switch (ev->type) {
    case SDL_CONTROLLERDEVICEADDED: padOpen(); return IA_NONE;
    case SDL_CONTROLLERDEVICEREMOVED:
        if (pad && ev->cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))) {
            SDL_GameControllerClose(pad); pad = NULL; padOpen();
        }
        return IA_NONE;
    case SDL_KEYDOWN: {
        SDL_Scancode k = ev->key.keysym.scancode;
        Uint16 mod = ev->key.keysym.mod;
        if (k == SDL_SCANCODE_F11 || (k == SDL_SCANCODE_RETURN && (mod & KMOD_ALT))) return IA_FULLSCREEN;
#ifdef __APPLE__
        if (k == SDL_SCANCODE_F && (mod & KMOD_GUI) && (mod & KMOD_CTRL)) return IA_FULLSCREEN;
#endif
        if (k == SDL_SCANCODE_F10) return IA_RESOLUTION;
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
        if (k == SDL_SCANCODE_LCTRL) return IA_FIRE;
        return IA_NONE;
    }
    case SDL_MOUSEBUTTONDOWN: return ev->button.button == SDL_BUTTON_LEFT ? IA_FIRE : IA_NONE;
    case SDL_MOUSEWHEEL: return ev->wheel.y > 0 ? IA_PREV : ev->wheel.y < 0 ? IA_NEXT : IA_NONE;
    case SDL_CONTROLLERAXISMOTION:
        if (ev->caxis.axis != SDL_CONTROLLER_AXIS_TRIGGERRIGHT) return IA_NONE;
        if (ev->caxis.value > 16000 && !trigWas) { trigWas = 1; return inMenu ? IA_NONE : IA_FIRE; }
        if (ev->caxis.value < 8000) trigWas = 0;
        return IA_NONE;
    case SDL_CONTROLLERBUTTONDOWN:
        switch (ev->cbutton.button) {
        case SDL_CONTROLLER_BUTTON_A: return inMenu ? IA_OK : IA_CONFIRM;      /* jump is polled; when dead or at the end it restarts */
        case SDL_CONTROLLER_BUTTON_B: return inMenu ? IA_BACK : IA_NONE;
        case SDL_CONTROLLER_BUTTON_START: return inMenu ? IA_BACK : IA_PAUSE;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return inMenu ? IA_UP : IA_NONE;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return inMenu ? IA_DOWN : IA_NONE;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return inMenu ? IA_LEFT : IA_PREV;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return inMenu ? IA_RIGHT : IA_NEXT;
        case SDL_CONTROLLER_BUTTON_X: return inMenu ? IA_NONE : IA_RELOAD;
        case SDL_CONTROLLER_BUTTON_Y: return inMenu ? IA_NONE : IA_NEXT;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return inMenu ? IA_NONE : IA_PREV;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return inMenu ? IA_NONE : IA_NEXT;
        case SDL_CONTROLLER_BUTTON_BACK: return inMenu ? IA_NONE : IA_GUIDE;
        default: return IA_NONE;
        }
    default: return IA_NONE;
    }
}
