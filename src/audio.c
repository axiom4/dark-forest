/* AUDIO — 44.1 kHz stereo. The sounds are WAV files in assets/audio/, made by tools/export_audio.c
 * (make audio) from the synthesizer in tools/audio_synth.c:
 *   sfx/       effects (name.wav, or name_0.wav, name_1.wav... = takes, one chosen at random)
 *   music/     music box note, choir chords, hunting drum, heartbeat, drone loop
 *   ambience/  loops (wind, rain, stream, crickets) and forest calls
 * They are loaded once at start (audioLoad). A sample plays as a "voice", which brings the
 * space with it: a source fixed in the world, recomputed as you move and turn: pan, delay and
 * head shadow on the far ear, duller behind, distance and obstacles = quieter and duller;
 * reverb send (snow damps it). The echoes of walls and trunks are made at the moment
 * (short noise voices, or copies of the sample), because they depend on where you are.
 * Reverb: reduced Freeverb (4 damped combs + 2 all-passes per side). */
#include "forest.h"
#include <dirent.h>

#define SR 44100.0f
#define TAU 6.2831853f
#define PI_ 3.14159265f
#define BLK 16                   /* parameters recomputed every 16 samples */
#define MAXSMP 160
#define MAXWAV (16 << 20)

enum { F_NONE, F_LP, F_BP, F_HP };

typedef struct { float ic1, ic2, a1, a2, a3, k; } Svf;

static void svfSet(Svf *s, float fc, float q) {
    if (fc > SR * 0.45f) fc = SR * 0.45f;
    if (fc < 10) fc = 10;
    float g = tanf(PI_ * fc / SR);
    s->k = 1.0f / q;
    s->a1 = 1.0f / (1.0f + g * (g + s->k));
    s->a2 = g * s->a1;
    s->a3 = g * s->a2;
}

static void svfRun(Svf *s, float x, float *lo, float *bp, float *hp) {
    float v3 = x - s->ic2;
    float v1 = s->a1 * s->ic1 + s->a2 * v3;
    float v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2 * v1 - s->ic1;
    s->ic2 = 2 * v2 - s->ic2;
    *lo = v2; *bp = v1; *hp = x - s->k * v1 - v2;
}

/* ------------------------------------------------------------------ */
/* THE FILES                                                           */

typedef struct { char name[40]; int16_t *d; int n, ch; } Smp;   /* n frames, interleaved if ch == 2 */
static Smp smps[MAXSMP];
static int nsmp;

static uint32_t rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* 16-bit PCM, 44.1 kHz, mono or stereo. The file is not trusted: every size is checked. */
static int wavLoad(const char *path, Smp *s) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    long len = -1;
    if (!fseek(f, 0, SEEK_END)) len = ftell(f);
    unsigned char *b = len > 44 && len <= MAXWAV && !fseek(f, 0, SEEK_SET) ? malloc((size_t)len) : 0;
    int ok = b && fread(b, 1, (size_t)len, f) == (size_t)len && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4);
    fclose(f);
    int ch = 0, fmt = 0;
    for (int64_t at = 12; ok && at + 8 <= len;) {      /* 64 bits: a chunk size near 4 GB must not wrap `at` back (long is 32-bit on Windows) */
        uint32_t sz = rd32(b + at + 4);
        int64_t body = at + 8, avail = len - body;
        if (!memcmp(b + at, "fmt ", 4) && sz >= 16 && (int64_t)sz <= avail) {
            ch = rd16(b + body + 2);
            fmt = rd16(b + body) == 1 && rd16(b + body + 14) == 16 && rd32(b + body + 4) == (uint32_t)SR && (ch == 1 || ch == 2);
        } else if (!memcmp(b + at, "data", 4)) {
            if (!fmt) break;
            if (sz > (uint32_t)avail) sz = (uint32_t)avail;
            int n = (int)(sz / (2 * ch));
            s->d = malloc((size_t)n * ch * 2 + 2);
            if (!s->d) break;
            memcpy(s->d, b + body, (size_t)n * ch * 2);
            s->n = n; s->ch = ch;
            free(b);
            return n > 0;
        }
        at = body + sz + (sz & 1);
    }
    free(b);
    return 0;
}

static void loadDir(const char *dir) {
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        if (l < 5 || l > 39 + 4 || strcmp(e->d_name + l - 4, ".wav") || nsmp >= MAXSMP) continue;
        char path[300];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        Smp *s = &smps[nsmp];
        memset(s, 0, sizeof(*s));
        snprintf(s->name, sizeof(s->name), "%.*s", (int)l - 4, e->d_name);
        if (wavLoad(path, s)) nsmp++;
        else fprintf(stderr, "audio: invalid file %s\n", path);
    }
    if (d) closedir(d);
}

/* all the sounds, before the audio device is opened */
void audioLoad(void) {
    loadDir("assets/audio/sfx");
    loadDir("assets/audio/music");
    loadDir("assets/audio/ambience");
    if (!nsmp) fprintf(stderr, "audio: no files in assets/audio (make audio)\n");
}

