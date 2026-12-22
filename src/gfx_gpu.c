/* GFX backend: SDL3 GPU — Metal on macOS, Vulkan elsewhere (D3D12 once DXIL is built, see tools/build_shaders.py).
 *
 * The game draws immediately; a GPU API wants passes and finished buffers. So draws are recorded here
 * (state snapshot + data in per-frame arenas) and replayed at the end of the frame: upload the arenas,
 * then one render pass per stretch between "framebuffer" operations (clear, copy to texture).
 *
 * The "screen" is an RGBA8 texture plus a depth texture, as large as the window; present() blits it to the
 * swapchain. Conventions kept from the OpenGL side so the game does not notice: viewport and copy rectangles
 * have their origin bottom-left, and textures filled from the screen are stored bottom-row-first (the blit
 * flips them), so sampling them with the same texcoords just works. */
#include "gfx_int.h"
#include <math.h>
#include <stddef.h>

#define MAXTEX 256
#define MAXPIPE 1024            /* the warm-up alone fills ~190; once full, every draw would create (and leak) a pipeline */
#define MAXMESH 4096
#define MAXPROG 16
#define MAXENT 64

typedef struct { int off[2]; int stride[2]; int n; int sampler; } Ent;   /* where a named uniform lives (vertex, fragment) */
typedef struct {
    char name[24];
    SDL_GPUShader *sh[2];
    Uint32 blockSize[2], nsamp[2];
    char sampNames[2][4][16];
    int nent;
    char entName[MAXENT][20];
    Ent ent[MAXENT];
    Uint8 block[2][4096];
    int dirty[2], lastOff[2];
    int unit[2][4];                       /* texture unit each sampler reads */
} Prog;

typedef struct {
    SDL_GPUTexture *t;
    int w, h, levels;
    SDL_GPUTextureFormat fmt;
    GLenum minF, magF, wrapS, wrapT;
    float aniso, bias;
    int mips, target;
} Tex;

typedef struct { SDL_GPUBuffer *b; } Mesh;

enum { OP_DRAW, OP_ELEMS, OP_CLEAR, OP_COPY };
typedef struct {
    int type;
    /* draw */
    int prog, topo;
    RState rs;
    int mesh;                              /* 0: the stream arena */
    Uint32 vbOff, first, count, ibOff;
    int uoff[2], usize[2];
    int tex[2][4];
    /* clear */
    GLbitfield mask; float rgba[4];
    /* copy */
    int ctex, xo, yo, x, y, w, h;
} Op;

typedef struct { Uint8 *p; size_t n, cap; } Arena;

static SDL_Window *window;
static SDL_GPUDevice *dev;
static SDL_GPUShaderFormat fmtUsed;
static SDL_GPUTexture *screenTex, *depthTex;
static int scrW, scrH;
static Prog progs[MAXPROG + 1];
static int nprog, curProg;
static Tex texs[MAXTEX + 1];
static int ntex, curTex[8], activeUnit;
static Mesh meshes[MAXMESH + 1];
static int nmesh;
static Op *ops;
static int nops, capOps;
static Arena vtxA, idxA, uniA;
static size_t arrOff;
static int presentVsync = 1;
static SDL_GPUTexture *whiteTex;

struct PipeKey { int prog, topo, depth, depthW, cull, blend, polyOff, bsrc, bdst; };
static struct { struct PipeKey k; SDL_GPUGraphicsPipeline *p; } pipes[MAXPIPE];
static int npipes;

static void *arenaAdd(Arena *a, const void *src, size_t n) {
    if (a->n + n > a->cap) {
        a->cap = (a->n + n) * 2 + 65536;
        a->p = realloc(a->p, a->cap);
        if (!a->p) { fprintf(stderr, "gfx: out of memory\n"); exit(1); }
    }
    void *d = a->p + a->n;
    if (src) memcpy(d, src, n); else memset(d, 0, n);
    a->n += n;
    return d;
}

static Op *newOp(int type) {
    if (nops == capOps) { capOps = capOps * 2 + 1024; ops = realloc(ops, (size_t)capOps * sizeof(Op)); }
    Op *o = &ops[nops++];
    memset(o, 0, sizeof(*o));
    o->type = type;
    return o;
}

/* ---- device ---- */
static void gpuPre(int samples) { (void)samples; }
static SDL_GPUShaderFormat gpuWant(void) {
    /* Direct3D 12 only if the .dxil files are there (tools/build_shaders.py needs dxc for them): else Vulkan */
    SDL_GPUShaderFormat want = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL;
    SDL_IOStream *probe = SDL_IOFromFile("assets/shaders/uber.vert.dxil", "rb");
    if (probe) { SDL_CloseIO(probe); want |= SDL_GPU_SHADERFORMAT_DXIL; }
    return want;
}
/* can the GPU backend run here? A device is made and dropped: Direct3D 12 may start and still refuse DXIL (Parallels) */
/* the GPU device is a CPU rasterizer (llvmpipe, lavapipe, SwiftShader...): a few fps, OpenGL is faster. Needs SDL 3.4 for the name. */
static int gpuSoftware(SDL_GPUDevice *d) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    const char *n = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(d), SDL_PROP_GPU_DEVICE_NAME_STRING, "");
    static const char *soft[] = {"llvmpipe", "lavapipe", "swiftshader", "softpipe", "software", "cpu"};
    char low[128];
    int i = 0;
    for (; n[i] && i < 127; i++) low[i] = (n[i] >= 'A' && n[i] <= 'Z') ? n[i] + 32 : n[i];
    low[i] = 0;
    for (size_t k = 0; k < sizeof soft / sizeof *soft; k++)
        if (strstr(low, soft[k])) return 1;
