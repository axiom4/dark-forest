/* GFX backend: OpenGL 3.3 core (Windows, Linux, macOS; ES 3.0 for Android would differ only in the shader header). */
#include "gfx_int.h"
#include <string.h>
#include <stddef.h>
#ifndef GL_PROGRAM_POINT_SIZE
#define GL_PROGRAM_POINT_SIZE 0x8642
#endif

#define GLSL_COMMON \
    "uniform mat4 u_mv, u_proj, u_tm; uniform mat3 u_nrm;\n" \
    "uniform vec4 u_lpos[5], u_ldif[5], u_lamb[5], u_lmamb;\n" \
    "uniform vec3 u_latt[5]; uniform float u_lon[5];\n" \
    "uniform vec4 u_mamb, u_mdif, u_mspec, u_memis; uniform float u_shin;\n" \
    "uniform vec4 u_fogc, u_fog;\n" \
    "uniform vec4 u_f0, u_f1;\n" \
    "uniform vec4 u_planeS, u_planeT, u_color;\n"
#ifdef GLES
#define GLSL_VERSION "#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D;\n"
#else
#define GLSL_VERSION "#version 330 core\n"
#endif
#define VS_HEAD GLSL_VERSION "#define attribute in\n#define varying out\n#define tex2D texture\n" GLSL_COMMON "#define MVP(e) (u_proj * (e))\n" "attribute vec3 a_pos, a_nrm, a_tc; attribute vec4 a_col;\n"
#if defined(GLES) && defined(QUEST)
/* two views drawn at once: u_pd[view] = projection * the eye's shift from the first eye, set by gfx.c */
#define VS_HEAD_MV "#version 300 es\n#extension GL_OVR_multiview2 : require\nprecision highp float; precision highp int; precision highp sampler2D;\n" \
    "layout(num_views = 2) in;\n#define attribute in\n#define varying out\n#define tex2D texture\n" GLSL_COMMON \
    "uniform mat4 u_pd[2];\n#define MVP(e) (u_pd[gl_ViewID_OVR] * (e))\n" "attribute vec3 a_pos, a_nrm, a_tc; attribute vec4 a_col;\n"
#endif
#define FS_HEAD GLSL_VERSION "#define varying in\n#define tex2D texture\nout vec4 gfx_FragColor;\n" GLSL_COMMON

static SDL_Window *window;
static GLuint vboImm, vboIdx, curProg;
static RState applied;

static void glPre(int samples) {
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);                   /* SDL asks for 16 by default: shadows and footprints (1-3 cm over the ground) sink into it on Windows */
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);                    /* the stereo HUD panel is copied from the screen with its alpha */
#ifdef GLES
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);        /* core profile: what Metal-backed macOS, ANGLE and drivers all offer */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);
}
static void glVsync(int on) { SDL_GL_SetSwapInterval(on); }

static int glInit(SDL_Window *win) {
    window = win;
    if (!SDL_GL_CreateContext(win)) { fprintf(stderr, "gl: %s\n", SDL_GetError()); return 0; }
#ifdef _WIN32
    if (!glWinLoad()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DARK FOREST", "OpenGL 3.3 driver required", NULL);
        return 0;
    }
#endif
    glGenBuffers(1, &vboImm);
#ifndef GLES
    glEnable(GL_PROGRAM_POINT_SIZE);             /* ES always takes gl_PointSize */
#endif
    GLuint vao;                                  /* core profile: attributes need a vertex array object */
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    memset(&applied, 0, sizeof(applied));
    applied.depthMask = GL_TRUE; applied.bsrc = GL_ONE; applied.bdst = GL_ZERO;   /* GL defaults */
    applied.vp[2] = applied.vp[3] = -1;
    return 1;
}
static void glFrameBegin(void) {}
static void glPresent(void) {
    if (getenv("FOREST_GLERR")) for (GLenum e; (e = glGetError()) != GL_NO_ERROR;) fprintf(stderr, "GL error 0x%x\n", e);   /* debug: any API misuse shows here */
    SDL_GL_SwapWindow(window);
}

