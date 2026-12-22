/* Renders every sound of tools/audio_synth.c as a WAV file in assets/audio/ (the game plays those files,
 * see src/audio.c): sfx/ = effects, music/ = music and heartbeat, ambience/ = loops and calls.
 * Everything is dry (no space, no reverb), 16-bit 44.1 kHz; mono unless it says otherwise.
 * Several takes of the same sound are written as name_0, name_1... and the game picks one at random.
 * make audio  ->  assets/audio/... (or: build/export_audio <folder>) */
#include "audio_synth.c"
#include <sys/stat.h>

float playerX, playerZ, playerYaw, musicTension, health = 100;
GameState state;
Weather wx;
Prop props[MAXPROP];
int nprop;
Mon mons[MAXMON];
int nmon;
float camY = 1.8f;
Settings cfg = {.master = 10, .effects = 10, .ambience = 10};
float groundH(float x, float z) { (void)x; (void)z; return 0; }
int cellWall(int i, int j) { (void)i; (void)j; return 0; }
int cellChar(int i, int j) { (void)i; (void)j; return '.'; }
int losFree(float x0, float z0, float x1, float z1) { (void)x0; (void)z0; (void)x1; (void)z1; return 1; }
bool SDL_LockAudioStream(SDL_AudioStream *d) { (void)d; return true; }
bool SDL_UnlockAudioStream(SDL_AudioStream *d) { (void)d; return true; }

static const char *outDir = "assets/audio";
static int failed;

static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }               /* little-endian CPU, like the game */
static void put16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }

/* n frames from the synthesizer: L, R (freshly allocated) */
static void render(float sec, int16_t **L, int16_t **R, int *n) {
    static int16_t buf[2 * 1024];
    int blocks = (int)(sec * SR) / 1024 + 1;
    *n = blocks * 1024;
    *L = malloc(*n * 2); *R = malloc(*n * 2);
    for (int b = 0; b < blocks; b++) {
        audioCB(0, (Uint8 *)buf, sizeof(buf));
        for (int i = 0; i < 1024; i++) { (*L)[b * 1024 + i] = buf[2 * i]; (*R)[b * 1024 + i] = buf[2 * i + 1]; }
    }
}

static void write(const char *sub, const char *name, const int16_t *L, const int16_t *R, int n, int trim) {
    char dir[256], path[300];
    snprintf(dir, sizeof(dir), "%s/%s", outDir, sub);
    mkdir(outDir, 0755); mkdir(dir, 0755);
    snprintf(path, sizeof(path), "%s/%s.wav", dir, name);
    if (trim) {                                          /* the silence at the end goes; 10 ms of tail and a fade */
        int last = 0;
        for (int i = 0; i < n; i++) if (abs(L[i]) > 3 || (R && abs(R[i]) > 3)) last = i;
        n = last + 441 < n ? last + 441 : n;
    }
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); failed = 1; return; }
    int ch = R ? 2 : 1, bytes = n * ch * 2;
    fwrite("RIFF", 1, 4, f); put32(f, 36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, ch); put32(f, (uint32_t)SR); put32(f, (uint32_t)SR * ch * 2); put16(f, ch * 2); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, bytes);
    for (int i = 0; i < n; i++) {
        float g = trim && i > n - 220 ? (n - i) / 220.0f : 1;
        put16(f, (uint16_t)(int16_t)(L[i] * g));
        if (R) put16(f, (uint16_t)(int16_t)(R[i] * g));
    }
    fclose(f);
}

static void quiet(void) {
    for (int k = 0; k < NVOICE; k++) voices[k].active = 0;
    memset(combBuf, 0, sizeof(combBuf)); memset(apBuf, 0, sizeof(apBuf));
}

/* one sound: a function that starts voices, `sec` seconds to let them ring, `takes` versions */
static void sound(const char *sub, const char *name, float sec, int takes, int stereo, int snow, void (*fn)(void)) {
    for (int k = 0; k < takes; k++) {
        int16_t *L, *R; int n;
        char nm[64];
        quiet();
        wx.snowCover = snow;
        fn();
        render(sec, &L, &R, &n);
        if (takes > 1) snprintf(nm, sizeof(nm), "%s_%d", name, k); else snprintf(nm, sizeof(nm), "%s", name);
        write(sub, nm, L, stereo ? R : 0, n, 1);
        free(L); free(R);
    }
}