#else
    (void)d;
#endif
    return 0;
}
int gfxGpuOk(void) {
    static int ok = -1;
    if (ok < 0) {
        SDL_GPUDevice *d = SDL_CreateGPUDevice(gpuWant(), false, NULL);
        SDL_GPUShaderFormat h = d ? SDL_GetGPUShaderFormats(d) : 0;
        ok = d && !(!strcmp(SDL_GetGPUDeviceDriver(d), "direct3d12") && !(h & SDL_GPU_SHADERFORMAT_DXIL)) && !gpuSoftware(d);
        if (d) SDL_DestroyGPUDevice(d);
    }
    return ok;
}
static int gpuInit(SDL_Window *win) {
    window = win;
    SDL_GPUShaderFormat want = gpuWant();
    dev = SDL_CreateGPUDevice(want, false, NULL);
    if (!dev) { fprintf(stderr, "gpu: %s\n", SDL_GetError()); return 0; }
    if (!SDL_ClaimWindowForGPUDevice(dev, win)) { fprintf(stderr, "gpu: %s\n", SDL_GetError()); return 0; }
    SDL_GPUShaderFormat have = SDL_GetGPUShaderFormats(dev);
    fmtUsed = (have & SDL_GPU_SHADERFORMAT_MSL) ? SDL_GPU_SHADERFORMAT_MSL :
              (have & SDL_GPU_SHADERFORMAT_DXIL) ? SDL_GPU_SHADERFORMAT_DXIL : SDL_GPU_SHADERFORMAT_SPIRV;
    fprintf(stderr, "gpu: %s, shaders %s\n", SDL_GetGPUDeviceDriver(dev),
            fmtUsed == SDL_GPU_SHADERFORMAT_MSL ? "MSL" : fmtUsed == SDL_GPU_SHADERFORMAT_DXIL ? "DXIL" : "SPIR-V");
#if SDL_VERSION_ATLEAST(3, 4, 0)
    fprintf(stderr, "gpu: device %s\n", SDL_GetStringProperty(SDL_GetGPUDeviceProperties(dev), SDL_PROP_GPU_DEVICE_NAME_STRING, "?"));
#endif
    if (gpuSoftware(dev)) { fprintf(stderr, "gpu: software rasterizer (CPU): pick OpenGL\n"); return 0; }
    fprintf(stderr, "gpu: formats asked 0x%x, device accepts 0x%x\n", (unsigned)want, (unsigned)have);
    if (!strcmp(SDL_GetGPUDeviceDriver(dev), "direct3d12") && fmtUsed != SDL_GPU_SHADERFORMAT_DXIL) {   /* SPIR-V cannot run there: every pipeline would fail */
        fprintf(stderr, "gpu: Direct3D 12 without DXIL shaders: pick OpenGL\n");
        return 0;
    }
    SDL_SetGPUSwapchainParameters(dev, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    return 1;
}
static void gpuVsync(int on) {
    presentVsync = on;
    if (!dev) return;
    SDL_GPUPresentMode m = on ? SDL_GPU_PRESENTMODE_VSYNC : SDL_GPU_PRESENTMODE_IMMEDIATE;
    if (!SDL_WindowSupportsGPUPresentMode(dev, window, m)) m = SDL_GPU_PRESENTMODE_VSYNC;
    SDL_SetGPUSwapchainParameters(dev, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, m);
}

static SDL_GPUTexture *mkTex(SDL_GPUTextureFormat f, int w, int h, int levels, SDL_GPUTextureUsageFlags usage) {
    SDL_GPUTextureCreateInfo ti = {0};
    ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = f; ti.usage = usage;
    ti.width = (Uint32)w; ti.height = (Uint32)h; ti.layer_count_or_depth = 1; ti.num_levels = (Uint32)levels;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *t = SDL_CreateGPUTexture(dev, &ti);
    if (!t) fprintf(stderr, "gpu: texture %dx%d: %s\n", w, h, SDL_GetError());
    return t;
}

static void ensureTargets(void) {
    int w, h;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (screenTex && w == scrW && h == scrH) return;
    if (screenTex) { SDL_ReleaseGPUTexture(dev, screenTex); SDL_ReleaseGPUTexture(dev, depthTex); }
    scrW = w; scrH = h;
    screenTex = mkTex(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, w, h, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    depthTex = mkTex(SDL_GPU_TEXTUREFORMAT_D32_FLOAT, w, h, 1, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
}

/* one-off GPU work outside the frame (uploads): its own command buffer, submitted at once */
static SDL_GPUCommandBuffer *uploadCmd;
static void uploadFlush(void) { if (uploadCmd) { SDL_SubmitGPUCommandBuffer(uploadCmd); uploadCmd = NULL; } }
static SDL_GPUCopyPass *beginCopy(void) {
    uploadCmd = SDL_AcquireGPUCommandBuffer(dev);
    return SDL_BeginGPUCopyPass(uploadCmd);
}

static SDL_GPUBuffer *uploadBuffer(const void *data, Uint32 n, SDL_GPUBufferUsageFlags usage) {
    SDL_GPUBufferCreateInfo bi = {0};
    bi.usage = usage; bi.size = n;
    SDL_GPUBuffer *b = SDL_CreateGPUBuffer(dev, &bi);
    SDL_GPUTransferBufferCreateInfo ti = {0};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD; ti.size = n;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &ti);
    void *m = SDL_MapGPUTransferBuffer(dev, tb, false);
    memcpy(m, data, n);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUCopyPass *cp = beginCopy();
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {b, 0, n};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    uploadFlush();
    SDL_ReleaseGPUTransferBuffer(dev, tb);
    return b;
}

/* ---- programs ---- */
static char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = len > 0 ? malloc((size_t)len + 1) : NULL;
    if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[len] = 0; *n = (size_t)len; }
    return b;
}

