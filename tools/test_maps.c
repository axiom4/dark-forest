/* Every map loads and every horde of it finds room to rise. No window. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "forest.h"
#include "stubs.h"

/* checked on macOS (clang) and Linux (gcc); a map edited on purpose changes its value: take the new one from the line printed below */
static const unsigned FOREST[] = {0x9528e73d, 0xd76d787b, 0xaf6cccbe, 0x2cb91c41, 0x1b307a2e, 0x5e18e4b4, 0x8964cf8a, 0xf0af3038};

/* the forest is drawn with the game's own random numbers: it must come out the same with every compiler and on every
   platform (Windows once gave a 15-bit rand() and a different, clumped forest). Positions to 10 cm. */
static unsigned propHash(void) {
    unsigned h = 2166136261u;
    for (int i = 0; i < nprop; i++) {
        int v[5] = {props[i].type, props[i].var, (int)(props[i].x * 10), (int)(props[i].z * 10), (int)(props[i].s * 10)};
        for (int k = 0; k < 5; k++) h = (h ^ (unsigned)v[k]) * 16777619u;
    }
    return h;
}

int main(void) {
    int files = 0;
    char path[64];
    FILE *f;
    while (snprintf(path, sizeof(path), "assets/maps/%02d.map", files + 1), (f = fopen(path, "r"))) { fclose(f); files++; }
    assert(loadLevels() == files);                       /* none discarded */
    for (level = 0; level < nlevels; level++) {
        resetLevel();
        const Pickup *w = &picks[npick - 1];            /* the Defender: on every map, last (saves), near the start, nothing on it */
        assert(w->type == 4 && hypotf(w->x - playerX, w->z - playerZ) < 13);
        for (int i = 0; i < nprop; i++) assert(!props[i].r || hypotf(props[i].x - w->x, props[i].z - w->z) > props[i].r + 0.5f);
        if (indoor) {                                   /* closed: no way out to the edge, every cell reachable on foot, the vaults on the half-cell grid */
            const LvP *P = levelParams();
            static char seen[MAPH][MAPW];
            static int q[MAPW * MAPH];
            int n = 1, open = 0;
            memset(seen, 0, sizeof(seen));
            q[0] = (int)(playerZ / T) * MAPW + (int)(playerX / T); seen[q[0] / MAPW][q[0] % MAPW] = 1;
            for (int h = 0; h < n; h++)
                for (int d = 0; d < 4; d++) {
                    int i = q[h] % MAPW + (d == 0) - (d == 1), j = q[h] / MAPW + (d == 2) - (d == 3), c = cellChar(i, j);
                    assert(c != '#');
                    if (c != 'C' && !seen[j][i]) { seen[j][i] = 1; q[n++] = j * MAPW + i; }
                }
            for (int j = 0; j < MAPH; j++) for (int i = 0; i < MAPW; i++) open += cellChar(i, j) != 'C';
            assert(open == n);
            for (int k = 0; k < P->nvault; k++) assert(fmodf(P->vault[k].x0, 2) == 0 && fmodf(P->vault[k].z0, 2) == 0 && fmodf(P->vault[k].x1, 2) == 0 && fmodf(P->vault[k].z1, 2) == 0);
        }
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
        printf("map %02d: %d hordes, forest %08x (%d props)\n", level + 1, horde, propHash(), nprop);
        if (level < (int)(sizeof FOREST / sizeof *FOREST)) assert(propHash() == FOREST[level]);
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
