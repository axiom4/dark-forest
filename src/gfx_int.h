/* GFX internals: what gfx.c (state, geometry assembly) asks of a backend (gfx_gl.c, gfx_gpu.c). */
#ifndef GFX_INT_H
#define GFX_INT_H
#include "forest.h"

typedef struct { float p[3], n[3], c[4], t[3]; } Vtx;       /* 13 floats: position, normal, color, texcoord */

/* the switches draws depend on; gfx.c owns them, the backend applies them */
typedef struct {
    int depth, cull, blend, polyOff;
    GLboolean depthMask;
    GLenum bsrc, bdst;
    GLint vp[4];                       /* x, y, w, h in pixels, origin bottom-left (the game's convention) */
    float polyF, polyU;
} RState;

enum { UK_F1 = 1, UK_F2, UK_F3, UK_F4, UK_M3 = 9, UK_M4 = 16, UK_I1 = 100 };   /* uniform kinds: floats per element, or int */

typedef struct GfxBE {
    const char *name;
    SDL_WindowFlags windowFlags;                               /* SDL_WINDOW_OPENGL for GL, 0 for SDL GPU */
    void (*preWindow)(int samples);                            /* context attributes, before the window exists */
    int clip01;                                                /* clip-space depth is 0..1 (Metal, Vulkan, D3D) instead of -1..1 */
    void (*vsync)(int on);
    int (*init)(SDL_Window *win);                              /* 0 = failed */
    void (*frameBegin)(void);
    void (*present)(void);                                     /* end of frame: show it */
    /* programs: sources are the GL ones; other backends load what was built from them under `name` */
    GLuint (*program)(const char *name, const char *vs, const char *fs);
    GLuint (*programMV)(GLuint normal, const char *name, const char *vs, const char *fs, GLint *map, int mapN);   /* the same program for two views at once (GL_OVR_multiview2), or NULL.
                                                  * map[location in the normal one] = location in this one, for the uniforms the game sets */
    void (*use)(GLuint p);
    GLint (*uloc)(GLuint p, const char *name);
    void (*uni)(GLint loc, int kind, int n, const float *v);   /* on the program selected by use() */
    /* geometry */
    void (*stream)(const Vtx *v, int n, GLenum mode, const RState *rs);
    GLuint (*meshBuild)(const Vtx *v, int n);
    void (*meshDraw)(GLuint h, int first, int count, const RState *rs);
    void (*meshFree)(GLuint h);
    void (*arrays)(const Vtx *v, int n);
    void (*elements)(const unsigned *idx, int n, const RState *rs);
    /* framebuffer */
    void (*clear)(GLbitfield mask, const float *rgba, const RState *rs);
    void (*readPixels)(int w, int h, void *rgb);
    /* textures */
    GLuint (*texNew)(void);
    void (*activeTex)(int unit);
    void (*texBind)(GLuint t);
    void (*texImage)(GLuint t, int level, int w, int h, GLenum ifmt, GLenum fmt, GLenum type, const void *px);
    void (*texParam)(GLuint t, GLenum pname, float v);
    void (*texMip)(GLuint t);
    void (*texCopy)(GLuint t, int xo, int yo, int x, int y, int w, int h);   /* from the screen, origin bottom-left */
    void (*pixelStore)(GLenum pname, int v);
} GfxBE;

extern const GfxBE gfxGL;
extern const GfxBE gfxGPU;
void gfxChoose(const GfxBE *be);
const GfxBE *gfxByName(const char *name);   /* "opengl", "gpu"; NULL if unknown */
const GfxBE *gfxBackend(void);
int gfxAttach(SDL_Window *win);       /* after the window exists: init the backend (replaces gfxInit's argument) */
#endif
