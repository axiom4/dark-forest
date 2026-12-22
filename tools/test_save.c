/* Save slots: what goes in comes back, a bad file changes nothing. No window. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "forest.h"
#include "stubs.h"

int main(void) {
    saveDir = "build/test_";
    remove("build/test_save1.sav");
    for (int i = 0; i < 6; i++) monStats[i].health = 10;    /* the stub has no .stats files */
    assert(loadLevels() > 0 && !saveUsed(0));
    double t = 0;
    level = 1; resetLevel();
    assert(!saveGame(0, 1));                              /* not while dead or on the title */
    state = ST_PLAY;
    health = 37; bullets = 12; shells = 3; playerYaw = 1.25f; magAmmo[1] = 2; magAmmo[2] = 1; magAmmo[3] = 4; owned[3] = 1;
    curWeapon = 2; owned[2] = 1; horde = 1;
    float x = playerX, z = playerZ;
    int alive = 0;
    mons[0].alive = 0;                                    /* one killed, one hurt */
    mons[1].hp = 5;
    for (int i = 0; i < nmon; i++) alive += mons[i].alive;
    picks[0].taken = 1; picks[0].respawn = 7;
    assert(saveGame(0, 93.5) && saveUsed(0));
    assert(strstr(saveLabel(0), "LEVEL 2"));

    level = 0; resetLevel(); health = 100; curWeapon = 1;
    assert(loadGame(0, &t));
    assert(level == 1 && health == 37 && bullets == 12 && shells == 3 && t == 93.5);
    assert(playerX == x && playerZ == z && playerYaw == 1.25f && curWeapon == 2 && owned[2] && horde == 1);
    assert(magAmmo[1] == 2 && magAmmo[2] == 1 && nmon == alive && mons[0].hp == 5);
    assert(picks[0].taken && picks[0].respawn == 7);
    assert(owned[3] && magAmmo[3] == 4);

    /* a save from before the Defender: loads, without it */
    static char old[65536];
    FILE *o = fopen("build/test_save1.sav", "r");
    old[fread(old, 1, sizeof(old) - 1, o)] = 0;
    fclose(o);
    char *cut = strstr(old, "defender "), *rest = strchr(cut, '\n') + 1;
    memmove(cut, rest, strlen(rest) + 1);
    o = fopen("build/test_save1.sav", "w"); fputs(old, o); fclose(o);
    assert(loadGame(0, &t) && !owned[3] && magAmmo[3] == MAG_DEFENDER && curWeapon == 2);

    /* cut short, then nonsense: refused, the game stays as it is */
    static const char *const BAD[] = {"darkforest-save 1\nlevel 0\nhealth 50\n", "hello\n",
        "darkforest-save 1\nlevel 99\nhealth 50\ntime 0 0\nplayer 8 8 0 0\nammo 1 1 1 1\nweapon 1 0\nhorde 0\nend\n",
        "darkforest-save 1\nlevel 0\nhealth 50\ntime 0 0\nplayer 8 8 0 0\nammo inf 1 1 1\nweapon 1 0\nhorde 0\nend\n"};   /* inf is a float too */
    for (int k = 0; k < 4; k++) {
        FILE *f = fopen("build/test_save1.sav", "w");
        fputs(BAD[k], f);
        fclose(f);
        assert(!loadGame(0, &t) && level == 1 && health == 37);
        assert(strstr(saveLabel(0), "DAMAGED"));
    }
    puts("save: ok");
    return 0;
}