/* ambience that goes on for ever: `warm` s to let the filters settle, then `len` s that joins its own start
 * with a cross-fade of `fade` s */
static void loop(const char *name, int mask, float len, int stereo, void (*setup)(void)) {
    int16_t *L, *R; int n;
    const float warm = 6, fade = 1;
    quiet();
    exportMask = mask;
    setup();
    render(warm + len + fade, &L, &R, &n);
    int w = (int)(warm * SR), m = (int)(len * SR), f = (int)(fade * SR);
    for (int i = 0; i < f; i++) {                        /* the tail fades into the head */
        float t = (float)i / f;
        L[w + i] = (int16_t)(L[w + i] * t + L[w + m + i] * (1 - t));
        R[w + i] = (int16_t)(R[w + i] * t + R[w + m + i] * (1 - t));
    }
    write("ambience", name, L + w, stereo ? R + w : 0, m, 0);
    free(L); free(R);
    exportMask = 0;
}

/* ---- the sounds ---- */
#define X 0, -3
#define F(name, expr) static void name(void) { expr; }
F(f_shot, sfxShot())
F(f_shotgun, sfxShotgun())
F(f_dry_fire, sfxDryFire())
F(f_reload_pistol, sfxReload(1))
F(f_reload_shotgun, sfxReload(2))
F(f_reload_defender, sfxReload(3))
F(f_pump, sfxPump())
F(f_switch, sfxSwitch())
F(f_axe, sfxAxe())
F(f_axe_hit, sfxAxeHit(X))
F(f_hit, sfxHit(0, 1, -3))
F(f_shove, sfxShove(0, X))
F(f_shove_thud, at(X); shoveThud())
F(f_impact_stone, sfxImpact(1, 0, 1, -3))
F(f_impact_wood, sfxImpact(0, 0, 1, -3))
F(f_pain, sfxPain())
F(f_jump, sfxJump())
F(f_land, sfxLand(1))
F(f_step, sfxStep())
F(f_wade, sfxWade(X))
F(f_pickup_health, sfxPickup(0))
F(f_pickup_ammo, sfxPickup(1))
F(f_click, sfxClick())
F(f_door, sfxDoor(X))
F(f_thunder, sfxThunder(1))
F(f_pounce, sfxPounce(X))
F(f_bite, sfxBite(X))
F(f_shake, sfxShake(X))
F(f_shriek, sfxShriek(X))
F(f_swing_mon, sfxSwingMon(X))
F(f_throw, sfxThrow(X))
F(f_skull_hit, sfxSkullHit(X))
F(f_grab, sfxGrab(X))
F(f_rise, sfxRise(X))
F(f_portal, at(X); portalWhoosh())
F(f_mon_step_walk, sfxMonStep(1, X))
F(f_mon_step_dog, sfxMonStep(2, X))
static void g0(void) { sfxGroan(0, X); } static void g1(void) { sfxGroan(1, X); } static void g2(void) { sfxGroan(2, X); }
static void g3(void) { sfxGroan(3, X); } static void g4(void) { sfxGroan(4, X); } static void g5(void) { sfxGroan(5, X); }
static void d0(void) { sfxDie(0, X); } static void d1(void) { sfxDie(1, X); } static void d2(void) { sfxDie(2, X); }
static void d3(void) { sfxDie(3, X); } static void d4(void) { sfxDie(4, X); } static void d5(void) { sfxDie(5, X); }

