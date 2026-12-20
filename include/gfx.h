/* GFX — the one place that talks to the graphics API.
 *
 * The game draws with a small immediate-style API (matrix stack, current
 * color/normal/texcoord, Begin/End, lights, fog, materials) and with baked
 * meshes. gfx.c turns it into vertex buffers and shaders; nothing outside
 * gfx.c and shader.c issues draw calls or touches fixed-function state.
 * Textures, blending, depth, viewport and framebuffer calls go straight to
 * OpenGL: they exist unchanged in every modern API.
 */
#ifndef GFX_H
#define GFX_H

/* tokens of the old fixed pipeline that gfx.h still speaks (core headers do not define them) */
#ifndef GL_LIGHTING
#define GL_LIGHTING 0x0B50
#endif
#ifndef GL_FOG
#define GL_FOG 0x0B60
#endif
#ifndef GL_ALPHA_TEST
#define GL_ALPHA_TEST 0x0BC0
#endif
#ifndef GL_COLOR_MATERIAL
#define GL_COLOR_MATERIAL 0x0B57
#endif
#ifndef GL_TEXTURE_GEN_S
#define GL_TEXTURE_GEN_S 0x0C60
#endif
#ifndef GL_TEXTURE_GEN_T
#define GL_TEXTURE_GEN_T 0x0C61
#endif
#ifndef GL_NORMALIZE
#define GL_NORMALIZE 0x0BA1
#endif
#ifndef GL_LIGHT0
#define GL_LIGHT0 0x4000
#endif
#ifndef GL_LIGHT1
#define GL_LIGHT1 (GL_LIGHT0 + 1)
#endif
#ifndef GL_LIGHT2
#define GL_LIGHT2 (GL_LIGHT0 + 2)
#endif
#ifndef GL_LIGHT3
#define GL_LIGHT3 (GL_LIGHT0 + 3)
#endif
#ifndef GL_LIGHT4
#define GL_LIGHT4 (GL_LIGHT0 + 4)
#endif
#ifndef GL_QUADS
#define GL_QUADS 7
#endif
#ifndef GL_QUAD_STRIP
#define GL_QUAD_STRIP 8
#endif
#ifndef GL_POSITION
#define GL_POSITION 0x1203
#endif
#ifndef GL_AMBIENT
#define GL_AMBIENT 0x1200
#endif
#ifndef GL_DIFFUSE
#define GL_DIFFUSE 0x1201
#endif
#ifndef GL_SPECULAR
#define GL_SPECULAR 0x1202
#endif
#ifndef GL_EMISSION
#define GL_EMISSION 0x1600
#endif
#ifndef GL_SHININESS
#define GL_SHININESS 0x1601
#endif
#ifndef GL_AMBIENT_AND_DIFFUSE
#define GL_AMBIENT_AND_DIFFUSE 0x1602
#endif
#ifndef GL_CONSTANT_ATTENUATION
#define GL_CONSTANT_ATTENUATION 0x1207
#endif
#ifndef GL_LINEAR_ATTENUATION
#define GL_LINEAR_ATTENUATION 0x1208
#endif
#ifndef GL_QUADRATIC_ATTENUATION
#define GL_QUADRATIC_ATTENUATION 0x1209
#endif
#ifndef GL_LIGHT_MODEL_AMBIENT
#define GL_LIGHT_MODEL_AMBIENT 0x0B53
#endif
#ifndef GL_LIGHT_MODEL_TWO_SIDE
#define GL_LIGHT_MODEL_TWO_SIDE 0x0B52
#endif
#ifndef GL_FOG_COLOR
#define GL_FOG_COLOR 0x0B66
#endif
#ifndef GL_FOG_START
#define GL_FOG_START 0x0B63
#endif
#ifndef GL_FOG_END
#define GL_FOG_END 0x0B64
#endif
#ifndef GL_MODELVIEW
#define GL_MODELVIEW 0x1700
#endif
#ifndef GL_PROJECTION
#define GL_PROJECTION 0x1701
#endif
#ifndef GL_TEXTURE
#define GL_TEXTURE 0x1702
#endif
#ifndef GL_MODELVIEW_MATRIX
#define GL_MODELVIEW_MATRIX 0x0BA6
#endif
#ifndef GL_PROJECTION_MATRIX
#define GL_PROJECTION_MATRIX 0x0BA7
#endif
#ifndef GL_CURRENT_COLOR
#define GL_CURRENT_COLOR 0x0B00
#endif
#ifndef GL_FLAT
#define GL_FLAT 0x1D00
#endif
#ifndef GL_SMOOTH
#define GL_SMOOTH 0x1D01
#endif

void gfxInit(void);
void gfxVsync(int on);
int gfxSelect(const char *name);                   /* "opengl" or "gpu", before the window exists */
SDL_WindowFlags gfxWindowFlags(void);
void gfxPreWindow(int samples);
void gfxPresent(void);                             /* end of frame */
void gfxFrameBegin(void);
void gfxWarmTexture(GLuint t);                     /* draws with it once on a pixel: the driver copies it to the GPU now */
void gfxWarmMeshes(void);                          /* the same for every baked mesh */
void gfxWarmup(void);                              /* once, with every program registered: builds the driver's pipeline states up front */
void gfxEnable(GLenum cap);                        /* lighting, fog, tex2d, alpha test, light N, texgen: shim state; the rest: GL */
void gfxDisable(GLenum cap);
int  gfxIsEnabled(GLenum cap);

void gfxSaveState(void);                           /* push/pop of the switches a pass toggles (flags, depth, cull, blend, viewport) */
void gfxRestoreState(void);