static const Smp *smpFind(const char *name) {
    for (int i = 0; i < nsmp; i++) if (!strcmp(smps[i].name, name)) return &smps[i];
    return 0;
}

static unsigned nseed = 22222;
static float nrand(void) { nseed = nseed * 1664525u + 1013904223u; return (float)(nseed >> 8) / 8388608.0f - 1.0f; }
static float urand(void) { return nrand() * 0.5f + 0.5f; }

/* "name", or one of "name_0", "name_1"... at random */
static const Smp *smpPick(const char *name) {
    const Smp *s = smpFind(name);
    if (s) return s;
    char t[48];
    int n = 0;
    while (n < 16) { snprintf(t, sizeof(t), "%s_%d", name, n); if (!smpFind(t)) break; n++; }
    if (!n) return 0;
    snprintf(t, sizeof(t), "%s_%d", name, (int)(urand() * n) % n);
    return smpFind(t);
}

/* sample at position p (frames), looping if `loop`: linear interpolation; r = right channel (= left if mono) */
static void smpAt(const Smp *s, float p, int loop, float *l, float *r) {
    int i = (int)p, j = i + 1, n = s->n;
    float f = p - i;
    if (loop) { i %= n; j %= n; } else if (j >= n) j = n - 1;
    if (i >= n) { *l = *r = 0; return; }
    if (s->ch == 2) {
        *l = (s->d[2 * i] * (1 - f) + s->d[2 * j] * f) / 32768.0f;
        *r = (s->d[2 * i + 1] * (1 - f) + s->d[2 * j + 1] * f) / 32768.0f;
    } else *l = *r = (s->d[i] * (1 - f) + s->d[j] * f) / 32768.0f;
}

/* ------------------------------------------------------------------ */
/* VOICES                                                              */

typedef struct {
    int active, cnt;
    const Smp *smp; float sp, rate;      /* sample (NULL = noise) and position in it (frames) */
    float delay, t, dur, vol, att, curve;
    int ft; float fc0, fc1, q;           /* noise: filter */
    Svf flt;
    float env;                           /* value of the current block */
    float gL, gR, wet, dlc, dl;          /* pan, reverb, distance low-pass */
    int pos; float sx, sz, occ, base;    /* source in the world (0 = in the head), behind an obstacle, volume at 1 m */
    int tag;                             /* sound it belongs to (to make its echo) */
    float sy, pk;                        /* source height; presence: + in front, - behind */
    Svf pf, pn;                          /* outer ear: presence at 3.5 kHz, notch that rises with height */
    float itd, shc, sh, dlb[32]; int dli; /* delay and head shadow on the far ear */
} Voice;

#define NVOICE 64
static Voice voices[NVOICE];

/* voices are shared with the audio thread: sfx called by the game
 * lock the device (the SDL mutex is recursive) */
SDL_AudioStream *audioStream;
#define AL do { if (audioStream) SDL_LockAudioStream(audioStream); } while (0)
#define AU do { if (audioStream) SDL_UnlockAudioStream(audioStream); } while (0)

/* spatial context of the next sounds (only inside AL/AU) */
static float ctxX, ctxY, ctxZ, ctxOcc;
static int ctxPos;
static void atRaw(float x, float z, int occ) { ctxPos = 1; ctxX = x; ctxZ = z; ctxOcc = occ; ctxY = groundH(x, z) + 1; }
static int curTag;                   /* grows with every sound placed in the world with at() */
static void at(float x, float z) {
    curTag++; atRaw(x, z, !losFree(x, z, playerX, playerZ));
    for (int i = 0; i < nmon; i++)                /* monster sounds pass their x, z: the mouth is high up */
        if (mons[i].x == x && mons[i].z == z) { ctxY = mons[i].y + mons[i].h * 0.7f; break; }
}   /* behind trees and walls: dull */
static void here(void) { ctxPos = 0; }
static void wallEcho(float sx, float sz, float vol, int n, int shot);
static void echoVoices(float sx, float sz, int n);
static void trunkVoices(float sx, float sz, int n);

/* Simple binaural listening, recomputed every block so it follows the head:
 * constant-power pan, interaural delay (up to 0.63 ms), head shadow
 * (low-pass on the far ear), duller behind than in front,
 * distance = quieter, duller, more reverb; an obstacle does the same. */
static void spatial(Voice *v) {
    float dx = v->sx - playerX, dz = v->sz - playerZ, dy = v->sy - camY;
    float dh = sqrtf(dx * dx + dz * dz), d = sqrtf(dh * dh + dy * dy);
    float sy = sinf(playerYaw), cy = cosf(playerYaw);
    float side = d > 0.3f ? (dx * cy - dz * sy) / d : 0;         /* +1 to the right (above the head: 0) */
    float front = d > 0.3f ? -(dx * sy + dz * cy) / d : 1;       /* +1 in front */
    float up = d > 0.3f ? dy / d : 0;                            /* +1 above */
    float a = (side * 0.8f + 1) * PI_ / 4;
    v->gL = cosf(a) * 1.4142f; v->gR = sinf(a) * 1.4142f;
    v->vol = v->base / (1.0f + d * 0.11f) * (v->occ ? 0.55f : 1);
    float fc = 18000.0f / (1.0f + d * 0.25f) * (0.7f + 0.3f * front) * (v->occ ? 0.22f : 1);
    v->dlc = 1.0f - expf(-TAU * fc / SR);
    v->itd = side * 0.00063f * SR;
    v->shc = 1.0f - expf(-TAU * (16000.0f - 13500.0f * fabsf(side)) / SR);
    v->pk = 0.7f * front;                                        /* the outer ear opens in front and covers behind */
    svfSet(&v->pn, 7500.0f + 3500.0f * up, 2.5f);                /* notch: higher if the source is above */
}

