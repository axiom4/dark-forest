/* Every map loads and every horde of it finds room to rise. No window. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "forest.h"
#include "stubs.h"

int main(void) {
    int files = 0;
    char path[64];
    FILE *f;
    while (snprintf(path, sizeof(path), "assets/maps/%02d.map", files + 1), (f = fopen(path, "r"))) { fclose(f); files++; }
    assert(loadLevels() == files);                       /* none discarded */
    for (level = 0; level < nlevels; level++) {
        resetLevel();
        int total = soulsLeft();                        /* must not change when a horde comes out */
        for (const char *w; (w = levelWave(level, horde)); horde++) {
            for (int i = 0; i < nmon; i++) total -= mons[i].alive, mons[i].alive = 0;
            assert(soulsLeft() == total);
            int before = 0, after = 0;
            spawnHorde(w);
            for (int i = 0; i < nmon; i++) after += mons[i].alive;
            assert(after - before == (int)strlen(w));
            horde++; assert(soulsLeft() == total); horde--;
        }
        printf("map %02d: %d hordes\n", level + 1, horde);
        horde = 0;
    }
    /* the arrow: nearest living monster, seen from where the player looks */
    float ang;
    nmon = 0; playerX = playerZ = playerYaw = 0;
    assert(!monArrow(&ang));
    addMon('E', 0, -5);                                  /* yaw 0 looks towards -Z */
    assert(monArrow(&ang) && fabsf(ang) < 1e-3f);
    Mon *near = addMon('D', 3, 0);
    assert(monArrow(&ang) && fabsf(ang - 1.5708f) < 1e-3f);          /* on the right */
    playerYaw = -1.5708f;                                /* turned right: now ahead */
    assert(monArrow(&ang) && fabsf(ang) < 1e-3f);
    near->alive = 0;
    assert(monArrow(&ang) && fabsf(ang + 1.5708f) < 1e-3f);          /* the far one, on the left */
    /* on every map: walking where the arrow says leads round the walls to the monster */
    for (level = 0; level < nlevels; level++) {
        resetLevel();
        for (int k = 0; k < 20; k++) {
            nmon = 0;
            spawnHorde("E");                                /* on a cell that can be reached */
            float x0 = playerX, z0 = playerZ;
            int step = 0;
            for (playerYaw = 0; hypotf(mons[0].x - playerX, mons[0].z - playerZ) > 1; step++) {
                assert(step < 4000 && monArrow(&ang));
                playerYaw -= ang;
                playerX -= sinf(playerYaw) * 0.2f; playerZ -= cosf(playerYaw) * 0.2f;
                int c = cellChar((int)(playerX / T), (int)(playerZ / T));
                assert(c != '#' && c != 'C');
            }
            playerX = x0; playerZ = z0;
        }
        /* no monster left: nothing to point at until the portal opens, then the way out */
        nmon = 0; portalOpen = 0;
        assert(!monArrow(&ang));
        portalOpen = 1;
        int step = 0;
        for (playerYaw = 0; hypotf(portalX - playerX, portalZ - playerZ) > 1; step++) {
            assert(step < 4000 && monArrow(&ang));
            playerYaw -= ang;
            playerX -= sinf(playerYaw) * 0.2f; playerZ -= cosf(playerYaw) * 0.2f;
            int c = cellChar((int)(playerX / T), (int)(playerZ / T));
            assert(c != '#' && c != 'C');
        }
    }
    puts("maps: ok");
    return 0;
}