/* music (the game plays them like the synthesizer did: random times, volume and pitch) */
F(m_bell, here(); bell(440, 0.06f, 0))                     /* music box: pitch by playing speed */
static void choirChord(float root) {
    here();
    const float iv[3] = {1.0f, 1.1892f, 1.4983f};
    for (int k = 0; k < 3; k++)
        for (int d = 0; d < 2; d++) {
            Voice *v = throat(root * iv[k] * (d ? 1.005f : 0.995f), root * iv[k], 8, 0.018f, VO, VU, 0.15f, 0.004f, 0);
            v->att = 3.5f; v->curve = 0.6f; v->wet = 0.9f;
            v->vib = 0.006f; v->vibR = 4.5f + k;
            float p = (k - 1) * 0.6f + (d ? 0.2f : -0.2f), a = (p + 1) * PI_ / 4;
            v->gL = cosf(a) * 1.4142f; v->gR = sinf(a) * 1.4142f;
        }
}
F(m_choir0, choirChord(midi(57)))
F(m_choir1, choirChord(midi(56)))
F(m_drum, here(); tone(W_SINE, 95, 40, 0.4f, 0.25f, 0); nLP(1200, 300, 0.1f, 0.1f, 0))
F(m_heart, here(); tone(W_SINE, 55, 38, 0.13f, 0.5f, 0); nLP(160, 80, 0.1f, 0.3f, 0); tone(W_SINE, 50, 36, 0.11f, 0.35f, 0.2f);
          Voice *b = nBP(900, 700, 1.2f, 0.5f, 0.06f, 0.35f); b->att = 0.2f; b->curve = 1)

/* forest calls, 25-45 m away (the game puts them in the forest) */
F(a_owl, here(); Voice *v = throat(390, 370, 0.22f, 0.08f, VU, VU, 0.3f, 0.002f, 0); v->att = 0.05f;
         v = throat(380, 340, 0.55f, 0.08f, VU, VO, 0.3f, 0.002f, 0.38f); v->att = 0.08f;
         v = throat(360, 330, 0.2f, 0.06f, VU, VU, 0.3f, 0.002f, 1.0f))
static void callCrow(int n) {
    here();
    for (int k = 0; k < n; k++) {
        Voice *v = throat(520, 430, 0.24f, 0.06f, VA, VE, 0.55f, 0.15f, k * 0.38f);
        v->amD = 0.6f; v->amR = 55; v->att = 0.01f;
    }
}
static void a_crow2(void) { callCrow(2); }
static void a_crow3(void) { callCrow(3); }
F(a_howl, here(); Voice *v = throat(300, 520, 1.1f, 0.05f, VU, VO, 0.25f, 0.01f, 0);
          v->att = 0.5f; v->curve = 0.3f; v->vib = 0.015f; v->vibR = 5;
          v = throat(520, 260, 1.9f, 0.05f, VO, VU, 0.25f, 0.01f, 1.05f); v->vib = 0.02f; v->vibR = 5)

/* what each loop plays alone (mask) and the weather it is rendered in */
static void calm(void) { windVol = 0; rainVol = 0; streamVol = 0; }
static void setWind(void) { calm(); windVol = 0.5f; }
static void setRain(void) { calm(); rainVol = 1; }
static void setBrook(void) { calm(); streamVol = 1; streamPan = 0; }
static void setPlain(void) { calm(); }