static Voice *V(const Smp *smp, float dur, float vol, float delay) {
    for (int i = 0; i < NVOICE; i++)
        if (!voices[i].active) {
            Voice *v = &voices[i];
            memset(v, 0, sizeof(*v));
            v->active = 1; v->smp = smp; v->rate = 1;
            v->dur = dur; v->vol = vol; v->delay = delay;
            v->att = 0; v->curve = smp ? 0 : 1.5f;
            v->gL = v->gR = 1; v->wet = 0.25f;               /* in the head: centered, full */
            v->dlc = 1.0f - expf(-TAU * 18000.0f / SR);
            v->tag = curTag;
            if (ctxPos) { v->sy = ctxY; svfSet(&v->pf, 3500, 0.9f); }
            if (ctxPos) {                        /* reverb fixed at birth: some sounds choose it by hand */
                v->pos = 1; v->sx = ctxX; v->sz = ctxZ; v->occ = ctxOcc; v->base = vol; spatial(v);
                float dx = ctxX - playerX, dz = ctxZ - playerZ;
                v->wet = 0.25f + fminf(0.6f, sqrtf(dx * dx + dz * dz) * 0.03f) + ctxOcc * 0.2f;
            }
            return v;
        }
    static Voice dummy;              /* pool full: sound dropped */
    memset(&dummy, 0, sizeof(dummy));
    return &dummy;
}

/* plays a file (one of its takes) at the current place; rate = speed (pitch), wet < 0: as the place says */
static Voice *play(const char *name, float vol, float wet, float rate, float delay) {
    const Smp *s = smpPick(name);
    static Voice dummy;
    if (!s) { memset(&dummy, 0, sizeof(dummy)); return &dummy; }
    Voice *v = V(s, s->n / SR / rate, vol, delay);
    v->rate = rate;
    if (wet >= 0) v->wet = wet;
    return v;
}
static Voice *snd(const char *name, float vol) { return play(name, vol, -1, 1, 0); }

/* noise bursts for the echoes */
static Voice *nflt(int ft, float fc0, float fc1, float q, float dur, float vol, float delay) {
    Voice *v = V(0, dur, vol, delay);
    v->ft = ft; v->fc0 = fc0; v->fc1 = fc1; v->q = q;
    return v;
}
static Voice *nLP(float a, float b, float dur, float vol, float delay) { return nflt(F_LP, a, b, 0.7f, dur, vol, delay); }
static Voice *nBP(float a, float b, float q, float dur, float vol, float delay) { return nflt(F_BP, a, b, q, dur, vol, delay); }

/* footstep echo: the nearest, largest trunks and boulders send back heel and
 * rustle, from their side. Path source → trunk → you: it arrives after the
 * direct sound by (d1 + d2 - d0) / 343 m/s. Fresh snow eats almost all of
 * it. n reflectors (max 4): monsters use fewer, or the voices run out. */
static void findTrunks(float sx, float sz, int n, int *best, float *bd) {   /* n <= 4; best[k] = -1 if missing */
    float bs[4] = {0};
    for (int k = 0; k < n; k++) best[k] = -1;
    for (int i = 0; i < nprop; i++) {                    /* ~2000 props per step */
        const Prop *p = &props[i];
        float dx = p->x - sx, dz = p->z - sz, d = sqrtf(dx * dx + dz * dz);
        if (p->r < 0.2f || d < 3 || d > 25) continue;
        float d2 = sqrtf((p->x - playerX) * (p->x - playerX) + (p->z - playerZ) * (p->z - playerZ));
        float s = p->r / (d * fmaxf(d2, 1));
        for (int k = 0; k < n; k++)
            if (s > bs[k]) {
                for (int q = n - 1; q > k; q--) { bs[q] = bs[q - 1]; best[q] = best[q - 1]; bd[q] = bd[q - 1]; }
                bs[k] = s; best[k] = i; bd[k] = d;
                break;
            }
    }
}

static void stepEcho(float sx, float sz, float vol, int n) {
    int best[4];
    float bd[4], d0 = sqrtf((sx - playerX) * (sx - playerX) + (sz - playerZ) * (sz - playerZ));
    findTrunks(sx, sz, n, best, bd);
    vol *= 1 - 0.7f * wx.snowCover;
    for (int k = 0; k < n && best[k] >= 0; k++) {
        const Prop *p = &props[best[k]];
        float d2 = sqrtf((p->x - playerX) * (p->x - playerX) + (p->z - playerZ) * (p->z - playerZ));
        float g = vol * fminf(1, p->r * 2.5f) / (1 + bd[k] * 0.12f), dl = fmaxf(0, bd[k] + d2 - d0) / 343.0f;
        atRaw(p->x, p->z, 0);
        Voice *v = nLP(300, 140, 0.06f, g, dl); v->curve = 2; v->wet = 0.5f;
        v = nBP(2400, 1500, 1.5f, 0.04f, g * 0.6f, dl + 0.004f); v->curve = 2.5f; v->wet = 0.5f;
    }
    wallEcho(sx, sz, vol, n > 2 ? 2 : 1, 0);
}

