/* IOS — the app bundle is read-only, and the game writes settings.cfg and the saves next to the assets.
 * Work from the app's own folder instead, with the bundle's assets/ linked into it. */
#include "forest.h"
#ifdef SDL_PLATFORM_IOS
#include <unistd.h>

int iosAssets(void) {
    const char *base = SDL_GetBasePath();
    char *pref = SDL_GetPrefPath("darkforest", "darkforest");
    if (!base || !pref) { SDL_free(pref); return 0; }
    char from[1024];
    snprintf(from, sizeof(from), "%sassets", base);
    if (chdir(pref)) { SDL_free(pref); return 0; }
    SDL_free(pref);
    unlink("assets");                          /* the bundle moves at every install: make the link again */
    return symlink(from, "assets") == 0;
}
#endif