/* matrices (GL_MODELVIEW, GL_PROJECTION, GL_TEXTURE) */
void gfxMatrixMode(GLenum m);
void gfxPushMatrix(void);
void gfxPopMatrix(void);
void gfxLoadIdentity(void);
void gfxLoadMatrixf(const float *m);
void gfxMultMatrixf(const float *m);
void gfxTranslatef(float x, float y, float z);
void gfxRotatef(float deg, float x, float y, float z);
void gfxScalef(float x, float y, float z);
void gfxOrtho(double l, double r, double b, double t, double n, double f);
void gfxFrustum(double l, double r, double b, double t, double n, double f);
void gfxGetFloatv(GLenum what, float *out);        /* CURRENT_COLOR, MODELVIEW/PROJECTION_MATRIX, FOG_COLOR */

/* immediate geometry */
void gfxBegin(GLenum mode);
void gfxEnd(void);
void gfxColor3f(float r, float g, float b);
void gfxColor4f(float r, float g, float b, float a);
void gfxColor3fv(const float *c);
void gfxColor4fv(const float *c);
void gfxNormal3f(float x, float y, float z);
void gfxNormal3fv(const float *n);
void gfxTexCoord2f(float s, float t);
void gfxTexCoord2fv(const float *t);
void gfxTexCoord3f(float s, float t, float p);
void gfxVertex2f(float x, float y);
void gfxVertex3f(float x, float y, float z);
void gfxVertex3fv(const float *v);
void gfxRectf(float x0, float y0, float x1, float y1);

/* lighting, fog, materials, texturing */
void gfxShadeModel(GLenum m);
void gfxMaterialfv(GLenum face, GLenum pname, const float *v);
void gfxMaterialf(GLenum face, GLenum pname, float v);
void gfxLightfv(GLenum light, GLenum pname, const float *v);
void gfxLightf(GLenum light, GLenum pname, float v);
void gfxLightModelfv(GLenum pname, const float *v);
void gfxFogfv(GLenum pname, const float *v);
void gfxFogf(GLenum pname, float v);
void gfxAlphaGreater(float ref);
void gfxTexGenPlanes(const float *s, const float *t);   /* object-linear planes, used while GL_TEXTURE_GEN_S/T are enabled */
void gfxPointSize(float px);
void gfxLineWidth(float px);                             /* any width: lines are drawn as screen-space quads */
void gfxBindTexture(GLenum target, GLuint tex);          /* also recorded inside a mesh */

/* baked meshes (what display lists were): record once, draw many times */
GLuint gfxMeshNew(void);
void gfxMeshBegin(GLuint id);
void gfxMeshEnd(void);
void gfxMeshDraw(GLuint id);                             /* also nests inside a mesh being recorded */
void gfxMeshFree(GLuint id);

/* indexed arrays: upload the vertex arrays once, then draw index ranges (the color is the current one at each draw) */
void gfxArrays(const float *pos, const float *nrm, const float *tc, int nv);   /* tc may be NULL: 2 floats per vertex */
void gfxDrawElements(const unsigned *idx, int n);                              /* triangles */
void gfxArraysEnd(void);

/* state, textures and framebuffer: thin on purpose, same arguments as the GL calls they were */
void gfxBlendFunc(GLenum src, GLenum dst);
void gfxDepthMask(GLboolean on);
void gfxViewport(GLint x, GLint y, GLsizei w, GLsizei h);
void gfxGetViewport(GLint *vp);
void gfxClear(GLbitfield mask);
void gfxClearColor(float r, float g, float b, float a);
void gfxReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void *px);
void gfxPolygonOffset(float factor, float units);
void gfxActiveTexture(GLenum unit);
void gfxGenTextures(GLsizei n, GLuint *ids);
void gfxTexParameteri(GLenum target, GLenum pname, GLint v);        /* on the texture bound now */
void gfxTexParameterf(GLenum target, GLenum pname, float v);
void gfxTexImage2D(GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const void *px);
void gfxCopyTexSubImage2D(GLenum target, GLint level, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h);   /* screen -> bound texture */
void gfxGenerateMipmap(GLenum target);
void gfxPixelStorei(GLenum pname, GLint v);

int gfxGpuOk(void);                              /* the GPU backend can run on this machine */
int gfxAttach(SDL_Window *win);                    /* after the window exists */

/* uniforms of the game's own programs (the program must be the one in use) */
GLint gfxUniformLoc(GLuint prog, const char *name);
void gfxUniform1f(GLint l, float a);
void gfxUniform1i(GLint l, int a);
void gfxUniform2f(GLint l, float a, float b);
void gfxUniform3f(GLint l, float a, float b, float c);
void gfxUniform4f(GLint l, float a, float b, float c, float d);
void gfxUniformMatrix4fv(GLint l, GLsizei n, GLboolean transpose, const float *m);

/* programs: source gets the standard prelude (attributes a_pos, a_nrm, a_col, a_tc and the
 * u_* uniforms below); the game state feeds the uniforms at each draw */
GLuint gfxProgram(const char *name, const char *vs, const char *fs);
extern int gfxMvWanted;                            /* before the programs are made: also build the two-view twins (the headset build) */
int gfxMultiviewOk(void);                          /* every program has its twin */
void gfxMultiview(int on, const float tan[2][4], const float *d1);   /* on: drawing is for two views; tan[v] = l, r, b, t tangents; d1 = eye 1's shift from eye 0 */
void gfxMultiviewHold(int hold);                   /* 1: draw one view for a while (a pass into its own texture), 0: back to two */
void gfxUseProgram(GLuint p);
#endif