/* tiny JSON reader for tools/build_shaders.py output: finds "key": number after a given marker */
static const char *jfind(const char *p, const char *key) {
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    return strstr(p, pat);
}
static double jnum(const char *p, const char *key, double dflt) {
    const char *k = jfind(p, key);
    if (!k) return dflt;
    k = strchr(k, ':');
    return k ? atof(k + 1) : dflt;
}

static int entFor(Prog *p, const char *name) {
    for (int i = 0; i < p->nent; i++) if (!strcmp(p->entName[i], name)) return i;
    if (p->nent >= MAXENT) return -1;
    int i = p->nent++;
    snprintf(p->entName[i], sizeof(p->entName[i]), "%s", name);
    p->ent[i].off[0] = p->ent[i].off[1] = -1;
    p->ent[i].sampler = -1;
    p->ent[i].n = 1;
    return i;
}

static GLuint gpuProgram(const char *name, const char *vs, const char *fs) {
    (void)vs; (void)fs;
    if (nprog >= MAXPROG) return 0;
    Prog *p = &progs[++nprog];
    memset(p, 0, sizeof(*p));
    snprintf(p->name, sizeof(p->name), "%s", name);
    char path[128];
    size_t n;
    snprintf(path, sizeof(path), "assets/shaders/%s.json", name);
    char *js = slurp(path, &n);
    if (!js) { fprintf(stderr, "gpu: missing %s (run tools/build_shaders.py)\n", path); nprog--; return 0; }
    static const char *ST[2] = {"vert", "frag"}, *SK[2] = {"vert", "frag"};
    (void)SK;
    for (int s = 0; s < 2; s++) {
        snprintf(path, sizeof(path), "assets/shaders/%s.%s.%s", name, ST[s], fmtUsed == SDL_GPU_SHADERFORMAT_MSL ? "msl" : fmtUsed == SDL_GPU_SHADERFORMAT_DXIL ? "dxil" : "spv");
        size_t cn;
        char *code = slurp(path, &cn);
        if (!code) { fprintf(stderr, "gpu: missing %s\n", path); free(js); nprog--; return 0; }
        /* the json has "vert": {...} then "frag": {...} */
        const char *sec = strstr(js, s == 0 ? "\"vert\"" : "\"frag\"");
        const char *end = s == 0 ? strstr(js, "\"frag\"") : js + n;
        p->blockSize[s] = (Uint32)jnum(sec, "size", 0);
        /* members: "name": { "off": N, "type": ..., "stride": N, "n": N } */
        const char *mem = jfind(sec, "members");
        const char *q = mem ? strchr(mem, '{') : NULL;   /* just before the first member name */
        while (mem && (q = strchr(q + 1, '"')) && q < end) {
            const char *e = strchr(q + 1, '"');
            if (!e) break;
            char key[32];
            size_t kl = (size_t)(e - q - 1);
            if (kl >= sizeof(key)) break;
            memcpy(key, q + 1, kl); key[kl] = 0;
            q = e;
            if (!strcmp(key, "samplers")) break;
            const char *brace = strchr(q, '{');
            const char *colon = strchr(q, ':');
            if (!brace || !colon || colon > brace) continue;          /* a string value, not a member object */
            if (!jfind(brace, "off") || jfind(brace, "off") > strchr(brace, '}')) continue;
            int ei = entFor(p, key);
            if (ei >= 0) {
                p->ent[ei].off[s] = (int)jnum(brace, "off", 0);
                p->ent[ei].stride[s] = (int)jnum(brace, "stride", 0);
                p->ent[ei].n = (int)jnum(brace, "n", 1);
            }
            q = strchr(brace, '}');
            if (!q) break;
        }
        /* samplers: ["tex", "hTex"] */
        const char *sa = jfind(sec, "samplers");
        if (sa && sa < end) {
            sa = strchr(sa, '[');
            const char *se = sa ? strchr(sa, ']') : NULL;
            int k = 0;
            while (sa && se && k < 4) {
                const char *a = strchr(sa + 1, '"');
                if (!a || a > se) break;
                const char *b = strchr(a + 1, '"');
                size_t l = (size_t)(b - a - 1);
                if (l >= 16) l = 15;
                memcpy(p->sampNames[s][k], a + 1, l);
                int ei = entFor(p, p->sampNames[s][k]);
                if (ei >= 0) p->ent[ei].sampler = k + s * 4;
                p->unit[s][k] = k;
                k++;
                sa = b + 1;
            }
            p->nsamp[s] = (Uint32)k;
        }
        SDL_GPUShaderCreateInfo si = {0};
        si.code = (const Uint8 *)code; si.code_size = cn;
        si.entrypoint = fmtUsed == SDL_GPU_SHADERFORMAT_MSL ? "main0" : "main";
        si.format = fmtUsed;
        si.stage = s == 0 ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT;
        si.num_samplers = p->nsamp[s];
        si.num_uniform_buffers = p->blockSize[s] ? 1 : 0;
        p->sh[s] = SDL_CreateGPUShader(dev, &si);
        free(code);
        if (!p->sh[s]) { fprintf(stderr, "gpu: shader %s: %s\n", path, SDL_GetError()); free(js); nprog--; return 0; }
    }
    free(js);
    return (GLuint)nprog;
}
static void gpuUse(GLuint pr) { curProg = (int)pr; }
static GLint gpuULoc(GLuint pr, const char *name) {
    Prog *p = &progs[pr];
    for (int i = 0; i < p->nent; i++) if (!strcmp(p->entName[i], name) && (p->ent[i].off[0] >= 0 || p->ent[i].off[1] >= 0 || p->ent[i].sampler >= 0)) return i;
    return -1;
}
/* write v into a std140 block: arrays and columns are padded to 16 bytes */
static void gpuUni(GLint loc, int kind, int n, const float *v) {
    Prog *p = &progs[curProg];
    if (!curProg || loc < 0 || loc >= p->nent) return;
    Ent *e = &p->ent[loc];
    if (e->sampler >= 0) {                              /* a sampler: which texture unit it reads */
        int s = e->sampler / 4, k = e->sampler % 4;
        p->unit[s][k] = *(const int *)v;
        return;
    }
    for (int s = 0; s < 2; s++) {
        if (e->off[s] < 0) continue;
        Uint8 *dst = p->block[s] + e->off[s];
        int stride = e->stride[s] > 0 ? e->stride[s] : 16;
        if (kind == UK_I1) memcpy(dst, v, 4);
        else if (kind == UK_M4) memcpy(dst, v, 64 * (size_t)n);
        else if (kind == UK_M3) for (int c = 0; c < 3 * n; c++) memcpy(dst + c * 16, v + c * 3, 12);
        else if (n > 1 || e->n > 1) for (int i = 0; i < n; i++) memcpy(dst + i * stride, v + i * kind, (size_t)kind * 4);
        else memcpy(dst, v, (size_t)kind * 4);
        p->dirty[s] = 1;
    }
}

