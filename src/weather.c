/* WEATHER — the weather changes by itself: clear, fog, rain, storm, snow.
 *
 * Each phase lasts 50-140 s, then another among those allowed by the map arrives
 * ("weather" key, see assets/maps/README.md). Values slide towards
 * those of the phase, so rain builds and fades instead of snapping, and between
 * snow and rain there is some sleet. The wind turns slowly and blows in
 * gusts: it moves haze, clouds, rain, snow, leaves and trees.
 * The ground gets wet under rain and white under snow, then
 * dries and melts slowly.
 *
 * Only the state here: world.c draws it, audio.c plays it. */
#include "forest.h"

Weather wx;
int weatherForce = -1;

static const char *NAMES[WX_N] = {"clear", "fog", "rain", "storm", "snow"};
static const char *WX_MSG[WX_N] = {"THE SKY CLEARS", "A FOG ROLLS IN", "IT BEGINS TO RAIN",
                                "A STORM IS COMING", "SNOW BEGINS TO FALL"};

enum { T_RAIN, T_SNOW, T_FOG, T_COVER, T_STORM, T_WIND, NT };
static const float BASE[WX_N][NT] = {      /* rain snow fog clouds storm wind */
    {0.00f, 0.00f, 0.10f, 0.25f, 0.00f, 0.25f},   /* clear: stars and breeze */
    {0.00f, 0.00f, 1.00f, 0.55f, 0.00f, 0.08f},   /* fog: almost still air */
    {0.70f, 0.00f, 0.35f, 0.90f, 0.00f, 0.45f},
    {1.00f, 0.00f, 0.25f, 1.00f, 1.00f, 1.00f},
    {0.00f, 0.90f, 0.45f, 0.85f, 0.00f, 0.35f},
};
/* seconds to cover 2/3 of the way to the target: rain builds before fog */
static const float RISE[NT] = {10, 15, 25, 20, 8, 6};

static float tgt[NT], windK, phaseT, windA, windDir, gust, gustT;
static unsigned seed = 0x9e3779b9u;      /* its own: does not touch rand(), which rebuilds the same forest */
static float rnd(void) { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) / 16777216.0f; }

int weatherKind(const char *name) {
    for (int k = 0; k < WX_N; k++)
        if (!strcmp(name, NAMES[k])) return k;
    return -1;
}

static unsigned allowed(void) {
    if (weatherForce >= 0) return 1u << weatherForce;
    unsigned m = levelParams()->wxMask;
    return m ? m : (1u << WX_N) - 1;      /* map without "weather": all */
}

static int pickFrom(unsigned m) {
    int n = 0;
    for (int k = 0; k < WX_N; k++) n += m >> k & 1;
    int pick = (int)(rnd() * n);
    for (int k = 0; k < WX_N; k++)
        if ((m >> k & 1) && pick-- == 0) return k;
    return WX_CLEAR;
}

static void setPhase(int kind) {
    wx.kind = kind;
    phaseT = 50 + rnd() * 90;
    float k = 0.6f + 0.4f * rnd();       /* same phase, different strength each time */
    for (int t = 0; t < NT; t++) tgt[t] = BASE[kind][t] * (t == T_COVER || t == T_STORM ? 1 : k);
}

static int nextKind(void) {
    unsigned m = allowed(), other = m & ~(1u << wx.kind);
    if (!other) return wx.kind;          /* a single type: it stays, only the strength changes */
    int k = pickFrom(other);
    if (k == WX_STORM && wx.kind != WX_RAIN && (m >> WX_RAIN & 1)) k = WX_RAIN;   /* it rains first */
    return k;
}

void weatherReset(void) {
    const LvP *p = levelParams();
    int k = weatherForce >= 0 ? weatherForce : p->wxFirst ? p->wxFirst - 1 : pickFrom(allowed());
    setPhase(k);
    wx.rain = tgt[T_RAIN]; wx.snow = tgt[T_SNOW]; wx.fog = tgt[T_FOG];
    wx.cover = tgt[T_COVER]; wx.storm = tgt[T_STORM]; windK = tgt[T_WIND];
    wx.wet = wx.rain * 0.8f;
    wx.snowCover = wx.snow * 0.7f;       /* you arrive after it has already snowed */
    windA = windDir = rnd() * 6.2831853f;
    gust = 0; gustT = 3;
    weatherUpdate(0);
}

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

void weatherUpdate(float dt) {
    if ((phaseT -= dt) <= 0) {
        int k = nextKind();
        if (k != wx.kind) setMsg(WX_MSG[k]);
        setPhase(k);
    }
    float *cur[NT] = {&wx.rain, &wx.snow, &wx.fog, &wx.cover, &wx.storm, &windK};
    for (int t = 0; t < NT; t++) *cur[t] += (tgt[t] - *cur[t]) * (1 - expf(-dt / RISE[t]));

    /* wind: direction turns slowly, gusts come at random, denser in strong wind */
    if ((gustT -= dt) <= 0) {
        gustT = 2 + rnd() * 8 * (1.2f - windK);
        gust = 0.4f + 0.6f * rnd();
        windDir += (rnd() - 0.5f) * 1.2f;
    }
    gust *= expf(-dt / 1.5f);
    windA += (windDir - windA) * (1 - expf(-dt / 20));
    wx.windS = 0.5f + windK * 8 * (0.75f + 0.6f * gust);
    wx.windX = cosf(windA) * wx.windS;
    wx.windZ = sinf(windA) * wx.windS;
    wx.mistX += wx.windX * 0.4f * dt;
    wx.mistZ += wx.windZ * 0.4f * dt;
    wx.cloudX += (0.003f + wx.windX * 0.0018f) * dt;
    wx.cloudZ += (0.0012f + wx.windZ * 0.0018f) * dt;

    /* ground: gets wet in 25 s of full rain, dries in 150; snow lasts longer */
    wx.wet = clamp01(wx.wet + (wx.rain > 0.05f ? wx.rain * dt / 25 : -dt / 150));
    wx.snowCover = clamp01(wx.snowCover + wx.snow * dt / 50
                           - (wx.snow < 0.05f) * (wx.rain * dt / 30 + dt / 400));
    /* fog, rain and snow shorten monsters' sight too (and rain covers footsteps) */
    wx.sight = fmaxf(0.45f, 1 - 0.4f * wx.fog - 0.2f * wx.rain - 0.25f * wx.snow);
}

void weatherApply(LvP *o, const LvP *in) {
    static const float RAINC[3] = {0.11f, 0.12f, 0.13f}, SNOWC[3] = {0.26f, 0.28f, 0.32f};
    float oc = fmaxf(0, (wx.cover - 0.25f) / 0.75f);       /* 0 = level sky, 1 = overcast */
    *o = *in;
    o->fogEnd = fmaxf(12, in->fogEnd * (1 - 0.6f * wx.fog) * (1 - 0.25f * wx.rain) * (1 - 0.3f * wx.snow));
    if (!cfg.fog) o->fogEnd = 1000;      /* fog off: pushed past the map, so nothing is culled by it */
    for (int c = 0; c < 3; c++) {
        float f = in->fog[c] + wx.fog * 0.03f;
        f += (RAINC[c] - f) * wx.rain * 0.5f;              /* rain: grey */
        f += (SNOWC[c] - f) * wx.snow * 0.6f;              /* snow: the night brightens */
        o->fog[c] = f;
        o->zen[c] = in->zen[c] + (f * 0.6f - in->zen[c]) * oc * 0.7f;
        o->moon[c] = in->moon[c] * (1 - 0.6f * oc);
    }
}