static GLuint compile(GLenum type, const char *head, const char *src, const char *name) {
    const char *parts[2] = {head, src};
    GLuint s = glCreateShader(type);
    glShaderSource(s, 2, parts, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "shader %s (%s): %s\n", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
static GLuint glProgram(const char *name, const char *vs, const char *fs) {
    GLuint v = compile(GL_VERTEX_SHADER, VS_HEAD, vs, name), f = compile(GL_FRAGMENT_SHADER, FS_HEAD, fs, name);
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_nrm");
    glBindAttribLocation(p, 2, "a_col");
    glBindAttribLocation(p, 3, "a_tc");
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "shader %s (link): %s\n", name, log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}
#if defined(GLES) && defined(QUEST)
/* the multiview twin of a program. The drivers number the uniforms as they please and u_pd shifts them, so the game's
 * locations (made for the normal program) are translated through `map` when the twin is the one in use */
static GLuint glProgramMV(GLuint normal, const char *name, const char *vs, const char *fs, GLint *map, int mapN) {
    if (!SDL_GL_ExtensionSupported("GL_OVR_multiview2")) return 0;
    GLuint v = compile(GL_VERTEX_SHADER, VS_HEAD_MV, vs, name), f = compile(GL_FRAGMENT_SHADER, FS_HEAD, fs, name);
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos"); glBindAttribLocation(p, 1, "a_nrm"); glBindAttribLocation(p, 2, "a_col"); glBindAttribLocation(p, 3, "a_tc");
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0, n = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(p); return 0; }
    for (int i = 0; i < mapN; i++) map[i] = -1;
    glGetProgramiv(normal, GL_ACTIVE_UNIFORMS, &n);
    for (GLint i = 0; i < n; i++) {
        char nm[96]; GLsizei len; GLint sz; GLenum ty;
        glGetActiveUniform(normal, (GLuint)i, sizeof(nm), &len, &sz, &ty, nm);
        char *br = strchr(nm, '[');
        if (br) *br = 0;                                          /* an array: its first element carries the others */
        GLint a = glGetUniformLocation(normal, nm), b = glGetUniformLocation(p, nm);
        if (a < 0 || b < 0) continue;
        for (GLint k = 0; k < sz; k++) if (a + k < mapN) map[a + k] = b + k;
    }
    return p;
}
#endif
static void glUse(GLuint p) { curProg = p; glUseProgram(p); }
static GLint glULoc(GLuint p, const char *n) { return glGetUniformLocation(p, n); }
static void glUni(GLint l, int kind, int n, const float *v) {
    switch (kind) {
    case UK_F1: glUniform1fv(l, n, v); break;
    case UK_F2: glUniform2fv(l, n, v); break;
    case UK_F3: glUniform3fv(l, n, v); break;
    case UK_F4: glUniform4fv(l, n, v); break;
    case UK_M3: glUniformMatrix3fv(l, n, GL_FALSE, v); break;
    case UK_M4: glUniformMatrix4fv(l, n, GL_FALSE, v); break;
    case UK_I1: glUniform1i(l, *(const int *)v); break;
    }
}

/* make the real state equal to what the game asked for */
static void cap(GLenum c, int on) { if (on) glEnable(c); else glDisable(c); }
static void apply(const RState *r) {
    if (r->depth != applied.depth) cap(GL_DEPTH_TEST, r->depth);
    if (r->cull != applied.cull) cap(GL_CULL_FACE, r->cull);
    if (r->blend != applied.blend) cap(GL_BLEND, r->blend);
    if (r->polyOff != applied.polyOff) cap(GL_POLYGON_OFFSET_FILL, r->polyOff);
    if (r->depthMask != applied.depthMask) glDepthMask(r->depthMask);
    if (r->bsrc != applied.bsrc || r->bdst != applied.bdst) glBlendFunc(r->bsrc, r->bdst);
    if (memcmp(r->vp, applied.vp, sizeof(r->vp))) glViewport(r->vp[0], r->vp[1], r->vp[2], r->vp[3]);
    if (r->polyF != applied.polyF || r->polyU != applied.polyU) glPolygonOffset(r->polyF, r->polyU);
    applied = *r;
}

static void attribs(void) {                      /* the buffer bound to GL_ARRAY_BUFFER holds Vtx */
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, p));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, n));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, c));
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)offsetof(Vtx, t));
}
static void arraysOn(void)  { for (int i = 0; i < 4; i++) glEnableVertexAttribArray(i); }
static void arraysOff(void) { for (int i = 0; i < 4; i++) glDisableVertexAttribArray(i); }