/* ---- textures ---- */
static GLuint gpuTexNew(void) {
    if (ntex >= MAXTEX) return 0;
    Tex *t = &texs[++ntex];
    memset(t, 0, sizeof(*t));
    t->minF = GL_NEAREST_MIPMAP_LINEAR; t->magF = GL_LINEAR; t->wrapS = t->wrapT = GL_REPEAT;
    return (GLuint)ntex;
}
static void gpuActiveTex(int u) { activeUnit = u & 7; }
static void gpuTexBind(GLuint t) { curTex[activeUnit] = (int)t; }

static void gpuTexImage(GLuint id, int level, int w, int h, GLenum ifmt, GLenum fmt, GLenum type, const void *px) {
    if (!id || id > (GLuint)ntex) return;
    Tex *t = &texs[id];
    int r16 = ifmt == GL_R16 || type == GL_UNSIGNED_SHORT;
    int rgb = fmt == GL_RGB;
    if (level == 0) {
        int mips = t->minF == GL_LINEAR_MIPMAP_LINEAR || t->minF == GL_LINEAR_MIPMAP_NEAREST || t->minF == GL_NEAREST_MIPMAP_LINEAR;
        t->mips = mips && px;
        int levels = 1;
        if (t->mips) { int m = w > h ? w : h; while (m > 1) { m >>= 1; levels++; } }
        if (t->t && (t->w != w || t->h != h)) { SDL_ReleaseGPUTexture(dev, t->t); t->t = NULL; }
        if (!t->t) {
            t->w = w; t->h = h; t->levels = levels;
            t->fmt = r16 ? SDL_GPU_TEXTUREFORMAT_R16_UNORM : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            t->t = mkTex(t->fmt, w, h, levels, SDL_GPU_TEXTUREUSAGE_SAMPLER | (t->mips || px == NULL ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0));
            t->target = px == NULL;
        }
    }
    if (!px || !t->t || level != 0) return;
    size_t bpp = r16 ? 2 : 4;
    size_t bytes = (size_t)w * h * bpp;
    SDL_GPUTransferBufferCreateInfo ti = {0};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD; ti.size = (Uint32)bytes;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &ti);
    Uint8 *m = SDL_MapGPUTransferBuffer(dev, tb, false);
    if (rgb) for (int i = 0; i < w * h; i++) { memcpy(m + i * 4, (const Uint8 *)px + i * 3, 3); m[i * 4 + 3] = 255; }
    else memcpy(m, px, bytes);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUCopyPass *cp = beginCopy();
    SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
    SDL_GPUTextureRegion dst = {0};
    dst.texture = t->t; dst.w = (Uint32)w; dst.h = (Uint32)h; dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    uploadFlush();
    SDL_ReleaseGPUTransferBuffer(dev, tb);
}
static void gpuTexParam(GLuint id, GLenum p, float v) {
    if (!id || id > (GLuint)ntex) return;
    Tex *t = &texs[id];
    switch (p) {
    case GL_TEXTURE_MIN_FILTER: t->minF = (GLenum)v; break;
    case GL_TEXTURE_MAG_FILTER: t->magF = (GLenum)v; break;
    case GL_TEXTURE_WRAP_S: t->wrapS = (GLenum)v; break;
    case GL_TEXTURE_WRAP_T: t->wrapT = (GLenum)v; break;
    case 0x84FE: t->aniso = v; break;
    case 0x8501: t->bias = v; break;
    default: break;
    }
}
static void gpuTexMip(GLuint id) {
    if (!id || id > (GLuint)ntex || !texs[id].t || texs[id].levels < 2) return;
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GenerateMipmapsForGPUTexture(c, texs[id].t);
    SDL_SubmitGPUCommandBuffer(c);
}
static void gpuTexCopy(GLuint id, int xo, int yo, int x, int y, int w, int h) {
    Op *o = newOp(OP_COPY);
    o->ctex = (int)id; o->xo = xo; o->yo = yo; o->x = x; o->y = y; o->w = w; o->h = h;
}
static void gpuPixelStore(GLenum p, int v) { (void)p; (void)v; }

