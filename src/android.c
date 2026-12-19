/* ANDROID — the assets are inside the APK, where fopen() cannot read them: copy them once into the
 * app's private storage and work from there (saves and settings live there too). */
#ifdef __ANDROID__
#include "forest.h"
#include <sys/stat.h>
#include <unistd.h>

static void makeDirs(char *path) {
    for (char *s = path; (s = strchr(s + 1, '/'));) { *s = 0; mkdir(path, 0700); *s = '/'; }
}
/* files.txt (written by the Gradle build): a stamp of the content, then one path per line */
int androidAssets(void) {
    const char *dir = SDL_GetAndroidInternalStoragePath();
    if (!dir || chdir(dir)) return 0;
    /* stderr goes nowhere on Android: adb shell run-as org.darkforest.mobile (or .quest) cat files/stderr.log */
    if (!freopen("stderr.log", "w", stderr)) SDL_Log("no stderr.log");
    else setvbuf(stderr, NULL, _IONBF, 0);
    size_t n;
    char *list = SDL_LoadFile("files.txt", &n), *save = NULL;
    if (!list) return 0;
    char *stamp = SDL_strtok_r(list, "\n", &save);
    if (!stamp) { SDL_free(list); return 0; }
    char *done = SDL_LoadFile(".extracted", &n);
    int ok = 1, fresh = done && !strcmp(done, stamp);
    SDL_free(done);
    if (!fresh) {
        remove(".extracted");
        for (char *p; ok && (p = SDL_strtok_r(NULL, "\n", &save));) {
            remove(p);                  /* SDL looks in the storage first: an old copy would hide the new one */
            size_t len;
            void *data = SDL_LoadFile(p, &len);
            makeDirs(p);
            ok = data && SDL_SaveFile(p, data, len);
            if (!ok) SDL_Log("asset %s: %s", p, SDL_GetError());
            SDL_free(data);
        }
        if (ok) ok = SDL_SaveFile(".extracted", stamp, strlen(stamp));
    }
    SDL_free(list);
    return ok;
}
#endif
