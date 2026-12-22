/* The Defender's 8+1: racked after each shot, loaded shell by shell, stopped by the trigger. Links the game but main.c. */
#undef NDEBUG
#include <assert.h>
#include "../src/game.c"

int screenW = 800, screenH = 600, winW = 800, winH = 600;
float safeL, safeR, safeB, viewTan = 1;
const Eye *eye; int stereo;

static float run(int until) { float t = 0; while (wState != until && t < 20) { updateWeapon(1 / 60.0f); t += 1 / 60.0f; } return t; }

int main(void) {
    static const char *rows[MAPH];                      /* open ground */
    for (int j = 0; j < MAPH; j++) rows[j] = "................................";
    levelMap = rows; playerX = playerZ = 64;
    state = ST_PLAY; owned[3] = 1; curWeapon = nextWeapon = 3; shells = 20;
    assert(magAmmo[3] == 9);
    for (int i = 0; i < 9; i++) {
        fireWeapon();
        assert(magAmmo[3] == 8 - i && wState == WS_FIRE);
        fireWeapon();                                   /* not before it is racked */
        assert(magAmmo[3] == 8 - i);
        float t = 0; while (wState == WS_FIRE) { updateWeapon(1 / 60.0f); t += 1 / 60.0f; }
        assert(fabsf(t - FIRE_DEFENDER) < 0.04f);
    }
    assert(wState == WS_RELOAD);                        /* empty: by itself, with one rack */
    float t = run(WS_READY);
    assert(magAmmo[3] == 9 && shells == 11 && fabsf(t - (0.4f + 9 * 0.6f + 0.8f + 0.4f)) < 0.3f);
    reloadWeapon(); assert(wState == WS_READY);         /* full */
    magAmmo[3] = 3; reloadWeapon();
    for (int i = 0; i < 40; i++) updateWeapon(1 / 60.0f);
    fireWeapon();                                       /* mid-shell: that one goes in, then the shot */
    run(WS_FIRE);
    assert(magAmmo[3] == 3 && shells == 10);
    run(WS_READY); magAmmo[3] = 0; shells = 2; reloadWeapon(); run(WS_READY);
    assert(magAmmo[3] == 2 && shells == 0);             /* the reserve runs out */
    magAmmo[3] = 0; fireWeapon();
    assert(wState == WS_READY);                         /* a click */
    shells = 5; reloadWeapon();
    for (int i = 0; i < 80; i++) updateWeapon(1 / 60.0f);
    requestWeapon(0);                                   /* put away before the rack: nothing lost */
    assert(magAmmo[3] == 0 && shells == 5);
    puts("defender: ok");
    return 0;
}