static SDL_GPUSampler *samplerFor(const Tex *t) {
    static struct { GLenum a, b, c, d; float an, bi; SDL_GPUSampler *s; } cache[64];
    static int nc;
    for (int i = 0; i < nc; i++)
        if (cache[i].a == t->minF && cache[i].b == t->magF && cache[i].c == t->wrapS && cache[i].d == t->wrapT && cache[i].an == t->aniso && cache[i].bi == t->bias) return cache[i].s;
    SDL_GPUSamplerCreateInfo si = {0};
    si.min_filter = (t->minF == GL_NEAREST || t->minF == GL_NEAREST_MIPMAP_NEAREST || t->minF == GL_NEAREST_MIPMAP_LINEAR) ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
    si.mag_filter = t->magF == GL_NEAREST ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
    si.mipmap_mode = (t->minF == GL_LINEAR_MIPMAP_LINEAR || t->minF == GL_NEAREST_MIPMAP_LINEAR) ? SDL_GPU_SAMPLERMIPMAPMODE_LINEAR : SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    SDL_GPUSamplerAddressMode wu = t->wrapS == GL_REPEAT ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    SDL_GPUSamplerAddressMode wv = t->wrapT == GL_REPEAT ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    si.address_mode_u = wu; si.address_mode_v = wv; si.address_mode_w = wu;
    si.mip_lod_bias = t->bias;
    si.enable_anisotropy = t->aniso > 1; si.max_anisotropy = t->aniso > 1 ? t->aniso : 1;
    si.max_lod = 1000;
    SDL_GPUSampler *s = SDL_CreateGPUSampler(dev, &si);
    if (nc < 64) { cache[nc].a = t->minF; cache[nc].b = t->magF; cache[nc].c = t->wrapS; cache[nc].d = t->wrapT; cache[nc].an = t->aniso; cache[nc].bi = t->bias; cache[nc].s = s; nc++; }
    return s;
}

/* ---- geometry: recorded now, replayed at the end of the frame ---- */
static void snapshot(Op *o, int topo, const RState *rs) {
    Prog *p = &progs[curProg];
    o->prog = curProg; o->topo = topo; o->rs = *rs;
    for (int s = 0; s < 2; s++) {
        if (!p->blockSize[s]) { o->usize[s] = 0; continue; }
        if (p->dirty[s] || !p->lastOff[s]) {
            arenaAdd(&uniA, NULL, 0);
            size_t at = uniA.n;
            arenaAdd(&uniA, p->block[s], p->blockSize[s]);
            p->lastOff[s] = (int)at + 1;                   /* +1: 0 means none yet */
            p->dirty[s] = 0;
        }
        o->uoff[s] = p->lastOff[s] - 1;
        o->usize[s] = (int)p->blockSize[s];
        for (int k = 0; k < (int)p->nsamp[s]; k++) o->tex[s][k] = curTex[p->unit[s][k] & 7];
    }
}
static void gpuStream(const Vtx *v, int n, GLenum mode, const RState *rs) {
    Op *o = newOp(OP_DRAW);
    snapshot(o, mode == GL_POINTS ? 1 : 0, rs);
    o->vbOff = (Uint32)vtxA.n; o->first = 0; o->count = (Uint32)n;
    arenaAdd(&vtxA, v, (size_t)n * sizeof(Vtx));
}
static GLuint gpuMeshBuild(const Vtx *v, int n) {
    if (nmesh >= MAXMESH) return 0;
    meshes[++nmesh].b = uploadBuffer(v, (Uint32)((size_t)n * sizeof(Vtx)), SDL_GPU_BUFFERUSAGE_VERTEX);
    return (GLuint)nmesh;
}
static void gpuMeshDraw(GLuint h, int first, int count, const RState *rs) {
    Op *o = newOp(OP_DRAW);
    snapshot(o, 0, rs);
    o->mesh = (int)h; o->first = (Uint32)first; o->count = (Uint32)count;
}
static void gpuMeshFree(GLuint h) { if (h && h <= (GLuint)nmesh && meshes[h].b) { SDL_ReleaseGPUBuffer(dev, meshes[h].b); meshes[h].b = NULL; } }
static void gpuArrays(const Vtx *v, int n) { arrOff = vtxA.n; arenaAdd(&vtxA, v, (size_t)n * sizeof(Vtx)); }
static void gpuElements(const unsigned *idx, int n, const RState *rs) {
    Op *o = newOp(OP_ELEMS);
    snapshot(o, 0, rs);
    o->vbOff = (Uint32)arrOff; o->count = (Uint32)n;
    o->ibOff = (Uint32)idxA.n;
    arenaAdd(&idxA, idx, (size_t)n * 4);
}
static void gpuClear(GLbitfield mask, const float *rgba, const RState *rs) {
    (void)rs;
    Op *o = newOp(OP_CLEAR);
    o->mask = mask;
    memcpy(o->rgba, rgba, 16);
}

/* ---- replay ---- */
static SDL_GPUBlendFactor bf(GLenum f) {
    switch (f) {
    case GL_ZERO: return SDL_GPU_BLENDFACTOR_ZERO;
    case GL_ONE: return SDL_GPU_BLENDFACTOR_ONE;
    case GL_SRC_COLOR: return SDL_GPU_BLENDFACTOR_SRC_COLOR;
    case GL_ONE_MINUS_SRC_COLOR: return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
    case GL_DST_COLOR: return SDL_GPU_BLENDFACTOR_DST_COLOR;
    case GL_ONE_MINUS_DST_COLOR: return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR;
    case GL_SRC_ALPHA: return SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    case GL_ONE_MINUS_SRC_ALPHA: return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    case GL_DST_ALPHA: return SDL_GPU_BLENDFACTOR_DST_ALPHA;
    case GL_ONE_MINUS_DST_ALPHA: return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
    default: return SDL_GPU_BLENDFACTOR_ONE;
    }
}

