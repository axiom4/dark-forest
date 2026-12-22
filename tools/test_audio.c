/* spatial audio test: a sound on the right is heard on the right, and if you
 * turn while it plays it moves to the left; behind an obstacle it is quieter */
#include "../src/audio.c"

float playerX, playerZ, playerYaw, musicTension, health = 100;
GameState state;
Weather wx;
Prop props[MAXPROP];
int nprop;
Mon mons[MAXMON];
int nmon;
float camY = 1.8f;
Settings cfg = {.master = 10, .effects = 10, .ambience = 10};
int indoor;
float groundH(float x, float z) { (void)x; (void)z; return 0; }
static int wall;                                /* 1 = stone ruin in the column of cells x 12..16 m */
int cellWall(int i, int j) { (void)j; return wall && i == 3; }
int cellChar(int i, int j) { return cellWall(i, j) ? 'C' : '.'; }
static int clear = 1;
int losFree(float x0, float z0, float x1, float z1) { (void)x0; (void)z0; (void)x1; (void)z1; return clear; }
bool SDL_LockAudioStream(SDL_AudioStream *d) { (void)d; return true; }
bool SDL_UnlockAudioStream(SDL_AudioStream *d) { (void)d; return true; }

/* energy left and right over `sec` seconds, minus the drone (equal on both sides) */
static void render(float sec, double *eL, double *eR) {
    static int16_t buf[2 * 1024];
    *eL = *eR = 0;
    for (int b = 0; b < (int)(sec * SR / 1024); b++) {
        audioCB(0, (Uint8 *)buf, sizeof(buf));
        for (int i = 0; i < 1024; i++) {
            float l = buf[2 * i] / 28000.0f, r = buf[2 * i + 1] / 28000.0f, m = (l + r) / 2;
            if (l != l || r != r) { printf("audio: NaN\n"); exit(1); }
            *eL += (l - m * 0.5f) * (l - m * 0.5f); *eR += (r - m * 0.5f) * (r - m * 0.5f);
        }
    }
}

static double side(float sec) {                 /* energy of L-R */
    static int16_t buf[2 * 1024];
    double e = 0;
    for (int b = 0; b < (int)(sec * SR / 1024); b++) {
        audioCB(0, (Uint8 *)buf, sizeof(buf));
        for (int i = 0; i < 1024; i++) { double d = (buf[2 * i] - buf[2 * i + 1]) / 28000.0; e += d * d; }
    }
    return e;
}

static void quiet(void) { double a, b; for (int k = 0; k < NVOICE; k++) voices[k].active = 0; render(0.3f, &a, &b); }

