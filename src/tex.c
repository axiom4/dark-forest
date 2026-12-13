/* TEXTURES FROM FILE — lazy loading with cache.
 * Each texture lives in assets/textures/<name>.png (256x256) and is
 * uploaded to the GPU only the first time it is requested. */
#include "forest.h"
#include <dirent.h>
#include <strings.h>

#define MAXTEX 32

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
    char path[160] = "", want[64];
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
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                        GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, img);
        glGenerateMipmap(GL_TEXTURE_2D);
        free(img);
    } else {
        fprintf(stderr, "tex: missing assets/textures/%s.png\n", name);
    }
    if (ncache < MAXTEX) {
        snprintf(cache[ncache].name, 32, "%s", name);
        cache[ncache++].tex = t;
    }
    return t;
}