static SDL_GPUGraphicsPipeline *pipeFor(const Op *o) {
    struct PipeKey k = {o->prog, o->topo, o->rs.depth, o->rs.depthMask, o->rs.cull, o->rs.blend, o->rs.polyOff, (int)o->rs.bsrc, (int)o->rs.bdst};
    for (int i = 0; i < npipes; i++) if (!memcmp(&pipes[i].k, &k, sizeof(k))) return pipes[i].p;
    Prog *p = &progs[o->prog];
    static const SDL_GPUVertexBufferDescription vbd = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    static const SDL_GPUVertexAttribute va[4] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vtx, p)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vtx, n)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vtx, c)},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vtx, t)}};
    SDL_GPUColorTargetDescription ct = {0};
    ct.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ct.blend_state.enable_blend = o->rs.blend != 0;
    ct.blend_state.enable_color_write_mask = true;             /* the screen stays opaque: its copies (GL_RGB, texFit) are RGBA here and would carry the alpha */
    ct.blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
    ct.blend_state.src_color_blendfactor = ct.blend_state.src_alpha_blendfactor = bf(o->rs.bsrc);
    ct.blend_state.dst_color_blendfactor = ct.blend_state.dst_alpha_blendfactor = bf(o->rs.bdst);
    ct.blend_state.color_blend_op = ct.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipelineCreateInfo pi = {0};
    pi.vertex_shader = p->sh[0]; pi.fragment_shader = p->sh[1];
    pi.vertex_input_state.vertex_buffer_descriptions = &vbd; pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = va; pi.vertex_input_state.num_vertex_attributes = 4;
    pi.primitive_type = o->topo ? SDL_GPU_PRIMITIVETYPE_POINTLIST : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = o->rs.cull ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.rasterizer_state.enable_depth_bias = o->rs.polyOff != 0;
    pi.rasterizer_state.depth_bias_constant_factor = o->rs.polyU * 2;      /* GL units are 1 minimum step; this is about 1 step per unit on D32F */
    pi.rasterizer_state.depth_bias_slope_factor = o->rs.polyF;
    pi.rasterizer_state.enable_depth_clip = true;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    pi.depth_stencil_state.enable_depth_test = o->rs.depth != 0;
    pi.depth_stencil_state.enable_depth_write = o->rs.depth && o->rs.depthMask;
    pi.target_info.color_target_descriptions = &ct; pi.target_info.num_color_targets = 1;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT; pi.target_info.has_depth_stencil_target = true;
    SDL_GPUGraphicsPipeline *gp = SDL_CreateGPUGraphicsPipeline(dev, &pi);
    if (!gp) fprintf(stderr, "gpu: pipeline (%s): %s\n", p->name, SDL_GetError());
    if (npipes < MAXPIPE) { pipes[npipes].k = k; pipes[npipes].p = gp; npipes++; }
    else fprintf(stderr, "gpu: pipeline cache full (%d): raise MAXPIPE\n", MAXPIPE);
    return gp;
}

static SDL_GPUTexture *texOf(int id) {
    if (id > 0 && id <= ntex && texs[id].t) return texs[id].t;
    return whiteTex;
}