/* wall echo: 16 rays from the source up to 30 m; the first wall each one
 * meets sends the sound back from that point. Stone and gates return it
 * loud and clear; hills and thick forest ('#') soft and dull.
 * Keeps the nearest walls, 4 m apart (one wall face = one echo). */
typedef struct { float x, z, d, s; int stone; } Wall;
static int findWalls(float sx, float sz, int n, Wall *h) {   /* n <= 2 */
    int nh = 0;
    for (int r = 0; r < 16; r++) {
        float cx = cosf(r * TAU / 16), cz = sinf(r * TAU / 16);
        for (float d = 1; d < 30; d += 0.25f) {
            float x = sx + cx * d, z = sz + cz * d;
            int i = (int)floorf(x / T), j = (int)floorf(z / T);
            if (!cellWall(i, j)) continue;
            int stone = cellChar(i, j) != '#';
            float d2 = sqrtf((x - playerX) * (x - playerX) + (z - playerZ) * (z - playerZ));
            float s = (stone ? 1 : 0.3f) / (d * fmaxf(d2, 1));
            int k = 0, dup = 0;
            for (; k < nh; k++) if ((h[k].x - x) * (h[k].x - x) + (h[k].z - z) * (h[k].z - z) < 16) { dup = 1; break; }
            if (dup) { if (s > h[k].s) { h[k].x = x; h[k].z = z; h[k].d = d; h[k].s = s; h[k].stone = stone; } break; }
            for (k = 0; k < n && k < nh && h[k].s >= s; k++) {}
            if (k < n) {
                if (nh < n) nh++;
                for (int q = nh - 1; q > k; q--) h[q] = h[q - 1];
                h[k].x = x; h[k].z = z; h[k].d = d; h[k].s = s; h[k].stone = stone;
            }
            break;
        }
    }
    return nh;
}

/* d0 = source → you; returns the echo delay over the direct sound */
static float wallDelay(const Wall *w, float d0) {
    float d2 = sqrtf((w->x - playerX) * (w->x - playerX) + (w->z - playerZ) * (w->z - playerZ));
    return fmaxf(0, w->d + d2 - d0) / 343.0f;
}

static void wallEcho(float sx, float sz, float vol, int n, int shot) {
    Wall h[2];
    int nh = findWalls(sx, sz, n, h);
    float d0 = sqrtf((sx - playerX) * (sx - playerX) + (sz - playerZ) * (sz - playerZ));
    for (int k = 0; k < nh; k++) {
        float g = vol * (h[k].stone ? 1.3f : 0.4f) / (1 + h[k].d * 0.08f), dl = wallDelay(&h[k], d0);
        atRaw(h[k].x, h[k].z, 0);
        Voice *v;
        if (shot) {                                     /* the gunshot comes back as a sharp hit */
            v = nLP(h[k].stone ? 3000 : 900, 300, 0.3f, g, dl); v->curve = 3; v->wet = 0.6f;
        } else {
            v = nLP(320, 140, 0.07f, g, dl); v->curve = 2; v->wet = 0.5f;
            if (h[k].stone) { v = nBP(2800, 2000, 1.5f, 0.04f, g * 0.7f, dl + 0.003f); v->curve = 2.5f; v->wet = 0.5f; }
        }
    }
    here();
}

/* echo of a whole sound (moans, screams, deaths): every voice just created by
 * at() is repeated by the wall, quieter and late. If the pool is full
 * the echo is lost, not the sound. */
static int copyVoices(float x, float z, float g, float dl) {   /* 0 = pool full */
    for (int a = 0; a < NVOICE; a++) {
        if (!voices[a].active || !voices[a].pos || voices[a].tag != curTag) continue;
        int b = 0;
        while (b < NVOICE && voices[b].active) b++;
        if (b == NVOICE) return 0;
        voices[b] = voices[a];
        Voice *v = &voices[b];
        v->tag = 0; v->sx = x; v->sz = z; v->sy = groundH(x, z) + 1.5f; v->occ = 0;
        v->base *= g; v->delay += dl; v->wet = fmaxf(v->wet, 0.5f);
        spatial(v);
    }
    return 1;
}

static void echoVoices(float sx, float sz, int n) {
    Wall h[2];
    int nh = findWalls(sx, sz, n, h);
    float d0 = sqrtf((sx - playerX) * (sx - playerX) + (sz - playerZ) * (sz - playerZ));
    for (int k = 0; k < nh; k++) {
        float g = (h[k].stone ? 0.7f : 0.25f) / (1 + h[k].d * 0.08f) * (1 - 0.5f * wx.snowCover), dl = wallDelay(&h[k], d0);
        if (!copyVoices(h[k].x, h[k].z, g, dl)) return;
    }
}