static void glStream(const Vtx *v, int n, GLenum mode, const RState *rs) {
    apply(rs);
    glBindBuffer(GL_ARRAY_BUFFER, vboImm);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(Vtx), v, GL_STREAM_DRAW);
    attribs(); arraysOn();
    glDrawArrays(mode, 0, n);
    arraysOff();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
static GLuint glMeshBuild(const Vtx *v, int n) {
    GLuint b;
    glGenBuffers(1, &b);
    glBindBuffer(GL_ARRAY_BUFFER, b);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(Vtx), v, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return b;
}
static void glMeshDraw(GLuint h, int first, int count, const RState *rs) {
    apply(rs);
    glBindBuffer(GL_ARRAY_BUFFER, h);
    attribs(); arraysOn();
    glDrawArrays(GL_TRIANGLES, first, count);
    arraysOff();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
static void glMeshFree(GLuint h) { glDeleteBuffers(1, &h); }
static void glArrays(const Vtx *v, int n) {
    glBindBuffer(GL_ARRAY_BUFFER, vboImm);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(Vtx), v, GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
static void glElements(const unsigned *idx, int n, const RState *rs) {
    apply(rs);
    if (!vboIdx) glGenBuffers(1, &vboIdx);
    glBindBuffer(GL_ARRAY_BUFFER, vboImm);
    attribs(); arraysOn();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vboIdx);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)n * sizeof(unsigned), idx, GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_INT, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    arraysOff();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

static void glClr(GLbitfield mask, const float *c, const RState *rs) {
    apply(rs);
    if (mask & GL_COLOR_BUFFER_BIT) glClearColor(c[0], c[1], c[2], c[3]);
    glClear(mask);
}
static void glRead(int w, int h, void *px) {
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
}

static GLuint glTexNew(void) { GLuint t; glGenTextures(1, &t); return t; }
static void glActiveTex(int u) { glActiveTexture(GL_TEXTURE0 + u); }
static void glTexBindF(GLuint t) { glBindTexture(GL_TEXTURE_2D, t); }
static void glTexImg(GLuint t, int level, int w, int h, GLenum ifmt, GLenum fmt, GLenum type, const void *px) {
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, level, (GLint)ifmt, w, h, 0, fmt, type, px);
}
static void glTexPar(GLuint t, GLenum p, float v) { glBindTexture(GL_TEXTURE_2D, t); glTexParameterf(GL_TEXTURE_2D, p, v); }
static void glTexMipF(GLuint t) { glBindTexture(GL_TEXTURE_2D, t); glGenerateMipmap(GL_TEXTURE_2D); }
static void glTexCp(GLuint t, int xo, int yo, int x, int y, int w, int h) {
    glBindTexture(GL_TEXTURE_2D, t);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, xo, yo, x, y, w, h);
}
static void glPixStore(GLenum p, int v) { glPixelStorei(p, v); }

const GfxBE gfxGL = {
    .name = "opengl", .windowFlags = SDL_WINDOW_OPENGL, .preWindow = glPre, .clip01 = 0, .vsync = glVsync,
    .init = glInit, .frameBegin = glFrameBegin, .present = glPresent,
    .program = glProgram,
#if defined(GLES) && defined(QUEST)
    .programMV = glProgramMV,
#endif
    .use = glUse, .uloc = glULoc, .uni = glUni,
    .stream = glStream, .meshBuild = glMeshBuild, .meshDraw = glMeshDraw, .meshFree = glMeshFree, .arrays = glArrays, .elements = glElements,
    .clear = glClr, .readPixels = glRead,
    .texNew = glTexNew, .activeTex = glActiveTex, .texBind = glTexBindF, .texImage = glTexImg,
    .texParam = glTexPar, .texMip = glTexMipF, .texCopy = glTexCp, .pixelStore = glPixStore,
};
