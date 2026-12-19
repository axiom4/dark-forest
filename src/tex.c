/* TEXTURES FROM FILE — lazy loading with cache.
 * Each texture lives in assets/textures/<name>.png (power of two, any size) and is
 * uploaded to the GPU only the first time it is requested. */
#include "forest.h"
#include <dirent.h>
#include <strings.h>

#define MAXTEX 64          /* 25 textures today; a full cache would reload (and leak) at every call */

typedef struct {
    char name[32];
    GLuint tex;
} TexSlot;

static TexSlot cache[MAXTEX];
static int ncache;

GLuint texGet(const char *name) {
    for (int i = 0; i < ncache; i++)
        if (!strcmp(cache[i].name, name)) return cache[i].tex;

    /* the name also comes from the model .parts files (model.c): only open a file that really
     * exists in assets/textures, with the name read from the folder, so no path gets out of there */
    char path[288] = "", want[64];
    snprintf(want, sizeof(want), "%s.png", name);
    DIR *dir = opendir("assets/textures");
    for (struct dirent *e; dir && (e = readdir(dir));)
        if (e->d_name[0] != '.' && !strcasecmp(e->d_name, want)) {     /* like the Mac disk: case-insensitive */
            snprintf(path, sizeof(path), "assets/textures/%s", e->d_name);
            break;
        }
    if (dir) closedir(dir);
    int w, h;
    uint8_t *img = path[0] ? pngLoad(path, &w, &h) : 0;
    GLuint t = 0;
    if (img) {
        gfxGenTextures(1, &t);
        gfxBindTexture(GL_TEXTURE_2D, t);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                        GL_LINEAR_MIPMAP_LINEAR);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);         /* no squares up close */
        gfxTexParameterf(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */, 8);  /* sharp ground at a grazing angle */
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        gfxTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        gfxTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, img);
        gfxGenerateMipmap(GL_TEXTURE_2D);
        free(img);
    } else {
        fprintf(stderr, "tex: missing assets/textures/%s.png\n", name);
    }
    if (ncache < MAXTEX) {
        snprintf(cache[ncache].name, 32, "%s", name);
        cache[ncache++].tex = t;
    } else fprintf(stderr, "tex: cache full (%d), raise MAXTEX\n", MAXTEX);
    return t;
}

/* every texture now, so no file is read or mipmapped mid-game (not inside a mesh list: see worldBuild) */
void texPreloadAll(void) {
    DIR *dir = opendir("assets/textures");
    for (struct dirent *e; dir && (e = readdir(dir));) {
        size_t n = strlen(e->d_name);
        if (e->d_name[0] == '.' || n < 5 || n - 4 >= 32 || strcasecmp(e->d_name + n - 4, ".png")) continue;
        char name[32];
        snprintf(name, sizeof(name), "%.*s", (int)(n - 4), e->d_name);
        texGet(name);
    }
    if (dir) closedir(dir);
}

void texWarm(void) { for (int i = 0; i < ncache; i++) if (cache[i].tex) gfxWarmTexture(cache[i].tex); }
