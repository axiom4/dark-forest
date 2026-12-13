/* SYNTHESIZED AUDIO — 44.1 kHz stereo, all in real time.
 *
 * Every sound is made of "voices". A voice has:
 *   source    : sine, square, sawtooth, noise, sampled noise,
 *               glottal pulse (throat) or pulse train (creaks)
 *   pitch     : exponential glide f0→f1, vibrato, per-period jitter
 *   filter    : SVF (Zavalishin) low/band/high-pass with sweeping cutoff
 *   formants  : 3 band-passes moving from one vowel to another →
 *               believable voices (moans, growls, screams, the player in pain)
 *   envelope  : attack + power decay, tremolo (gurgle, growl)
 *   space     : source fixed in the world, recomputed as you move and
 *               turn: pan, delay and head shadow on the far ear,
 *               duller behind, distance and obstacles = quieter and duller;
 *               reverb send (snow damps it).
 *
 * Effects are layered as in real life: a gunshot = crack +
 * blast + thump + mechanism + forest echoes; a footstep = grains of
 * dry leaves + heel; and so on.
 * Ambience: crickets, wind, forest calls, drone, music box, choir,
 * hunting drums, heartbeat and panting when you are hurt.
 * Reverb: reduced Freeverb (4 damped combs + 2 all-passes per side). */
#include "forest.h"

#define SR 44100.0f
#define TAU 6.2831853f
#define PI_ 3.14159265f
#define BLK 16                   /* parameters recomputed every 16 samples */

enum { W_SINE, W_SQUARE, W_SAW, W_NOISE, W_SHN, W_GLOT, W_IMP };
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

typedef struct {
    int active, wave, cnt;
    float delay, t, dur, f0, f1, vol, att, curve;
    float vib, vibR, jit, jv;            /* vibrato, per-period jitter */
    float amD, amR;                      /* tremolo */
    float breath;                        /* noise mixed into the source */
    int ft; float fc0, fc1, q;           /* main filter */
    Svf flt;
    int form; float va[3], vb[3];        /* formants: starting → ending vowel */
    Svf fm[3];
    float ph, hold;
    float f, env;                        /* values of the current block */
    float gL, gR, wet, dlc, dl;          /* pan, reverb, distance low-pass */
    int pos; float sx, sz, occ, base;    /* source in the world (0 = in the head), behind an obstacle, volume at 1 m */
    int tag;                             /* sound it belongs to (to make its echo) */
    int amb;                             /* music & ambience volume instead of sound effects */
    float sy, pk;                        /* source height; presence: + in front, - behind */
    Svf pf, pn;                          /* outer ear: presence at 3.5 kHz, notch that rises with height */
    float itd, shc, sh, dlb[32]; int dli; /* delay and head shadow on the far ear */
} Voice;

#define NVOICE 64
static Voice voices[NVOICE];
static unsigned nseed = 22222;
static int ambVoice;                 /* set while musicEvents creates its voices */
static float nrand(void) { nseed = nseed * 1664525u + 1013904223u; return (float)(nseed >> 8) / 8388608.0f - 1.0f; }
static float urand(void) { return nrand() * 0.5f + 0.5f; }

/* voices are shared with the audio thread: sfx called by the game
 * lock the device (the SDL mutex is recursive) */
SDL_AudioDeviceID audioDev;
#define AL do { if (audioDev) SDL_LockAudioDevice(audioDev); } while (0)
#define AU do { if (audioDev) SDL_UnlockAudioDevice(audioDev); } while (0)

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