/* like echoVoices, but from the nearest trunks and boulders: in the open forest, away
 * from walls, the whole sound still comes back, quieter and duller */
static void trunkVoices(float sx, float sz, int n) {
    int best[4];
    float bd[4], d0 = sqrtf((sx - playerX) * (sx - playerX) + (sz - playerZ) * (sz - playerZ));
    findTrunks(sx, sz, n, best, bd);
    for (int k = 0; k < n && best[k] >= 0; k++) {
        const Prop *p = &props[best[k]];
        float d2 = sqrtf((p->x - playerX) * (p->x - playerX) + (p->z - playerZ) * (p->z - playerZ));
        float g = 0.35f * fminf(1, p->r * 2.5f) / (1 + bd[k] * 0.12f) * (1 - 0.7f * wx.snowCover);
        if (!copyVoices(p->x, p->z, g, fmaxf(0, bd[k] + d2 - d0) / 343.0f)) return;
    }
}

/* ------------------------------------------------------------------ */
/* MUSIC AND AMBIENCE (audio thread, no spatial context)              */

float streamVol, streamPan;
float windVol = 0.3f, rainVol, roomVol;
static float noteT = 2, choirT = 6, critterT = 9, drumT, heartT;
static int notePos;

static const int scale[] = {0, 1, 3, 5, 7, 8, 10, 12, 13, 15};   /* phrygian */
static float midi(float n) { return 440.0f * powf(2.0f, (n - 69) / 12.0f); }

/* the music box note is one file (A4): the pitch is the speed */
static void bell(float f, float vol, float delay) { play("bell", vol, 0.6f, f / 440.0f, delay); }

static void musicEvents(float dt) {
    here();
    noteT -= dt;
    if (noteT <= 0) {                                  /* crooked music box */
        noteT = 0.55f + urand() * 0.9f;
        notePos += (int)(urand() * 5) - 2;
        if (notePos < 0) notePos = 2;
        if (notePos > 9) notePos = 7;
        float f = midi(69 + scale[notePos]);
        bell(f, 1, 0);
        if (urand() < 0.15f) bell(f * 1.4142f, 0.58f, 0.02f);   /* tritone */
        if (urand() < 0.15f) noteT += 3.0f;
    }
    choirT -= dt;
    if (choirT <= 0) {                                 /* distant choir: "oo" vowels */
        choirT = 20 + urand() * 16;
        play(urand() < 0.5f ? "choir_0" : "choir_1", 1, 0.9f, 1, 0);
    }
    critterT -= dt;
    if (critterT <= 0) {                               /* forest calls */
        critterT = 7 + urand() * 14;
        float r = urand();
        float ca = urand() * TAU, cd = 25 + urand() * 20;            /* far off, fixed in the forest: turning around you hear it move */
        atRaw(playerX + cosf(ca) * cd, playerZ + sinf(ca) * cd, 0);
        if (indoor && r < 0.65f)                                     /* no wood around: the church bell, tolled by nobody */
            for (int k = 0; k < 3; k++) { bell(75, 0.9f, k * 3.2f); bell(181, 0.35f, k * 3.2f); }
        else if (r < 0.35f) snd("owl", 1);
        else if (r < 0.65f) snd(urand() < 0.5f ? "crow_call_2" : "crow_call_3", 1);
        else play("howl", 1, 0.9f, 1, 0);
        here();
    }
    if (musicTension > 0.3f) {                         /* hunting drums */
        drumT -= dt;
        if (drumT <= 0) {
            drumT = 0.5f;
            snd("drum", 4 * 0.25f * musicTension);        /* the file has the hit at 0.25 */
            if (urand() < 0.3f) snd("drum", 4 * 0.15f * musicTension)->delay = 0.25f;
        }
    }
    if (state == ST_PLAY && health > 0 && health < 35) {   /* heartbeat + panting */
        heartT -= dt;
        if (heartT <= 0) { heartT = 0.8f; snd("heartbeat", 1); }
    }
}

/* reduced Freeverb, per side */
#define NCOMB 4
static const int combLen[2][NCOMB] = {{1557, 1617, 1491, 1422}, {1580, 1640, 1514, 1445}};
static const int apLen[2][2] = {{556, 441}, {579, 464}};
static float combBuf[2][NCOMB][1700], combFilt[2][NCOMB], apBuf[2][2][600];
static int combI[2][NCOMB], apI[2][2];

static float combFb = 0.84f;                  /* tail: longer among the stones */
static float reverb(int ch, float in) {
    float out = 0;
    for (int c = 0; c < NCOMB; c++) {
        float *b = combBuf[ch][c];
        int i = combI[ch][c];
        float o = b[i];
        combFilt[ch][c] = o * 0.6f + combFilt[ch][c] * 0.4f;     /* damping */
        b[i] = in + combFilt[ch][c] * combFb;
        if (++combI[ch][c] >= combLen[ch][c]) combI[ch][c] = 0;
        out += o;
    }
    for (int a = 0; a < 2; a++) {
        float *b = apBuf[ch][a];
        int i = apI[ch][a];
        float bo = b[i];
        b[i] = out + bo * 0.5f;
        out = bo - out;
        if (++apI[ch][a] >= apLen[ch][a]) apI[ch][a] = 0;
    }
    return out;
}


