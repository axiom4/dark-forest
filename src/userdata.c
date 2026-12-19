/* USERDATA — settings.cfg and the save slots live in the user's data folder, not next to the program
   (Program Files, /usr/share and a signed .app are not writable). Desktop only: the phones already work from theirs. */
#include "forest.h"

char settingsPath[1024] = "settings.cfg";

static int copyFile(const char *from, const char *to) {
    FILE *a = fopen(from, "rb"), *b = a ? fopen(to, "wb") : NULL;
    if (!b) { if (a) fclose(a); return 0; }
    char buf[4096];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) ok = 0;
    fclose(a);
    if (fclose(b)) ok = 0;
    if (!ok) remove(to);
    return ok;
}

/* the files from before (next to the program) are copied once; the old ones stay where they are */
static void adopt(const char *dir, const char *name) {
    char to[1024];
    snprintf(to, sizeof to, "%s%s", dir, name);
    FILE *f = fopen(to, "rb");
    if (f) { fclose(f); return; }
    copyFile(name, to);
}

void userDataInit(void) {
#ifndef MOBILE
    char *dir = SDL_GetPrefPath("dark-forest", "dark-forest");
    if (!dir) return;                                  /* cannot say: keep working next to the program */
    static char saves[1024];
    snprintf(saves, sizeof saves, "%s", dir);
    saveDir = saves;
    snprintf(settingsPath, sizeof settingsPath, "%ssettings.cfg", dir);
    adopt(dir, "settings.cfg");
    for (int i = 1; i <= NSLOTS; i++) {
        char name[32];
        snprintf(name, sizeof name, "save%d.sav", i);
        adopt(dir, name);
    }
    SDL_free(dir);
#endif
}