static Voice *V(int wave, float f0, float f1, float dur, float vol, float delay) {
    for (int i = 0; i < NVOICE; i++)
        if (!voices[i].active) {
            Voice *v = &voices[i];
            memset(v, 0, sizeof(*v));
            v->active = 1; v->wave = wave;
            v->f0 = f0 > 1 ? f0 : 1; v->f1 = f1 > 1 ? f1 : 1;
            v->dur = dur; v->vol = vol; v->delay = delay;
            v->att = 0.002f; v->curve = 1.5f;
            v->gL = v->gR = 1; v->wet = 0.25f;               /* in the head: centered, full */
            v->dlc = 1.0f - expf(-TAU * 18000.0f / SR);
            v->tag = curTag;
            v->amb = ambVoice;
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

static Voice *tone(int wave, float f0, float f1, float dur, float vol, float delay) {
    return V(wave, f0, f1, dur, vol, delay);
}
static Voice *nflt(int ft, float fc0, float fc1, float q, float dur, float vol, float delay) {
    Voice *v = V(W_NOISE, 100, 100, dur, vol, delay);
    v->ft = ft; v->fc0 = fc0; v->fc1 = fc1; v->q = q;
    return v;
}
static Voice *nLP(float a, float b, float dur, float vol, float delay) { return nflt(F_LP, a, b, 0.7f, dur, vol, delay); }
static Voice *nBP(float a, float b, float q, float dur, float vol, float delay) { return nflt(F_BP, a, b, q, dur, vol, delay); }
static Voice *nHP(float a, float dur, float vol, float delay) { return nflt(F_HP, a, a, 0.7f, dur, vol, delay); }

/* vowels (F1,F2,F3 in Hz) */
static const float VA[3] = {800, 1150, 2900}, VO[3] = {450, 800, 2830},
                   VU[3] = {325, 700, 2530}, VE[3] = {400, 1700, 2600},
                   VI[3] = {290, 2100, 2950}, VUH[3] = {600, 1040, 2250};

static Voice *throat(float f0, float f1, float dur, float vol, const float *a, const float *b,
                     float breath, float jit, float delay) {
    Voice *v = V(W_GLOT, f0, f1, dur, vol, delay);
    v->form = 1; v->breath = breath; v->jit = jit;
    for (int k = 0; k < 3; k++) { v->va[k] = a[k]; v->vb[k] = b[k]; }
    v->att = 0.04f; v->curve = 1.0f;
    return v;
}

/* snow packing under the foot: grains lower and denser than leaves,
 * spread over a longer time, muffled thud and sometimes the dry squeak of cold snow */
static void snowCrunch(int n, float spread, float vol, float delay) {
    float len = spread + 0.12f;
    for (int k = 0; k < n * 2 + 2; k++) {
        float t = urand();
        Voice *v = nBP(500 + urand() * 1100, 400 + urand() * 900, 4.0f, 0.008f + urand() * 0.016f,
                       vol * (0.6f + urand() * 0.6f) * (1 - t * 0.5f), delay + t * len);
        v->curve = 3; v->wet = 0.05f;
    }
    Voice *v = nLP(420, 160, 0.09f, vol * 1.2f, delay); v->curve = 1.5f;
    if (urand() < 0.6f) {
        v = tone(W_SINE, 900 + urand() * 500, 700 + urand() * 300, 0.05f + urand() * 0.04f, vol * 0.25f, delay + len * 0.5f);
        v->jit = 0.08f; v->curve = 1;
    }
}

/* dry leaf grains: many micro-crackles; where it has snowed, snow */
static void crunch(int n, float spread, float vol, float delay) {
    float sc = wx.snowCover;
    if (sc > 0.05f) snowCrunch(n, spread, vol * sc, delay);
    vol *= 1 - sc;
    if (vol < 0.005f) return;
    for (int k = 0; k < n; k++) {
        Voice *v = nBP(1800 + urand() * 3000, 1500 + urand() * 2000, 2.5f,
                       0.012f + urand() * 0.022f, vol * (0.5f + urand() * 0.6f),
                       delay + urand() * spread);
        v->curve = 2.5f; v->wet = 0.08f;
    }
}

/* ------------------------------------------------------------------ */
/* MUSIC AND AMBIENCE (audio thread, no spatial context)              */

static float droneP[3], droneLP;
static Svf wind;
static float noteT = 2, choirT = 6, critterT = 9, drumT, heartT;
static int notePos;

static const int scale[] = {0, 1, 3, 5, 7, 8, 10, 12, 13, 15};   /* phrygian */
static float midi(float n) { return 440.0f * powf(2.0f, (n - 69) / 12.0f); }

static void bell(float f, float vol, float delay) {
    Voice *v = tone(W_SINE, f, f, 2.4f, vol, delay);
    v->curve = 3; v->wet = 0.6f; v->vib = 0.002f; v->vibR = 5;
    v = tone(W_SINE, f * 2.76f, f * 2.76f, 0.9f, vol * 0.35f, delay);
    v->curve = 4; v->wet = 0.6f;
    v = tone(W_SINE, f * 5.4f, f * 5.4f, 0.25f, vol * 0.12f, delay);
    v->curve = 4; v->wet = 0.6f;
}

/* murmur of the stream: water rustle + bubbles, short sines that
 * rise in pitch and restart at random. Returns a mono sample. */
float streamVol, streamPan;
#define NBUB 10
static float brook(float time) {
    static Svf lowF, midF;
    static struct { float t, dur, f, ph, v; } bub[NBUB];
    static int cnt;
    const float dt = 1.0f / SR;
    if ((cnt++ & 63) == 0) {
        svfSet(&lowF, 420 + 90 * sinf(time * 1.7f) + 60 * sinf(time * 4.3f), 1.5f);
        svfSet(&midF, 1500 + 350 * sinf(time * 2.3f + 1) + 200 * sinf(time * 5.9f), 1.0f);
    }
    float lo, b1, b2, hp, n = nrand();
    svfRun(&lowF, n, &lo, &b1, &hp);
    svfRun(&midF, n, &lo, &b2, &hp);
    float s = b1 * 0.10f + b2 * 0.045f;
    for (int k = 0; k < NBUB; k++) {
        if ((bub[k].t += dt) >= bub[k].dur) {
            bub[k].t = -urand() * 0.25f;                       /* pause before the next one */
            bub[k].dur = 0.03f + urand() * 0.07f;
            bub[k].f = 350 + urand() * urand() * 1300;
            bub[k].v = 0.02f + 0.05f * urand() * urand();
            bub[k].ph = 0;
        }
        if (bub[k].t < 0) continue;
        float p = bub[k].t / bub[k].dur;
        bub[k].ph += bub[k].f * (1 + 0.6f * p) * dt;
        s += sinf(TAU * bub[k].ph) * bub[k].v * fminf(1, p * 8) * (1 - p) * (1 - p);
    }
    return s;
}

/* rain: different rustle left and right (so it is wide), rumble
 * underneath when heavy, single drops snapping on the leaves */
float windVol = 0.3f, rainVol, roomVol;
static void rain(float rv, float *L, float *R) {
    static Svf hiss[2], low;
    static float ca, cp;
    static int init;
    if (!init) { svfSet(&hiss[0], 3200, 0.7f); svfSet(&hiss[1], 3500, 0.7f); svfSet(&low, 800, 0.8f); init = 1; }
    float lo, bp, bp2, hp;
    svfRun(&low, nrand(), &lo, &bp2, &hp);
    float rum = bp2 * 0.07f * rv;
    svfRun(&hiss[0], nrand(), &lo, &bp, &hp); *L += (bp * 0.11f + rum) * rv;
    svfRun(&hiss[1], nrand(), &lo, &bp, &hp); *R += (bp * 0.11f + rum) * rv;
    if (urand() < rv * rv * 0.003f) { ca = 0.04f + urand() * 0.10f; cp = urand(); }
    float c = nrand() * ca;
    ca *= 0.993f;                                     /* crack of ~3 ms */
    *L += c * (1 - cp); *R += c * cp;
}

static void musicEvents(float dt) {
    here();
    noteT -= dt;
    if (noteT <= 0) {                                  /* crooked music box */
        noteT = 0.55f + urand() * 0.9f;
        notePos += (int)(urand() * 5) - 2;
        if (notePos < 0) notePos = 2;
        if (notePos > 9) notePos = 7;
        float f = midi(69 + scale[notePos]);
        bell(f, 0.06f, 0);
        if (urand() < 0.15f) bell(f * 1.4142f, 0.035f, 0.02f);   /* tritone */
        if (urand() < 0.15f) noteT += 3.0f;
    }
    choirT -= dt;
    if (choirT <= 0) {                                 /* distant choir: "oo" vowels */
        choirT = 20 + urand() * 16;
        float root = midi(urand() < 0.5f ? 57 : 56);
        const float iv[3] = {1.0f, 1.1892f, 1.4983f};
        for (int k = 0; k < 3; k++)
            for (int d = 0; d < 2; d++) {
                Voice *v = throat(root * iv[k] * (d ? 1.005f : 0.995f), root * iv[k], 8,
                                  0.018f, VO, VU, 0.15f, 0.004f, 0);
                v->att = 3.5f; v->curve = 0.6f; v->wet = 0.9f;
                v->vib = 0.006f; v->vibR = 4.5f + k;
                float p = (k - 1) * 0.6f + (d ? 0.2f : -0.2f), a = (p + 1) * PI_ / 4;
                v->gL = cosf(a) * 1.4142f; v->gR = sinf(a) * 1.4142f;
            }
    }
    critterT -= dt;
    if (critterT <= 0) {                               /* forest calls */
        critterT = 7 + urand() * 14;
        float r = urand();
        float ca = urand() * TAU, cd = 25 + urand() * 20;            /* far off, fixed in the forest: turning around you hear it move */
        atRaw(playerX + cosf(ca) * cd, playerZ + sinf(ca) * cd, 0);
        if (r < 0.35f) {                               /* owl: hoo... hooo-hoo */
            Voice *v = throat(390, 370, 0.22f, 0.08f, VU, VU, 0.3f, 0.002f, 0);
            v->att = 0.05f;
            v = throat(380, 340, 0.55f, 0.08f, VU, VO, 0.3f, 0.002f, 0.38f);
            v->att = 0.08f;
            v = throat(360, 330, 0.2f, 0.06f, VU, VU, 0.3f, 0.002f, 1.0f);
        } else if (r < 0.65f) {                        /* crow: caw caw */
            for (int k = 0; k < 2 + (urand() < 0.5f); k++) {
                Voice *v = throat(520, 430, 0.24f, 0.06f, VA, VE, 0.55f, 0.15f, k * 0.38f);
                v->amD = 0.6f; v->amR = 55; v->att = 0.01f;
            }
        } else {                                       /* distant howl */
            Voice *v = throat(300, 520, 1.1f, 0.05f, VU, VO, 0.25f, 0.01f, 0);
            v->att = 0.5f; v->curve = 0.3f; v->wet = 0.9f; v->vib = 0.015f; v->vibR = 5;
            v = throat(520, 260, 1.9f, 0.05f, VO, VU, 0.25f, 0.01f, 1.05f);
            v->wet = 0.9f; v->vib = 0.02f; v->vibR = 5;
        }
        here();
    }
    if (musicTension > 0.3f) {                         /* hunting drums */
        drumT -= dt;
        if (drumT <= 0) {
            drumT = 0.5f;
            float v = 0.25f * musicTension;
            tone(W_SINE, 95, 40, 0.4f, v, 0);
            nLP(1200, 300, 0.1f, v * 0.4f, 0);
            if (urand() < 0.3f) tone(W_SINE, 95, 40, 0.3f, v * 0.6f, 0.25f);
        }
    }
    if (state == ST_PLAY && health > 0 && health < 35) {   /* heartbeat + panting */
        heartT -= dt;
        if (heartT <= 0) {
            heartT = 0.8f;
            tone(W_SINE, 55, 38, 0.13f, 0.5f, 0);
            nLP(160, 80, 0.1f, 0.3f, 0);
            tone(W_SINE, 50, 36, 0.11f, 0.35f, 0.2f);
            Voice *v = nBP(900, 700, 1.2f, 0.5f, 0.06f, 0.35f);   /* breath */
            v->att = 0.2f; v->curve = 1;
        }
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

void audioCB(void *u, Uint8 *stream, int len) {
    (void)u;
    int16_t *out = (int16_t *)stream;
    int n = len / 4;                              /* 16-bit stereo */
    const float dt = 1.0f / SR;
    ambVoice = 1;
    musicEvents(n * dt);
    ambVoice = 0;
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
        float g = 3.0f / (1 + d * 0.25f) * fmaxf(0, 1 - 3 * rainVol - 2 * wx.snowCover);
        crG[c][0] = cosf(pa) * g; crG[c][1] = sinf(pa) * g;
    }
    float damp = 1 - 0.45f * wx.snowCover;            /* snow absorbs the forest echo */
    /* enclosed by ruins: more reverb and a longer tail, like in a cave */
    static float room;
    room += (roomVol - room) * fminf(1, n * dt * 2);
    combFb = 0.84f + 0.1f * room;
    damp *= 1 + 2.5f * room;
    static float time;
    static int windInit;
    if (!windInit) { svfSet(&wind, 500, 1.5f); windInit = 1; }

    for (int i = 0; i < n; i++) {
        time += dt;
        float L = 0, R = 0, wet = 0;

        /* drone */
        float sw = 0;
        const float df[3] = {55.0f, 55.3f, 82.4f};
        for (int k = 0; k < 3; k++) {
            droneP[k] += df[k] * dt;
            if (droneP[k] >= 1) droneP[k] -= 1;
            sw += droneP[k] * 2 - 1;
        }
        float cut = 0.003f + 0.002f * sinf(time * 0.13f);
        droneLP += (sw - droneLP) * cut;
        float dr = droneLP * 0.14f * (0.6f + 0.4f * sinf(time * 0.07f));
        L += dr; R += dr;

        /* wind: band-pass that moves and rises in pitch with the weather gusts */
        static float wv, rv;
        wv += (windVol - wv) * 0.0001f;
        rv += (rainVol - rv) * 0.0001f;
        if ((i & 63) == 0)
            svfSet(&wind, 300 + 250 * sinf(time * 0.21f) + 120 * sinf(time * 0.53f) + wv * 450, 1.2f);
        float lo, bp, hp;
        svfRun(&wind, nrand(), &lo, &bp, &hp);
        float gust = wv * (0.8f + 0.2f * sinf(time * 0.7f));
        L += bp * 0.12f * gust * (1 - 0.4f * wside + 0.15f * sinf(time * 0.3f));
        R += bp * 0.12f * gust * (1 + 0.4f * wside - 0.15f * sinf(time * 0.3f));
        if (rv > 0.002f) rain(rv, &L, &R);

        /* nearby stream: volume and side come from the game, smoothed here */
        static float bv, bpan;
        bv += (streamVol - bv) * 0.0002f;
        bpan += (streamPan - bpan) * 0.0005f;
        if (bv > 0.0005f) {
            float s = brook(time) * bv, pa = (bpan + 1) * PI_ / 4;
            L += s * cosf(pa) * 1.4142f; R += s * sinf(pa) * 1.4142f;
            wet += s * 0.2f;
        }

        /* crickets: two, fixed in the grass, chirping in groups */
        for (int c = 0; c < 2; c++) {
            float tt = time * (c ? 1.07f : 1.0f) + c * 3.3f;
            float grp = fmodf(tt, 1.6f + c * 0.4f);
            float on = grp < 0.45f && fmodf(tt * 28, 1.0f) < 0.55f;
            float ch = sinf(TAU * (4400 + c * 300) * time) * on * 0.012f;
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
            if (v->cnt++ % BLK == 0) {
                float f = v->f0 * powf(v->f1 / v->f0, p);
                if (v->vib > 0) f *= 1 + v->vib * sinf(TAU * v->vibR * v->t);
                v->f = f;
                v->env = (v->t < v->att ? v->t / v->att : 1.0f) * powf(1 - p, v->curve);
                if (v->amD > 0) v->env *= 1 - v->amD * (0.5f + 0.5f * sinf(TAU * v->amR * v->t));
                if (v->ft) svfSet(&v->flt, v->fc0 * powf(v->fc1 / v->fc0, p), v->q);
                if (v->pos) spatial(v);                    /* follows head and steps */
                if (v->form)
                    for (int q = 0; q < 3; q++)
                        svfSet(&v->fm[q], v->va[q] + (v->vb[q] - v->va[q]) * p, 9 + q * 3);
            }
            float f = v->f * (1 + v->jv);
            float ph0 = v->ph;
            v->ph += f * dt;
            int wrap = v->ph >= 1;
            if (wrap) { v->ph -= floorf(v->ph); v->jv = nrand() * v->jit; }
            float s;
            switch (v->wave) {
            case W_SINE:   s = sinf(TAU * v->ph); break;
            case W_SQUARE: s = v->ph < 0.5f ? 1.0f : -1.0f; break;
            case W_SAW:    s = v->ph * 2 - 1; break;
            case W_NOISE:  s = nrand(); break;
            case W_SHN:    if (v->ph < ph0) v->hold = nrand(); s = v->hold; break;
            case W_GLOT:   /* glottal pulse: slow opening, abrupt closing */
                s = v->ph < 0.6f ? 0.5f * (1 - cosf(PI_ * v->ph / 0.6f))
                                 : cosf(PI_ * (v->ph - 0.6f) / 0.8f);
                s = s * 2 - 0.6f;
                break;
            default:       s = v->ph < 0.03f ? 1.0f : 0.0f; break;   /* W_IMP */
            }
            if (v->breath > 0) s = s * (1 - v->breath) + nrand() * v->breath;
            if (v->ft) {
                svfRun(&v->flt, s, &lo, &bp, &hp);
                s = v->ft == F_LP ? lo : v->ft == F_BP ? bp * 1.5f : hp;
            }
            if (v->form) {
                float o = 0, b2;
                static const float fg[3] = {1.0f, 0.55f, 0.25f};
                for (int q = 0; q < 3; q++) { svfRun(&v->fm[q], s, &lo, &b2, &hp); o += b2 * fg[q]; }
                s = o * 1.6f;
            }
            v->dl += (s - v->dl) * v->dlc;
            float o = v->dl * v->env * v->vol, oL = o, oR = o;
            if (v->pos) {                              /* far ear: arrives later and duller */
                float pl, pb, ph;
                svfRun(&v->pf, o, &pl, &pb, &ph); o += v->pk * pb;
                svfRun(&v->pn, o, &pl, &pb, &ph); o -= 0.6f * pb;
                oL = oR = o;
                v->dlb[v->dli = (v->dli + 1) & 31] = o;
                float n = fabsf(v->itd), fr = n - (int)n;
                int j = v->dli - (int)n;
                float far = v->dlb[j & 31] * (1 - fr) + v->dlb[(j - 1) & 31] * fr;
                v->sh += (far - v->sh) * v->shc;
                if (v->itd > 0) oL = v->sh; else oR = v->sh;
            }
            float bus = v->amb ? ambVol : fxVol;
            oL *= bus; oR *= bus; o *= bus;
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
    Voice *v = nHP(2500, 0.03f, 0.9f, 0); v->curve = 2;              /* crack */
    v = nLP(3500, 350, 0.24f, 1.0f, 0); v->curve = 3;                  /* blast */
    tone(W_SINE, 120, 45, 0.16f, 0.8f, 0);                             /* thump */
    nBP(4500, 4500, 6, 0.012f, 0.3f, 0.06f);                           /* slide */
    nBP(3800, 3800, 6, 0.012f, 0.25f, 0.095f);
    v = nLP(900, 300, 0.35f, 0.22f, 0.17f); v->wet = 0.9f;             /* forest echo */
    v = nLP(700, 250, 0.4f, 0.1f, 0.4f); v->wet = 0.9f;
    v = tone(W_SINE, 5200, 5100, 0.04f, 0.04f, 0.5f); v->curve = 4;    /* casing */
    wallEcho(playerX, playerZ, 0.35f, 2, 1);
    AU;
}

void sfxShotgun(void) {
    AL; here();
    Voice *v = nHP(2000, 0.04f, 1.0f, 0); v->curve = 2;
    v = nLP(2600, 180, 0.55f, 1.3f, 0); v->curve = 2.5f;
    tone(W_SINE, 85, 32, 0.38f, 1.0f, 0);
    v = nLP(700, 200, 0.5f, 0.35f, 0.2f); v->wet = 0.95f;
    v = nLP(500, 160, 0.6f, 0.16f, 0.52f); v->wet = 0.95f;
    wallEcho(playerX, playerZ, 0.5f, 2, 1);
    AU;
}

void sfxDryFire(void) { AL; here(); nBP(4200, 4200, 8, 0.012f, 0.35f, 0); nBP(2500, 2500, 6, 0.01f, 0.15f, 0.02f); AU; }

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
    if (weapon == 1) {          /* pistol: 1.4s, synced with the animation */
        nBP(3500, 3500, 8, 0.015f, 0.3f, 0.12f);                    /* release */
        nBP(1800, 900, 3, 0.12f, 0.15f, 0.18f);                     /* magazine out */
        Voice *v = nBP(700, 400, 2, 0.2f, 0.1f, 0.4f); v->att = 0.05f; /* pocket */
        nBP(1500, 2500, 3, 0.09f, 0.15f, 0.72f);                    /* magazine in */
        nBP(3200, 3200, 8, 0.015f, 0.4f, 0.8f);
        tone(W_SINE, 300, 200, 0.03f, 0.15f, 0.8f);
        nBP(2600, 1500, 4, 0.08f, 0.25f, 1.02f);                    /* slide back */
        nBP(3000, 3000, 7, 0.015f, 0.45f, 1.12f);                   /* slide forward */
        tone(W_SINE, 220, 160, 0.04f, 0.2f, 1.12f);
    } else if (weapon == 2) {   /* shotgun: 1.8s */
        nBP(1800, 1800, 5, 0.03f, 0.5f, 0.12f);                     /* opening */
        Voice *v = nBP(900, 700, 6, 0.12f, 0.12f, 0.14f); v->att = 0.03f;
        for (int k = 0; k < 2; k++) {                                /* spent shells ejected */
            tone(W_SINE, 1800 + k * 300, 1700 + k * 300, 0.06f, 0.12f, 0.42f + k * 0.05f);
            nBP(2500, 2500, 4, 0.02f, 0.15f, 0.42f + k * 0.05f);
        }
        crunch(4, 0.15f, 0.05f, 0.75f);                              /* they fall on the leaves */
        nBP(1300, 800, 3, 0.07f, 0.25f, 0.9f);                       /* cartridges in */
        nBP(1300, 800, 3, 0.07f, 0.25f, 1.15f);
        nBP(1500, 1500, 4, 0.04f, 0.7f, 1.5f);                        /* sharp closing */
        tone(W_SINE, 180, 120, 0.06f, 0.35f, 1.5f);
    }
    curTag++;                            /* later sounds do not carry the reload tag */
    AU;
}

void sfxSwitch(void) {          /* drawing a weapon: cloth rustle + metal */
    AL; here();
    Voice *v = nBP(1200, 800, 1, 0.2f, 0.1f, 0); v->att = 0.06f;
    nBP(3500, 3500, 6, 0.015f, 0.15f, 0.18f);
    AU;
}

void sfxAxe(void) {             /* swing: rising whoosh */
    AL; here();
    Voice *v = nBP(300, 1500, 2.5f, 0.3f, 0.5f, 0); v->att = 0.13f; v->curve = 2;
    AU;
}

static void axeVoices(void) {
    tone(W_SINE, 150, 65, 0.1f, 0.8f, 0);
    Voice *v = nLP(1600, 300, 0.12f, 0.7f, 0); v->curve = 2;
    nBP(700, 250, 5, 0.2f, 0.45f, 0.01f);
}
static void hitVoices(void) {
    nBP(900, 300, 4, 0.13f, 0.55f, 0);
    nLP(600, 200, 0.07f, 0.4f, 0);
}

void sfxAxeHit(float x, float z) {   /* blade into flesh */
    AL; at(x, z);
    axeVoices();
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxHit(float x, float y, float z) {     /* bullet into rotten flesh */
    AL; at(x, z); ctxY = y;
    hitVoices();
    echoVoices(x, z, 1);
    here(); AU;
}

/* hit on a hand out of the ground (axe: axe, else bullet): at
 * grass level, bounces off nearby walls and trunks */
void sfxHandHit(float x, float y, float z, int axe) {
    AL; at(x, z); ctxY = y;
    if (axe) axeVoices(); else hitVoices();
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

/* on the ground, two-handed push: effort and rustle from your mouth (you are lying),
 * and if the dog was at (x,z) the thud on the chest and a yelp. All with echo */
void sfxShove(int hit, float x, float z) {
    AL; at(playerX, playerZ); ctxY = groundH(playerX, playerZ) + 0.4f;
    Voice *v = nBP(1300, 1000, 2, 0.13f, 0.12f, 0); v->att = 0.03f;
    crunch(5, 0.04f, 0.08f, 0);
    echoVoices(playerX, playerZ, 1);
    trunkVoices(playerX, playerZ, 2);
    if (hit) {
        at(x, z);
        tone(W_SINE, 110, 60, 0.12f, 0.6f, 0);
        v = nLP(500, 200, 0.1f, 0.4f, 0); v->curve = 2;
        v = throat(520, 330, 0.18f, 0.35f, VI, VUH, 0.3f, 0.05f, 0.04f); v->att = 0.005f;
        echoVoices(x, z, 1);
        trunkVoices(x, z, 2);
    }
    here(); AU;
}

void sfxImpact(int stone, float x, float y, float z) {
    AL; at(x, z); ctxY = y;
    if (stone) {                                     /* stone: chip and ricochet */
        nHP(3000, 0.03f, 0.45f, 0);
        if (urand() < 0.45f) {
            Voice *v = tone(W_SINE, 3400, 1300, 0.35f, 0.1f, 0.02f);
            v->vib = 0.02f; v->vibR = 40; v->wet = 0.6f;
        }
    } else {                                         /* wood: dull knock */
        nBP(850, 700, 9, 0.07f, 0.5f, 0);
        tone(W_SINE, 420, 300, 0.05f, 0.25f, 0);
        crunch(2, 0.1f, 0.05f, 0.05f);
    }
    here(); AU;
}

void sfxPain(void) {            /* the player's "uhh" */
    AL; here();
    Voice *v = throat(150, 105, 0.32f, 0.5f, VUH, VU, 0.25f, 0.03f, 0);
    v->att = 0.02f; v->curve = 1.2f;
    v = nBP(1000, 700, 1, 0.3f, 0.1f, 0.05f); v->att = 0.05f;
    AU;
}

void sfxJump(void) {
    AL; here();
    Voice *v = nBP(1300, 1000, 2, 0.13f, 0.12f, 0); v->att = 0.03f;   /* effort */
    crunch(5, 0.04f, 0.08f, 0);
    AU;
}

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

void sfxLand(float hard) {
    AL; here();
    stepEcho(playerX, playerZ, 0.5f * hard, 4);
    Voice *v = nLP(320, 80, 0.14f, 0.6f * hard, 0); v->curve = 2;
    tone(W_SINE, 70, 40, 0.1f, 0.5f * hard, 0);
    crunch(8, 0.05f, 0.1f, 0);
    AU;
}

void sfxStep(void) {            /* heel + dry leaves */
    AL; here();
    Voice *v = nLP(260, 120, 0.05f, 0.14f, 0); v->curve = 2;
    crunch(5, 0.07f, 0.08f, 0.01f);
    stepEcho(playerX, playerZ, 0.12f, 4);
    AU;
}

void sfxWade(float x, float z) {   /* step in water: splash + drops */
    AL; at(x, z);
    Voice *v = nBP(500, 1400, 1.2f, 0.22f, 0.22f, 0); v->att = 0.04f;
    v = nLP(300, 120, 0.08f, 0.2f, 0); v->curve = 2;
    for (int k = 0; k < 3; k++) tone(W_SINE, 600 + urand() * 500, 1300, 0.035f, 0.05f, 0.08f + urand() * 0.15f);
    here(); AU;
}

void sfxPickup(int type) {
    AL; here();
    if (type == 0) {            /* vial: glass clink + gulps */
        Voice *v = tone(W_SINE, 2900, 2900, 0.15f, 0.2f, 0); v->curve = 3;
        v = tone(W_SINE, 4350, 4350, 0.1f, 0.12f, 0); v->curve = 3;
        for (int k = 0; k < 3; k++) {
            v = tone(W_SINE, 330, 820, 0.07f, 0.25f, 0.25f + k * 0.17f);
            v->att = 0.01f; v->curve = 1;
        }
    } else {                    /* rattling cartridges */
        for (int k = 0; k < 7; k++) nBP(3200 + urand() * 2000, 3000, 8, 0.015f, 0.25f, urand() * 0.28f);
        nLP(500, 200, 0.08f, 0.3f, 0);
    }
    AU;
}

void sfxClick(void) { AL; here(); nBP(3800, 3800, 8, 0.012f, 0.2f, 0); AU; }

/* ------------------------------------------------------------------ */
/* WORLD AND MONSTERS (positional)                                     */

void sfxDoor(float x, float z) {     /* gate: stick-slip creak + bang */
    AL; at(x, z);
    Voice *v = tone(W_IMP, 32, 45, 1.2f, 1.4f, 0);
    v->jit = 0.45f; v->ft = F_BP; v->fc0 = 950; v->fc1 = 800; v->q = 12; v->curve = 0.6f;
    v = tone(W_IMP, 33, 44, 1.2f, 0.8f, 0);
    v->jit = 0.45f; v->ft = F_BP; v->fc0 = 2300; v->fc1 = 2000; v->q = 14; v->curve = 0.6f;
    nBP(1200, 1100, 6, 0.09f, 0.4f, 1.15f);
    tone(W_SINE, 120, 90, 0.12f, 0.3f, 1.15f);
    here(); AU;
}

void sfxThunder(float vol) {
    AL; here();
    if (vol < 0.2f) vol = 0.2f;
    for (int k = 0; k < 6; k++) nHP(1500, 0.03f + urand() * 0.06f, 0.35f * vol, urand() * 0.3f);
    Voice *v = nLP(220, 55, 4.0f, 1.2f * vol, 0.05f);
    v->att = 0.15f; v->curve = 1.2f; v->amD = 0.5f; v->amR = 3; v->wet = 0.7f;
    v = tone(W_SINE, 42, 30, 3.0f, 0.3f * vol, 0.1f); v->att = 0.3f;
    AU;
}

void sfxGroan(int type, float x, float z) {
    AL; at(x, z);
    Voice *v;
    switch (type) {
    case 0:                                             /* ghoul: gurgling moan */
        v = throat(85 + urand() * 20, 72, 0.9f + urand() * 0.5f, 0.4f, VO, VA, 0.35f, 0.08f, 0);
        v->vib = 0.03f; v->vibR = 5; v->att = 0.15f; v->curve = 0.9f;
        v = nLP(500, 300, 0.8f, 0.18f, 0.1f); v->amD = 0.9f; v->amR = 18;
        break;
    case 1:                                             /* brute: chest roar */
        v = throat(64, 50, 1.4f, 0.5f, VA, VU, 0.3f, 0.1f, 0);
        v->att = 0.12f; v->curve = 0.8f;
        v = tone(W_SAW, 32, 25, 1.2f, 0.18f, 0);
        v->ft = F_LP; v->fc0 = 220; v->fc1 = 150; v->q = 0.8f; v->att = 0.12f;
        break;
    case 2:                                             /* dog: growl + barks */
        v = throat(150, 135, 0.7f, 0.32f, VA, VE, 0.4f, 0.12f, 0);
        v->amD = 0.8f; v->amR = 28; v->att = 0.08f;
        if (urand() < 0.6f)
            for (int k = 0; k < 2; k++) {
                v = throat(400, 240, 0.14f, 0.55f, VA, VUH, 0.3f, 0.06f, 0.75f + k * 0.22f);
                v->att = 0.005f; v->curve = 1.5f;
            }
        break;
    case 4:                                             /* crow: hoarse caws */
        for (int k = 0, n = 2 + (urand() < 0.5f); k < n; k++) {
            v = throat(620 + urand() * 80, 430, 0.22f, 0.5f, VA, VA, 0.75f, 0.1f, k * 0.28f);
            v->att = 0.01f; v->curve = 1.2f;
        }
        break;
    case 5:                                             /* bat: burst of sharp squeaks */
        for (int k = 0, n = 4 + (int)(urand() * 4); k < n; k++) {
            v = tone(W_SAW, 3400 + urand() * 1400, 2300, 0.045f, 0.07f, k * (0.05f + urand() * 0.04f));
            v->ft = F_LP; v->fc0 = 6000; v->fc1 = 4000; v->q = 0.7f; v->att = 0.003f;
        }
        v = nBP(5000, 3500, 6, 0.3f, 0.05f, 0); v->amD = 0.9f; v->amR = 40;   /* fluttering */
        break;
    default:                                            /* wraith */
        v = throat(200, 180, 1.0f, 0.5f, VE, VA, 1.0f, 0, 0);
        v->att = 0.1f;
        v = tone(W_SINE, 1100, 700, 1.0f, 0.07f, 0);
        v->vib = 0.04f; v->vibR = 7; v->wet = 0.9f;
        break;
    }
    echoVoices(x, z, 1);
    if (type == 2) trunkVoices(x, z, 2);                /* growl and barks bounce among the trunks */
    here(); AU;
}

/* pouncing dog: paws scraping the takeoff, growled huff */
void sfxPounce(float x, float z) {
    AL; at(x, z);
    crunch(4, 0.04f, 0.12f, 0);
    Voice *v = nBP(700, 1600, 1.2f, 0.18f, 0.3f, 0.02f); v->att = 0.02f; v->curve = 2;
    v = throat(190, 260, 0.3f, 0.45f, VA, VE, 0.5f, 0.12f, 0.03f); v->amD = 0.7f; v->amR = 30; v->att = 0.02f;
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

/* bite: the jaws snap twice, torn flesh */
void sfxBite(float x, float z) {
    AL; at(x, z);
    for (int k = 0; k < 2; k++) nBP(1800, 1400, 6, 0.025f, 0.45f, k * 0.11f);
    Voice *v = nBP(600, 300, 2, 0.2f, 0.3f, 0.05f); v->att = 0.02f;
    v = throat(160, 120, 0.4f, 0.4f, VA, VUH, 0.4f, 0.1f, 0); v->amD = 0.8f; v->amR = 26;
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

/* the dog held by the neck shakes itself: hoarse growl with 6.5 Hz tremolo (the rhythm of the
 * shake, monHeld), rustle of fur and claws on the ground. Repeats every 0.55 s */
void sfxShake(float x, float z) {
    AL; at(x, z);
    Voice *v = throat(140, 105, 0.5f, 0.34f, VUH, VA, 0.6f, 0.15f, 0);
    v->amD = 0.7f; v->amR = 6.5f;
    v = nBP(900, 500, 1.5f, 0.45f, 0.16f, 0);
    v->amD = 0.8f; v->amR = 6.5f;
    crunch(3, 0.35f, 0.05f, 0.05f);
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

void sfxShriek(float x, float z) {   /* wraith shriek on attack */
    AL; at(x, z);
    Voice *v = throat(260, 220, 0.9f, 0.6f, VI, VA, 0.9f, 0, 0);
    v->att = 0.05f;
    v = tone(W_SINE, 1500, 650, 0.9f, 0.1f, 0);
    v->vib = 0.05f; v->vibR = 9; v->att = 0.05f; v->wet = 0.9f;
    echoVoices(x, z, 2);
    here(); AU;
}

void sfxMonStep(int type, float x, float z) {
    AL; at(x, z); ctxY = groundH(x, z) + 0.1f;          /* footsteps come from the feet */
    if (type == 2) crunch(3, 0.05f, 0.07f, 0);          /* quick paws */
    else {                                              /* dragged foot */
        Voice *v = nBP(600, 380, 1.5f, 0.28f, 0.16f, 0); v->att = 0.1f;
        v = nLP(240, 100, 0.06f, 0.2f, 0); v->curve = 2;
        crunch(3, 0.15f, 0.06f, 0.02f);
    }
    stepEcho(x, z, type == 2 ? 0.07f : 0.2f, 2);      /* stepEcho puts here() back */
    AU;
}

void sfxSwingMon(float x, float z) {  /* arm/claw slicing the air */
    AL; at(x, z);
    Voice *v = nBP(250, 900, 2, 0.25f, 0.35f, 0); v->att = 0.1f; v->curve = 2;
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxThrow(float x, float z) {     /* the ghoul hurls the skull */
    AL; at(x, z);
    Voice *v = throat(110, 80, 0.4f, 0.4f, VA, VUH, 0.4f, 0.1f, 0);
    v->att = 0.05f;
    v = nBP(500, 2000, 1.5f, 0.5f, 0.35f, 0.1f); v->att = 0.15f;
    nHP(4000, 0.4f, 0.06f, 0.1f);
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxSkullHit(float x, float z) {
    AL; at(x, z);
    Voice *v = nLP(1600, 200, 0.4f, 0.55f, 0); v->curve = 2;
    for (int k = 0; k < 4; k++) nHP(3000, 0.02f, 0.15f, urand() * 0.15f);
    echoVoices(x, z, 1);
    here(); AU;
}

void sfxDie(int type, float x, float z) {
    AL; at(x, z);
    Voice *v;
    if (type == 3) {                                    /* the wraith dissolves */
        v = throat(300, 90, 1.4f, 0.55f, VI, VU, 0.9f, 0, 0);
        v = nBP(400, 3000, 1.5f, 1.5f, 0.25f, 0.1f); v->att = 0.5f; v->wet = 0.95f;
    } else if (type == 4) {                             /* shriek, wing flutter, thud */
        v = throat(800, 350, 0.45f, 0.55f, VA, VU, 0.8f, 0.1f, 0);
        v = nBP(900, 400, 2, 0.35f, 0.25f, 0.1f); v->amD = 0.9f; v->amR = 22;
        v = nLP(260, 80, 0.15f, 0.35f, 0.7f); v->curve = 2;
    } else if (type == 5) {                             /* screech, flapping wings, light thud */
        v = tone(W_SAW, 4200, 1600, 0.4f, 0.1f, 0);
        v->ft = F_LP; v->fc0 = 7000; v->fc1 = 3000; v->q = 0.7f; v->att = 0.005f;
        v = nBP(1200, 500, 2, 0.4f, 0.22f, 0.05f); v->amD = 0.9f; v->amR = 30;
        v = nLP(300, 90, 0.12f, 0.25f, 0.6f); v->curve = 2;
    } else if (type == 2) {                             /* yelp + yelps + thud */
        v = throat(650, 320, 0.3f, 0.5f, VI, VA, 0.3f, 0.05f, 0);
        v = throat(420, 300, 0.5f, 0.25f, VU, VU, 0.4f, 0.08f, 0.35f);
        v = nLP(300, 80, 0.2f, 0.5f, 0.55f); v->curve = 2;
        tone(W_SINE, 60, 40, 0.15f, 0.4f, 0.55f);
    } else {                                            /* fading death rattle */
        float f = type == 1 ? 80 : 110;
        v = throat(f, f * 0.42f, 1.6f, 0.65f, VA, VU, 0.4f, 0.12f, 0);
        v->curve = 1;
        v = nLP(350, 200, 1.2f, 0.2f, 0.4f); v->amD = 0.9f; v->amR = 12;
        v = nLP(300, 80, 0.22f, 0.7f, 0.9f); v->curve = 2;   /* the body falls */
        tone(W_SINE, 60, 38, 0.16f, 0.5f, 0.9f);
        crunch(6, 0.08f, 0.1f, 0.9f);
    }
    echoVoices(x, z, 2);
    here(); AU;
}

void sfxGrab(float x, float z) {     /* hands from the earth: flying clods, roots, slimy grip */
    AL; at(x, z); ctxY = groundH(x, z) + 0.2f;
    for (int k = 0; k < 6; k++) {
        Voice *v = nLP(300 + urand() * 400, 150, 0.06f + urand() * 0.1f, 0.3f + urand() * 0.2f, urand() * 0.25f);
        v->curve = 2;
    }
    nBP(2500, 2500, 8, 0.02f, 0.35f, 0.05f);
    nBP(2000, 2000, 8, 0.02f, 0.3f, 0.15f);
    Voice *v = nBP(500, 250, 3, 0.25f, 0.35f, 0.3f); v->att = 0.05f;   /* the grip: wet flesh */
    echoVoices(x, z, 1);
    trunkVoices(x, z, 2);
    here(); AU;
}

void sfxRise(float x, float z) {     /* the earth opens, roots snapping */
    AL; at(x, z);
    for (int k = 0; k < 9; k++) {
        Voice *v = nLP(300 + urand() * 400, 150, 0.08f + urand() * 0.15f, 0.25f + urand() * 0.2f,
                       urand() * 1.3f);
        v->curve = 2;
    }
    for (int k = 0; k < 3; k++) nBP(2500, 2500, 8, 0.02f, 0.3f, urand() * 1.0f);
    here(); AU;
    sfxGroan(0, x, z);
}

void sfxPortal(void) {
    AL; here();
    Voice *v = nBP(200, 4000, 1.2f, 2.0f, 0.35f, 0); v->att = 1.0f; v->curve = 1; v->wet = 0.8f;
    for (int k = 0; k < 3; k++) bell(midi(57 + k * 7), 0.15f, k * 0.25f);
    AU;
}