/* a loop that plays on: position in frames */
static float loopAt(const Smp *s, float *pos, float *r) {
    float l;
    if (!s) { *r = 0; return 0; }
    smpAt(s, *pos, 1, &l, r);
    if ((*pos += 1) >= s->n) *pos -= s->n;
    return l;
}

void audioCB(void *u, Uint8 *stream, int len) {
    (void)u;
    int16_t *out = (int16_t *)stream;
    int n = len / 4;                              /* 16-bit stereo */
    const float dt = 1.0f / SR;
    musicEvents(n * dt);
    float master = cfg.master / 10.0f, fxVol = cfg.effects / 10.0f, ambVol = cfg.ambience / 10.0f;
    float sy = sinf(playerYaw), cy = cosf(playerYaw);
    /* the wind comes from where it blows: louder on the exposed ear */
    float wl = sqrtf(wx.windX * wx.windX + wx.windZ * wx.windZ);
    float wside = wl > 0.1f ? -(wx.windX * cy - wx.windZ * sy) / wl : 0;
    /* crickets fixed in the grass around you; they go quiet with rain and snow */
    static float crX[2], crZ[2], crG[2][2];
    for (int c = 0; c < 2; c++) {
        float dx = crX[c] - playerX, dz = crZ[c] - playerZ, d = sqrtf(dx * dx + dz * dz);
        if (d > 18 || d < 1) {
            float a = urand() * TAU, r = 5 + urand() * 7;
            crX[c] = playerX + cosf(a) * r; crZ[c] = playerZ + sinf(a) * r;
            continue;
        }
        float side = (dx * cy - dz * sy) / d, pa = (side * 0.8f + 1) * PI_ / 4;
        float g = 3.0f / (1 + d * 0.25f) * (indoor ? 0 : fmaxf(0, 1 - 3 * rainVol - 2 * wx.snowCover));
        crG[c][0] = cosf(pa) * g; crG[c][1] = sinf(pa) * g;
    }
    float damp = 1 - 0.45f * wx.snowCover;            /* snow absorbs the forest echo */
    /* enclosed by ruins: more reverb and a longer tail, like in a cave */
    static float room;
    room += (roomVol - room) * fminf(1, n * dt * 2);
    combFb = 0.84f + 0.1f * room;
    damp *= 1 + 2.5f * room;
    static const Smp *drone, *wind, *rain, *brook, *crk[2];
    static float pDrone, pWind, pRain, pBrook, pCrk[2];
    static int found;
    if (!found) {
        found = 1;
        drone = smpFind("drone"); wind = smpFind("wind"); rain = smpFind("rain"); brook = smpFind("brook");
        crk[0] = smpFind("cricket_0"); crk[1] = smpFind("cricket_1");
    }

    for (int i = 0; i < n; i++) {
        float L = 0, R = 0, wet = 0, r2;

        /* drone */
        L += loopAt(drone, &pDrone, &r2); R += r2;

        /* wind: the file was made at windVol 0.5; the exposed ear hears more */
        static float wv, rv, bv, bpan;
        wv += (windVol - wv) * 0.0001f;
        rv += (rainVol - rv) * 0.0001f;
        float wl_ = loopAt(wind, &pWind, &r2);
        L += wl_ * 2 * wv * (1 - 0.4f * wside); R += r2 * 2 * wv * (1 + 0.4f * wside);
        float rl = loopAt(rain, &pRain, &r2);
        if (rv > 0.002f) { L += rl * rv; R += r2 * rv; }

        /* nearby stream: volume and side come from the game, smoothed here */
        bv += (streamVol - bv) * 0.0002f;
        bpan += (streamPan - bpan) * 0.0005f;
        float s = loopAt(brook, &pBrook, &r2) * bv;
        if (bv > 0.0005f) {
            float pa = (bpan + 1) * PI_ / 4;
            L += s * cosf(pa) * 1.4142f; R += s * sinf(pa) * 1.4142f;
            wet += s * 0.2f;
        }

        /* crickets: two, fixed in the grass, chirping in groups */
        for (int c = 0; c < 2; c++) {
            float ch = loopAt(crk[c], &pCrk[c], &r2);
            L += ch * crG[c][0]; R += ch * crG[c][1];
        }

        L *= ambVol; R *= ambVol; wet *= ambVol;     /* drone, wind, rain, stream, crickets */

        /* voices */
        for (int k = 0; k < NVOICE; k++) {
            Voice *v = &voices[k];
            if (!v->active) continue;
            if (v->delay > 0) { v->delay -= dt; continue; }
            float p = v->t / v->dur;
            if (p >= 1) { v->active = 0; continue; }
            float lo, bp, hp;
            if (v->cnt++ % BLK == 0) {
                v->env = (v->t < v->att ? v->t / v->att : 1.0f) * powf(1 - p, v->curve);
                if (v->ft) svfSet(&v->flt, v->fc0 * powf(v->fc1 / v->fc0, p), v->q);
                if (v->pos) spatial(v);                    /* follows head and steps */
            }
            float s, sr;
            if (v->smp) {
                smpAt(v->smp, v->sp, 0, &s, &sr);
                v->sp += v->rate;
                if (v->pos) s = (s + sr) * 0.5f;           /* in the world: one source */
            } else {
                s = nrand();
                svfRun(&v->flt, s, &lo, &bp, &hp);
                s = v->ft == F_LP ? lo : v->ft == F_BP ? bp * 1.5f : hp;
                sr = s;
            }
            v->dl += (s - v->dl) * v->dlc;
            float o = v->dl * v->env * v->vol, oL = o, oR = o;
            if (!v->pos && v->smp && v->smp->ch == 2) oR = sr * v->env * v->vol;      /* a stereo file keeps its sides */
            if (v->pos) {                              /* far ear: arrives later and duller */
                float pl, pb, ph;
                svfRun(&v->pf, o, &pl, &pb, &ph); o += v->pk * pb;
                svfRun(&v->pn, o, &pl, &pb, &ph); o -= 0.6f * pb;
                oL = oR = o;
                v->dlb[v->dli = (v->dli + 1) & 31] = o;
                float nn = fabsf(v->itd), fr = nn - (int)nn;
                int j = v->dli - (int)nn;
                float far = v->dlb[j & 31] * (1 - fr) + v->dlb[(j - 1) & 31] * fr;
                v->sh += (far - v->sh) * v->shc;
                if (v->itd > 0) oL = v->sh; else oR = v->sh;
            }
            oL *= fxVol; oR *= fxVol; o *= fxVol;
            L += oL * v->gL * (1 - v->wet * 0.4f);
            R += oR * v->gR * (1 - v->wet * 0.4f);
            wet += o * v->wet;
            v->t += dt;
        }

        float rin = wet * 0.18f * damp;
        L += reverb(0, rin);
        R += reverb(1, rin);
        L = L / (1 + fabsf(L));                         /* soft clip */
        R = R / (1 + fabsf(R));
        out[2 * i] = (int16_t)(L * 28000 * master);
        out[2 * i + 1] = (int16_t)(R * 28000 * master);
    }
}