static void replay(SDL_GPUCommandBuffer *cmd) {
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("FOREST_GPUDBG") ? atoi(getenv("FOREST_GPUDBG")) : 0;
    if (dbg) fprintf(stderr, "gpu frame: %d ops, %zu vtx bytes, %zu uniform bytes, %d pipelines\n", nops, vtxA.n, uniA.n, npipes);
    SDL_GPUBuffer *vb = NULL, *ib = NULL;
    SDL_GPUTransferBuffer *tv = NULL, *ti = NULL;
    if (vtxA.n || idxA.n) {
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
        if (vtxA.n) {
            SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, (Uint32)vtxA.n, 0};
            vb = SDL_CreateGPUBuffer(dev, &bi);
            SDL_GPUTransferBufferCreateInfo t = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)vtxA.n, 0};
            tv = SDL_CreateGPUTransferBuffer(dev, &t);
            memcpy(SDL_MapGPUTransferBuffer(dev, tv, false), vtxA.p, vtxA.n);
            SDL_UnmapGPUTransferBuffer(dev, tv);
            SDL_GPUTransferBufferLocation s = {tv, 0};
            SDL_GPUBufferRegion d = {vb, 0, (Uint32)vtxA.n};
            SDL_UploadToGPUBuffer(cp, &s, &d, false);
        }
        if (idxA.n) {
            SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_INDEX, (Uint32)idxA.n, 0};
            ib = SDL_CreateGPUBuffer(dev, &bi);
            SDL_GPUTransferBufferCreateInfo t = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)idxA.n, 0};
            ti = SDL_CreateGPUTransferBuffer(dev, &t);
            memcpy(SDL_MapGPUTransferBuffer(dev, ti, false), idxA.p, idxA.n);
            SDL_UnmapGPUTransferBuffer(dev, ti);
            SDL_GPUTransferBufferLocation s = {ti, 0};
            SDL_GPUBufferRegion d = {ib, 0, (Uint32)idxA.n};
            SDL_UploadToGPUBuffer(cp, &s, &d, false);
        }
        SDL_EndGPUCopyPass(cp);
    }

    SDL_GPURenderPass *rp = NULL;
    int clearColor = 0, clearDepth = 0;
    float rgba[4] = {0, 0, 0, 1};
    SDL_GPUGraphicsPipeline *bound = NULL;
    for (int i = 0; i < nops; i++) {
        Op *o = &ops[i];
        if (o->type == OP_CLEAR) {
            if (dbg > 1) fprintf(stderr, "  clear op %d mask %x\n", i, o->mask);
            if (rp) { SDL_EndGPURenderPass(rp); rp = NULL; }
            if (o->mask & GL_COLOR_BUFFER_BIT) { clearColor = 1; memcpy(rgba, o->rgba, 16); }
            if (o->mask & GL_DEPTH_BUFFER_BIT) clearDepth = 1;
            bound = NULL;
            continue;
        }
        if (o->type == OP_COPY) {
            if (dbg > 1) fprintf(stderr, "  copy op %d\n", i);
            if (rp) { SDL_EndGPURenderPass(rp); rp = NULL; }
            bound = NULL;
            if (o->ctex > 0 && o->ctex <= ntex && texs[o->ctex].t) {
                SDL_GPUBlitInfo bi = {0};
                bi.source.texture = screenTex;
                bi.source.x = (Uint32)o->x; bi.source.y = (Uint32)(scrH - (o->y + o->h)); bi.source.w = (Uint32)o->w; bi.source.h = (Uint32)o->h;
                bi.destination.texture = texs[o->ctex].t;
                bi.destination.x = (Uint32)o->xo; bi.destination.y = (Uint32)o->yo; bi.destination.w = (Uint32)o->w; bi.destination.h = (Uint32)o->h;
                bi.load_op = SDL_GPU_LOADOP_LOAD;
                bi.flip_mode = SDL_FLIP_VERTICAL;          /* the texture keeps the bottom row first, like OpenGL */
                bi.filter = SDL_GPU_FILTER_NEAREST;
                SDL_BlitGPUTexture(cmd, &bi);
            }
            continue;
        }
        if (!rp) {
            SDL_GPUColorTargetInfo ci = {0};
            ci.texture = screenTex;
            ci.load_op = clearColor ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
            ci.store_op = SDL_GPU_STOREOP_STORE;
            ci.clear_color.r = rgba[0]; ci.clear_color.g = rgba[1]; ci.clear_color.b = rgba[2]; ci.clear_color.a = 1;
            SDL_GPUDepthStencilTargetInfo di = {0};
            di.texture = depthTex; di.clear_depth = 1;
            di.load_op = clearDepth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
            di.store_op = SDL_GPU_STOREOP_STORE;
            di.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE; di.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            rp = SDL_BeginGPURenderPass(cmd, &ci, 1, &di);
            clearColor = clearDepth = 0;
            bound = NULL;
        }
        SDL_GPUGraphicsPipeline *gp = pipeFor(o);
        if (!gp) continue;                                       /* the pipeline failed (already reported): skip the draw, do not crash */
        if (dbg > 1 && i < 12 + 12) {
            const float *u = (const float *)(uniA.p + o->uoff[0]);
            const Vtx *v0 = (const Vtx *)(vtxA.p + o->vbOff);
            fprintf(stderr, "  op %d prog %s n=%u vp=%d,%d,%d,%d mesh=%d pipe=%p mv0=%g proj=%g,%g,%g,%g v0=%g,%g,%g\n", i, progs[o->prog].name, o->count, o->rs.vp[0], o->rs.vp[1], o->rs.vp[2], o->rs.vp[3], o->mesh, (void *)gp,
                    u[0], u[16], u[17], u[18], u[19], v0->p[0], v0->p[1], v0->p[2]);
        }
        if (!gp) continue;
        if (gp != bound) { SDL_BindGPUGraphicsPipeline(rp, gp); bound = gp; }
        SDL_GPUViewport vp = {(float)o->rs.vp[0], (float)(scrH - o->rs.vp[1] - o->rs.vp[3]), (float)o->rs.vp[2], (float)o->rs.vp[3], 0, 1};
        SDL_SetGPUViewport(rp, &vp);
        SDL_Rect sc = {o->rs.vp[0], scrH - o->rs.vp[1] - o->rs.vp[3], o->rs.vp[2], o->rs.vp[3]};
        SDL_SetGPUScissor(rp, &sc);
        Prog *p = &progs[o->prog];
        if (o->usize[0]) SDL_PushGPUVertexUniformData(cmd, 0, uniA.p + o->uoff[0], (Uint32)o->usize[0]);
        if (o->usize[1]) SDL_PushGPUFragmentUniformData(cmd, 0, uniA.p + o->uoff[1], (Uint32)o->usize[1]);
        for (int s = 0; s < 2; s++) {
            if (!p->nsamp[s]) continue;
            SDL_GPUTextureSamplerBinding tb[4];
            for (int k = 0; k < (int)p->nsamp[s]; k++) {
                int id = o->tex[s][k];
                tb[k].texture = texOf(id);
                tb[k].sampler = samplerFor(id > 0 && id <= ntex ? &texs[id] : &texs[0]);
            }
            if (s == 0) SDL_BindGPUVertexSamplers(rp, 0, tb, p->nsamp[0]); else SDL_BindGPUFragmentSamplers(rp, 0, tb, p->nsamp[1]);
        }
        if (o->type == OP_DRAW) {
            SDL_GPUBufferBinding b = {o->mesh ? meshes[o->mesh].b : vb, o->mesh ? 0 : o->vbOff};
            if (!b.buffer) continue;
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            SDL_DrawGPUPrimitives(rp, o->count, 1, o->first, 0);
        } else {
            SDL_GPUBufferBinding b = {vb, o->vbOff}, ibb = {ib, o->ibOff};
            if (!vb || !ib) continue;
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            SDL_BindGPUIndexBuffer(rp, &ibb, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_DrawGPUIndexedPrimitives(rp, o->count, 1, 0, 0, 0);
        }
    }
    if (!rp && (clearColor || clearDepth)) {                  /* a clear and nothing drawn after it */
        SDL_GPUColorTargetInfo ci = {0};
        ci.texture = screenTex; ci.load_op = clearColor ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD; ci.store_op = SDL_GPU_STOREOP_STORE;
        ci.clear_color.r = rgba[0]; ci.clear_color.g = rgba[1]; ci.clear_color.b = rgba[2]; ci.clear_color.a = 1;
        SDL_GPUDepthStencilTargetInfo di = {0};
        di.texture = depthTex; di.clear_depth = 1; di.load_op = clearDepth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD; di.store_op = SDL_GPU_STOREOP_STORE;
        di.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE; di.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        rp = SDL_BeginGPURenderPass(cmd, &ci, 1, &di);
    }
    if (rp) SDL_EndGPURenderPass(rp);
    if (vb) SDL_ReleaseGPUBuffer(dev, vb);
    if (ib) SDL_ReleaseGPUBuffer(dev, ib);
    if (tv) SDL_ReleaseGPUTransferBuffer(dev, tv);
    if (ti) SDL_ReleaseGPUTransferBuffer(dev, ti);
    nops = 0; vtxA.n = idxA.n = uniA.n = 0; arrOff = 0;
    for (int i = 1; i <= nprog; i++) progs[i].lastOff[0] = progs[i].lastOff[1] = 0;
}