int main(void) {
    audioLoad();
    noteT = choirT = critterT = 1e9f;          /* no music box, choir or random calls */
    windVol = 0; wx.snowCover = 1;              /* no wind or crickets */
    double l, r, l0, r0, l1, r1;
    quiet();
    render(0.4f, &l0, &r0);                     /* drone only */

    sfxGroan(0, 6, 0);                          /* to the right (yaw 0: forward is -z, right +x) */
    render(0.4f, &l, &r);
    l -= l0; r -= r0;
    if (!(r > l * 1.5)) { printf("audio: a sound on the right is not heard on the right (L %.3f R %.3f)\n", l, r); return 1; }

    quiet();
    sfxGroan(0, 6, 0);
    playerYaw = 3.14159265f;                    /* you turn while it plays: now it is on the left */
    render(0.4f, &l1, &r1);
    l1 -= l0; r1 -= r0;
    if (!(l1 > r1 * 1.5)) { printf("audio: does not follow the head when turning (L %.3f R %.3f)\n", l1, r1); return 1; }

    quiet();
    clear = 0;                                  /* behind a tree: quieter */
    sfxGroan(0, 6, 0);
    render(0.4f, &l, &r);
    l -= l0; r -= r0;
    if (!(l + r < (l1 + r1) * 0.6)) { printf("audio: the obstacle does not attenuate (%.3f vs %.3f)\n", l + r, l1 + r1); return 1; }

    /* footstep echo: a trunk 10 m to the right answers after 2*10/343 s, from the right */
    clear = 1; playerYaw = 0; wx.snowCover = 0;
    props[0] = (Prop){PR_PINE, 0, 10, 0, 0.5f, 0, 1, 8}; nprop = 1;
    quiet();
    sfxStep();
    int echoes = 0;
    for (int k = 0; k < NVOICE; k++)
        if (voices[k].active && voices[k].pos) {
            echoes++;
            if (fabsf(voices[k].delay - 20 / 343.0f) > 0.005f || !(voices[k].gR > voices[k].gL * 1.5f)) {
                printf("audio: wrong echo (delay %.3f s, L %.2f R %.2f)\n", voices[k].delay, voices[k].gL, voices[k].gR);
                return 1;
            }
        }
    if (echoes != 2) { printf("audio: %d echo voices instead of 2\n", echoes); return 1; }
    /* monster 6 m ahead, same trunk: monster → trunk → you = 11.66 + 10, minus the 6 direct */
    quiet();
    sfxMonStep(0, 0, -6);
    echoes = 0;
    for (int k = 0; k < NVOICE; k++)
        if (voices[k].active && voices[k].pos && voices[k].sx == 10) {
            echoes++;
            float want = (sqrtf(136) + 10 - 6) / 343.0f;
            if (fabsf(voices[k].delay - want) > 0.005f || !(voices[k].gR > voices[k].gL * 1.5f)) {
                printf("audio: wrong monster echo (delay %.3f s instead of %.3f)\n", voices[k].delay, want);
                return 1;
            }
        }
    if (echoes != 2) { printf("audio: %d monster echo voices instead of 2\n", echoes); return 1; }
    /* stone wall 12 m to the right: the nearest echo returns from there after 24/343 s */
    quiet(); nprop = 0; wall = 1;
    sfxStep();
    float first = 1;
    for (int k = 0; k < NVOICE; k++)
        if (voices[k].active && voices[k].pos) {
            if (voices[k].sx < 11.9f || voices[k].sx > 12.5f || !(voices[k].gR > voices[k].gL)) {
                printf("audio: wall echo from the wrong point (x %.2f z %.2f)\n", voices[k].sx, voices[k].sz);
                return 1;
            }
            first = fminf(first, voices[k].delay);
        }
    if (fabsf(first - 24 / 343.0f) > 0.004f) { printf("audio: wall echo after %.3f s instead of %.3f\n", first, 24 / 343.0f); return 1; }
    /* moan of a monster 6 m ahead, wall 12 m to the right: every voice is
     * repeated by the wall, quieter, delayed by monster → wall → you minus 6 m */
    quiet();
    sfxGroan(0, 0, -6);
    int direct = 0, copies = 0;
    float want = (sqrtf(144 + 36) + 12 - 6) / 343.0f;
    for (int k = 0; k < NVOICE; k++) {
        if (!voices[k].active || !voices[k].pos) continue;
        if (voices[k].sx == 0) { direct++; continue; }
        copies++;
        if (voices[k].sx < 11.9f || voices[k].sx > 12.5f || voices[k].delay < want - 0.006f ||
            !(voices[k].gR > voices[k].gL)) {
            printf("audio: wrong moan echo (x %.2f delay %.3f)\n", voices[k].sx, voices[k].delay);
            return 1;
        }
    }
    if (direct == 0 || copies != direct) { printf("audio: %d moan voices, %d echo\n", direct, copies); return 1; }
    wall = 0;
    /* hands from the ground and dog 6 m ahead, trunk 10 m to the right, no
     * walls: every voice returns from the trunk, delayed by source → trunk → you minus 6 m */
    props[0] = (Prop){PR_PINE, 0, 10, 0, 0.5f, 0, 1, 8}; nprop = 1;
    for (int s = 0; s < 7; s++) {
        quiet();
        if (s == 0) sfxGrab(0, -6); else if (s == 1) sfxPounce(0, -6); else if (s == 2) sfxBite(0, -6);
        else if (s == 3) sfxHandHit(0, 0.4f, -6, 0); else if (s == 4) sfxHandHit(0, 0.4f, -6, 1); else if (s == 5) sfxShove(1, 0, -6); else sfxShake(0, -6);
        direct = copies = 0; want = (sqrtf(136) + 10 - 6) / 343.0f;
        for (int k = 0; k < NVOICE; k++) {
            if (!voices[k].active || !voices[k].pos) continue;
            if (voices[k].sx != 10) { direct++; continue; }
            copies++;
            if (voices[k].delay < want - 0.005f || !(voices[k].gR > voices[k].gL)) {
                printf("audio: wrong trunk echo (sound %d, delay %.3f)\n", s, voices[k].delay); return 1;
            }
        }
        if (direct == 0 || copies != direct) { printf("audio: sound %d: %d voices, %d trunk echo\n", s, direct, copies); return 1; }
    }
    quiet(); nprop = 0;
    sfxStep();
    for (int k = 0; k < NVOICE; k++) if (voices[k].active && voices[k].pos) { printf("audio: echo without trees\n"); return 1; }
    /* enclosed by stones: long but stable tail. The reverb differs
     * right and left, the drone does not: L-R measures the tail only */
    roomVol = 1;
    quiet(); render(1.0f, &l, &r);              /* the room closes in slowly */
    sfxShot();
    double tail0 = side(0.3f), tail1;
    render(4.0f, &l, &r);
    tail1 = side(0.3f);
    if (!(tail0 > 0 && tail1 < tail0 * 0.01)) { printf("audio: the room reverb does not die out (%.5f -> %.5f)\n", tail0, tail1); return 1; }
    roomVol = 0;
    /* three-dimensional: brighter in front, duller behind; the crow above
     * your head comes from on high, almost equal in both ears */
    quiet();
    sfxSwingMon(0, -6); float pkF = 0; for (int k = 0; k < NVOICE; k++) if (voices[k].active && voices[k].pos) pkF = voices[k].pk;
    quiet();
    sfxSwingMon(0, 6);  float pkB = 0; for (int k = 0; k < NVOICE; k++) if (voices[k].active && voices[k].pos) pkB = voices[k].pk;
    if (!(pkF > 0.5f && pkB < -0.5f)) { printf("audio: front and back are equal (%.2f %.2f)\n", pkF, pkB); return 1; }
    quiet();
    nmon = 1; mons[0].x = 0.2f; mons[0].z = -0.5f; mons[0].y = 5; mons[0].h = 0.4f;
    sfxGroan(4, 0.2f, -0.5f);
    for (int k = 0; k < NVOICE; k++)
        if (voices[k].active && voices[k].pos &&
            (voices[k].sy < 5.2f || voices[k].gR > voices[k].gL * 1.4f || voices[k].gL > voices[k].gR)) {
            printf("audio: the crow overhead does not come from above (height %.2f, L %.2f R %.2f)\n", voices[k].sy, voices[k].gL, voices[k].gR);
            return 1;
        }
    nmon = 0;
    /* bullet hitting 4 m up: the hit comes from up there */
    quiet();
    sfxHit(0, 4, -6);
    for (int k = 0; k < NVOICE; k++)
        if (voices[k].active && voices[k].pos && voices[k].sx == 0 && voices[k].sy != 4) {
            printf("audio: hit at the wrong height (%.2f instead of 4)\n", voices[k].sy); return 1;
        }

    /* knocked down: the reload goes silent, the rest keeps playing */
    quiet();
    sfxReload(2);
    sfxSwitch();
    int before = 0, after = 0;
    for (int k = 0; k < NVOICE; k++) before += voices[k].active;
    sfxReloadStop();
    for (int k = 0; k < NVOICE; k++) after += voices[k].active;
    quiet();
    sfxSwitch();
    int sw = 0;
    for (int k = 0; k < NVOICE; k++) sw += voices[k].active;
    if (after != sw || before <= after) { printf("audio: wrong reload stop (%d before, %d after, weapon switch %d)\n", before, after, sw); return 1; }
    /* a WAV whose chunk size is close to 4 GB: refused, and the walk must end (on Windows `long` wrapped and looped) */
    {
        unsigned char w[64] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x44\xac\0\0\x88\x58\1\0\2\0\x10\0JUNK\xf0\xff\xff\xff";
        FILE *f = fopen("build/bad.wav", "wb");
        fwrite(w, 1, 48, f); fwrite(w, 1, 16, f);                      /* some bytes after the huge chunk header */
        fclose(f);
        Smp bad;
        memset(&bad, 0, sizeof bad);
        if (wavLoad("build/bad.wav", &bad)) { printf("audio: a huge chunk was accepted\n"); return 1; }
        remove("build/bad.wav");
    }
    printf("audio: ok\n");
    return 0;
}