/* ------------------------------------------------------------------ */
/* PLAYER EFFECTS                                                      */

void sfxShot(void) {
    AL; here();
    play("shot", 1, 0.5f, 1, 0);
    wallEcho(playerX, playerZ, 0.35f, 2, 1);
    AU;
}

void sfxShotgun(void) {
    AL; here();
    play("shotgun", 1, 0.6f, 1, 0);
    wallEcho(playerX, playerZ, 0.5f, 2, 1);
    AU;
}

void sfxDryFire(void) { AL; here(); snd("dry_fire", 1); AU; }

static int reloadTag;                /* voices of the last reload, for sfxReloadStop */

void sfxReloadStop(void) {
    AL;
    for (int i = 0; i < NVOICE; i++)
        if (reloadTag && voices[i].active && voices[i].tag == reloadTag) voices[i].active = 0;   /* short clicks: the cut is not heard */
    AU;
}

void sfxReload(int weapon) {
    AL; here();
    reloadTag = ++curTag;                /* in the head: the tag only serves to find them again */
    snd(weapon == 1 ? "reload_pistol" : weapon == 2 ? "reload_shotgun" : "reload_defender", 1);
    curTag++;                            /* later sounds do not carry the reload tag */
    AU;
}

void sfxPump(void) { AL; here(); snd("pump", 1); AU; }            /* the forend racked: back, forward */
void sfxSwitch(void) { AL; here(); snd("switch", 1); AU; }       /* drawing a weapon: cloth rustle + metal */
void sfxAxe(void) { AL; here(); snd("axe", 1); AU; }             /* swing: rising whoosh */