static void gpuFrameBegin(void) {
    ensureTargets();
    if (!whiteTex) {
        whiteTex = mkTex(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, 1, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        static const Uint8 white[4] = {255, 255, 255, 255};
        SDL_GPUTransferBufferCreateInfo ti = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 4, 0};
        SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &ti);
        memcpy(SDL_MapGPUTransferBuffer(dev, tb, false), white, 4);
        SDL_UnmapGPUTransferBuffer(dev, tb);
        SDL_GPUCopyPass *cp = beginCopy();
        SDL_GPUTextureTransferInfo src = {tb, 0, 0, 0};
        SDL_GPUTextureRegion dst = {0};
        dst.texture = whiteTex; dst.w = 1; dst.h = 1; dst.d = 1;
        SDL_UploadToGPUTexture(cp, &src, &dst, false);
        SDL_EndGPUCopyPass(cp);
        uploadFlush();
        SDL_ReleaseGPUTransferBuffer(dev, tb);
        memset(&texs[0], 0, sizeof(texs[0]));
        texs[0].minF = texs[0].magF = GL_NEAREST; texs[0].wrapS = texs[0].wrapT = GL_CLAMP_TO_EDGE;
    }
}

static void gpuPresent(void) {
    ensureTargets();
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);
    replay(cmd);
    SDL_GPUTexture *sw = NULL;
    Uint32 sw_w, sw_h;
    if (SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &sw, &sw_w, &sw_h) && sw) {
        SDL_GPUBlitInfo bi = {0};
        bi.source.texture = screenTex; bi.source.w = (Uint32)scrW; bi.source.h = (Uint32)scrH;
        bi.destination.texture = sw; bi.destination.w = sw_w; bi.destination.h = sw_h;
        bi.load_op = SDL_GPU_LOADOP_DONT_CARE;
        bi.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(cmd, &bi);
    }
    SDL_SubmitGPUCommandBuffer(cmd);
}

/* screenshot: run the frame so far, then read the screen back (rows bottom-first, RGB) */
static void gpuRead(int w, int h, void *rgb) {
    ensureTargets();
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);
    replay(cmd);
    SDL_GPUTransferBufferCreateInfo ti = {SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, (Uint32)scrW * scrH * 4, 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &ti);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src = {0};
    src.texture = screenTex; src.w = (Uint32)scrW; src.h = (Uint32)scrH; src.d = 1;
    SDL_GPUTextureTransferInfo dst = {tb, 0, 0, 0};
    SDL_DownloadFromGPUTexture(cp, &src, &dst);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(dev, true, &f, 1);
    SDL_ReleaseGPUFence(dev, f);
    const Uint8 *m = SDL_MapGPUTransferBuffer(dev, tb, false);
    Uint8 *out = rgb;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const Uint8 *s = m + ((size_t)(scrH - 1 - y) * scrW + x) * 4;
            Uint8 *d = out + ((size_t)y * w + x) * 3;
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
        }
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_ReleaseGPUTransferBuffer(dev, tb);
}

const GfxBE gfxGPU = {
    .name = "sdl-gpu", .windowFlags = 0, .preWindow = gpuPre, .clip01 = 1, .vsync = gpuVsync,
    .init = gpuInit, .frameBegin = gpuFrameBegin, .present = gpuPresent,
    .program = gpuProgram, .use = gpuUse, .uloc = gpuULoc, .uni = gpuUni,
    .stream = gpuStream, .meshBuild = gpuMeshBuild, .meshDraw = gpuMeshDraw, .meshFree = gpuMeshFree,
    .arrays = gpuArrays, .elements = gpuElements,
    .clear = gpuClear, .readPixels = gpuRead,
    .texNew = gpuTexNew, .activeTex = gpuActiveTex, .texBind = gpuTexBind, .texImage = gpuTexImage,
    .texParam = gpuTexParam, .texMip = gpuTexMip, .texCopy = gpuTexCopy, .pixelStore = gpuPixelStore,
};