int main(int argc, char **argv) {
    if (argc > 1) outDir = argv[1];
    exportDry = 1;
    nseed = 22222;
    calm();
    /* effects */
#define SFX(name, sec, takes, snow) sound("sfx", #name, sec, takes, 0, snow, f_##name)
    SFX(shot, 1.5f, 1, 0); SFX(shotgun, 2.0f, 1, 0); SFX(dry_fire, 0.5f, 1, 0);
    SFX(reload_pistol, 2.0f, 1, 0); SFX(reload_shotgun, 2.2f, 1, 0); SFX(switch, 0.6f, 1, 0);
    SFX(axe, 0.8f, 1, 0); SFX(axe_hit, 0.8f, 1, 0); SFX(hit, 0.6f, 1, 0);
    SFX(shove, 0.8f, 1, 0); SFX(shove_thud, 0.8f, 1, 0);
    SFX(impact_stone, 0.8f, 3, 0); SFX(impact_wood, 0.8f, 3, 0);
    SFX(pain, 1.0f, 2, 0); SFX(jump, 0.5f, 1, 0);
    sound("sfx", "land_leaf", 0.6f, 2, 0, 0, f_land); sound("sfx", "land_snow", 0.6f, 2, 0, 1, f_land);
    sound("sfx", "step_leaf", 0.5f, 4, 0, 0, f_step); sound("sfx", "step_snow", 0.5f, 4, 0, 1, f_step);
    SFX(wade, 0.8f, 2, 0); SFX(pickup_health, 1.2f, 1, 0); SFX(pickup_ammo, 1.2f, 2, 0); SFX(click, 0.3f, 1, 0);
    SFX(door, 2.5f, 1, 0); SFX(thunder, 5.0f, 3, 0);
    SFX(pounce, 1.0f, 2, 0); SFX(bite, 0.8f, 2, 0); SFX(shake, 1.5f, 2, 0); SFX(shriek, 2.0f, 2, 0);
    SFX(swing_mon, 0.8f, 2, 0); SFX(throw, 0.8f, 2, 0); SFX(skull_hit, 0.8f, 2, 0);
    SFX(grab, 1.0f, 2, 0); SFX(rise, 3.0f, 2, 0); SFX(portal, 4.0f, 1, 0);
    sound("sfx", "mon_step_walk_leaf", 0.6f, 3, 0, 0, f_mon_step_walk); sound("sfx", "mon_step_walk_snow", 0.6f, 3, 0, 1, f_mon_step_walk);
    sound("sfx", "mon_step_dog_leaf", 0.4f, 3, 0, 0, f_mon_step_dog); sound("sfx", "mon_step_dog_snow", 0.4f, 3, 0, 1, f_mon_step_dog);
    sound("sfx", "groan_0", 2.0f, 3, 0, 0, g0); sound("sfx", "groan_1", 2.0f, 3, 0, 0, g1); sound("sfx", "groan_2", 2.0f, 3, 0, 0, g2);
    sound("sfx", "groan_3", 2.0f, 3, 0, 0, g3); sound("sfx", "groan_4", 2.0f, 3, 0, 0, g4); sound("sfx", "groan_5", 2.0f, 3, 0, 0, g5);
    sound("sfx", "die_0", 3.0f, 2, 0, 0, d0); sound("sfx", "die_1", 3.0f, 2, 0, 0, d1); sound("sfx", "die_2", 3.0f, 2, 0, 0, d2);
    sound("sfx", "die_3", 3.0f, 2, 0, 0, d3); sound("sfx", "die_4", 3.0f, 2, 0, 0, d4); sound("sfx", "die_5", 3.0f, 2, 0, 0, d5);
    /* music */
    sound("music", "bell", 3.0f, 1, 0, 0, m_bell);
    sound("music", "choir_0", 12.0f, 1, 1, 0, m_choir0); sound("music", "choir_1", 12.0f, 1, 1, 0, m_choir1);
    sound("music", "drum", 0.8f, 1, 0, 0, m_drum); sound("music", "heartbeat", 1.0f, 1, 0, 0, m_heart);
    loop("drone", LY_DRONE, 10, 0, setPlain);
    /* ambience */
    sound("ambience", "owl", 2.0f, 1, 0, 0, a_owl); sound("ambience", "howl", 3.5f, 1, 0, 0, a_howl);
    { int16_t *L, *R, n; (void)L; (void)R; (void)n; }
    sound("ambience", "crow_call_2", 1.5f, 1, 0, 0, a_crow2); sound("ambience", "crow_call_3", 1.9f, 1, 0, 0, a_crow3);
    loop("wind", LY_WIND, 12, 1, setWind);
    loop("rain", LY_RAIN, 10, 1, setRain);
    loop("brook", LY_BROOK, 10, 0, setBrook);
    loop("cricket_0", LY_CRK0, 8, 0, setPlain);
    loop("cricket_1", LY_CRK1, 8, 0, setPlain);
    SFX(reload_defender, 0.8f, 1, 0); SFX(pump, 0.6f, 1, 0);       /* last: the noise of the others stays as it was */
    sound("sfx", "step_stone", 0.5f, 4, 0, 0, sfxStepStone);          /* last: the takes above are drawn from one random sequence */
    printf("audio: written in %s\n", outDir);
    return failed;
}