void sfxAxeHit(float x, float z) {   /* blade into flesh */
    AL; at(x, z);
    snd("axe_hit", 1);
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxHit(float x, float y, float z) {     /* bullet into rotten flesh */
    AL; at(x, z); ctxY = y;
    snd("hit", 1);
    echoVoices(x, z, 1);
    here(); AU;
}

/* hit on a hand out of the ground (axe: axe, else bullet): at
 * grass level, bounces off nearby walls and trunks */
void sfxHandHit(float x, float y, float z, int axe) {
    AL; at(x, z); ctxY = y;
    snd(axe ? "axe_hit" : "hit", 1);
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

/* on the ground, two-handed push: effort and rustle from your mouth (you are lying),
 * and if the dog was at (x,z) the thud on the chest and a yelp. All with echo */
void sfxShove(int hit, float x, float z) {
    AL; at(playerX, playerZ); ctxY = groundH(playerX, playerZ) + 0.4f;
    snd("shove", 1);
    echoVoices(playerX, playerZ, 1);
    trunkVoices(playerX, playerZ, 2);
    if (hit) {
        at(x, z);
        snd("shove_thud", 1);
        echoVoices(x, z, 1);
        trunkVoices(x, z, 2);
    }
    here(); AU;
}

void sfxImpact(int stone, float x, float y, float z) {
    AL; at(x, z); ctxY = y;
    snd(stone ? "impact_stone" : "impact_wood", 1);              /* stone: chip and ricochet; wood: dull knock */
    here(); AU;
}

void sfxPain(void) { AL; here(); snd("pain", 1); AU; }           /* the player's "uhh" */
void sfxJump(void) { AL; here(); snd("jump", 1); AU; }

/* ground under foot: dry leaves, or snow where it has snowed */
static const char *ground(const char *leaf, const char *snow) { return indoor ? "step_stone" : wx.snowCover > 0.5f ? snow : leaf; }

void sfxLand(float hard) {
    AL; here();
    stepEcho(playerX, playerZ, 0.5f * hard, 4);
    snd(ground("land_leaf", "land_snow"), hard);
    AU;
}

void sfxStep(void) {            /* heel + dry leaves */
    AL; here();
    snd(ground("step_leaf", "step_snow"), 1);
    stepEcho(playerX, playerZ, 0.12f, 4);
    AU;
}

void sfxWade(float x, float z) {   /* step in water: splash + drops */
    AL; at(x, z);
    snd("wade", 1);
    here(); AU;
}

void sfxPickup(int type) {
    AL; here();
    snd(type == 0 ? "pickup_health" : "pickup_ammo", 1);        /* vial: glass clink + gulps; else rattling cartridges */
    AU;
}

void sfxClick(void) { AL; here(); snd("click", 1); AU; }

/* ------------------------------------------------------------------ */
/* WORLD AND MONSTERS (positional)                                     */

void sfxDoor(float x, float z) {     /* gate: stick-slip creak + bang */
    AL; at(x, z);
    snd("door", 1);
    here(); AU;
}

void sfxThunder(float vol) {
    AL; here();
    if (vol < 0.2f) vol = 0.2f;
    play("thunder", vol, 0.7f, 1, 0);
    AU;
}

void sfxGroan(int type, float x, float z) {
    char name[16];
    AL; at(x, z);
    snprintf(name, sizeof(name), "groan_%d", type >= 0 && type <= 5 ? type : 3);   /* 0 ghoul, 1 brute, 2 dog, 3 wraith, 4 crow, 5 bat */
    snd(name, 1);
    echoVoices(x, z, 1);
    if (type == 2) trunkVoices(x, z, 2);                /* growl and barks bounce among the trunks */
    here(); AU;
}

/* pouncing dog: paws scraping the takeoff, growled huff */
void sfxPounce(float x, float z) {
    AL; at(x, z);
    snd("pounce", 1);
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

/* bite: the jaws snap twice, torn flesh */
void sfxBite(float x, float z) {
    AL; at(x, z);
    snd("bite", 1);
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

/* the dog held by the neck shakes itself: hoarse growl with 6.5 Hz tremolo (the rhythm of the
 * shake), rustle of fur and claws on the ground. Repeats every 0.55 s */
void sfxShake(float x, float z) {
    AL; at(x, z);
    snd("shake", 1);
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

void sfxShriek(float x, float z) {   /* wraith shriek on attack */
    AL; at(x, z);
    snd("shriek", 1);
    echoVoices(x, z, 2);
    here(); AU;
}

void sfxMonStep(int type, float x, float z) {
    AL; at(x, z); ctxY = groundH(x, z) + 0.1f;          /* footsteps come from the feet */
    snd(type == 2 ? ground("mon_step_dog_leaf", "mon_step_dog_snow") : ground("mon_step_walk_leaf", "mon_step_walk_snow"), 1);
    stepEcho(x, z, type == 2 ? 0.07f : 0.2f, 2);      /* stepEcho puts here() back */
    AU;
}

void sfxSwingMon(float x, float z) {  /* arm/claw slicing the air */
    AL; at(x, z);
    snd("swing_mon", 1);
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxThrow(float x, float z) {     /* the ghoul hurls the skull */
    AL; at(x, z);
    snd("throw", 1);
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxSkullHit(float x, float z) {
    AL; at(x, z);
    snd("skull_hit", 1);
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxDie(int type, float x, float z) {
    char name[16];
    AL; at(x, z);
    snprintf(name, sizeof(name), "die_%d", type >= 0 && type <= 5 ? type : 0);
    snd(name, 1);
    echoVoices(x, z, 2);
    here(); AU;
}

void sfxGrab(float x, float z) {     /* hands from the earth: flying clods, roots, slimy grip */
    AL; at(x, z); ctxY = groundH(x, z) + 0.2f;
    snd("grab", 1);
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

void sfxRise(float x, float z) {     /* the earth opens, roots snapping */
    AL; at(x, z);
    snd("rise", 1);
    here(); AU;
    sfxGroan(0, x, z);
}

void sfxPortal(void) {
    AL; here();
    play("portal", 1, 0.8f, 1, 0);
    for (int k = 0; k < 3; k++) bell(midi(57 + k * 7), 2.5f, k * 0.25f);
    AU;
}
