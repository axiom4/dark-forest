/* input: dead zone of the sticks, and events → what the player wants (no window, no device) */
#include <assert.h>
#include "../src/input.c"

Settings cfg = {.sensitivity = 10};

static SDL_Event key(SDL_Scancode k, SDL_Keymod mod) {
    SDL_Event e; memset(&e, 0, sizeof(e));
    e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = k; e.key.mod = mod;
    return e;
}
static SDL_Event padBtn(int b) { SDL_Event e; memset(&e, 0, sizeof(e)); e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN; e.gbutton.button = (Uint8)b; return e; }
static SDL_Event trig(int v) { SDL_Event e; memset(&e, 0, sizeof(e)); e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION; e.gaxis.axis = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER; e.gaxis.value = (Sint16)v; return e; }

int main(void) {
    assert(inputStick(0) == 0 && inputStick(5000) == 0 && inputStick(-5000) == 0);     /* the rest of a stick */
    assert(inputStick(32767) == 1 && inputStick(-32768) == -1);
    assert(inputStick(16000) > 0 && inputStick(16000) < 0.5f && inputStick(-16000) < 0);

    SDL_Event e = key(SDL_SCANCODE_R, 0);
    assert(inputAction(&e, 0) == IA_RELOAD && inputAction(&e, 1) == IA_NONE);
    e = key(SDL_SCANCODE_W, 0);
    assert(inputAction(&e, 0) == IA_NONE && inputAction(&e, 1) == IA_UP);              /* walking is polled; in the menu it moves */
    e = key(SDL_SCANCODE_ESCAPE, 0);
    assert(inputAction(&e, 0) == IA_PAUSE && inputAction(&e, 1) == IA_BACK);
    e = key(SDL_SCANCODE_RETURN, SDL_KMOD_LALT);
    assert(inputAction(&e, 0) == IA_FULLSCREEN && inputAction(&e, 1) == IA_FULLSCREEN);
    e = key(SDL_SCANCODE_F11, 0);
    assert(inputAction(&e, 0) == IA_FULLSCREEN);
    e = key(SDL_SCANCODE_RETURN, 0);
    assert(inputAction(&e, 1) == IA_OK && inputAction(&e, 0) == IA_NONE);
#ifdef __APPLE__
    e = key(SDL_SCANCODE_F, SDL_KMOD_LGUI | SDL_KMOD_LCTRL);
    assert(inputAction(&e, 0) == IA_FULLSCREEN);
#endif
    e = key(SDL_SCANCODE_3, 0);
    assert(inputAction(&e, 0) == IA_WEAPON2);

    e = padBtn(SDL_GAMEPAD_BUTTON_SOUTH);
    assert(inputAction(&e, 0) == IA_CONFIRM && inputAction(&e, 1) == IA_OK);
    e = padBtn(SDL_GAMEPAD_BUTTON_START);
    assert(inputAction(&e, 0) == IA_PAUSE && inputAction(&e, 1) == IA_BACK);
    e = padBtn(SDL_GAMEPAD_BUTTON_DPAD_UP);
    assert(inputAction(&e, 0) == IA_NONE && inputAction(&e, 1) == IA_UP);
    e = padBtn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    assert(inputAction(&e, 0) == IA_NEXT);

    e = trig(30000);                                     /* a pull counts once until it is released */
    assert(inputAction(&e, 0) == IA_FIRE && inputAction(&e, 0) == IA_NONE);
    e = trig(0);
    inputAction(&e, 0);
    e = trig(30000);
    assert(inputAction(&e, 0) == IA_FIRE);

    float dy, dp;
    inputLook(0.1f, &dy, &dp);                           /* no pad: no turning */
    assert(dy == 0 && dp == 0 && !inputPadConnected());
    puts("input: ok");
    return 0;
}
