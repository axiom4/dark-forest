/* Every map loads and every horde of it finds room to rise. No window. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "forest.h"

Mon mons[MAXMON];      int nmon, npick, ndoor, nproj, horde;
Pickup picks[MAXPICK]; Door doors[MAXDOOR];
MonStats monStats[6];
float playerX, playerZ, playerYaw, pitch, camY, health, bullets, shells, atkCd, atkAnim, flashT, hurtT, levelTime, musicTension, msgT;
int owned[3], curWeapon;
char hudMsg[80];
float groundH(float x, float z) { (void)x; (void)z; return 0; }
void worldBuild(void) {}
void weatherReset(void) {}
void resetPlayerMotion(void) {}
int weatherKind(const char *s) { (void)s; return 0; }
void fxBurst(int type, float x, float y, float z, int n) { (void)type; (void)x; (void)y; (void)z; (void)n; }
void sfxRise(float x, float z) { (void)x; (void)z; }

int main(void) {
    int files = 0;
    char path[64];
    FILE *f;
    while (snprintf(path, sizeof(path), "assets/maps/%02d.map", files + 1), (f = fopen(path, "r"))) { fclose(f); files++; }
    assert(loadLevels() == files);                       /* none discarded */
    for (level = 0; level < nlevels; level++) {
        resetLevel();
        for (const char *w; (w = levelWave(level, horde)); horde++) {
            for (int i = 0; i < nmon; i++) mons[i].alive = 0;
            int before = 0, after = 0;
            spawnHorde(w);
            for (int i = 0; i < nmon; i++) after += mons[i].alive;
            assert(after - before == (int)strlen(w));
        }
        printf("map %02d: %d hordes\n", level + 1, horde);
        horde = 0;
    }
    puts("maps: ok");
    return 0;
}
