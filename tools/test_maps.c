/* Every map loads and every horde of it finds room to rise. No window. */
#include <assert.h>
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
    puts("maps: ok");
    return 0;
}
