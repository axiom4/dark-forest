/* Weather test without a window: one simulated hour for each set of types.
 * Checks that values stay within limits, that phases only change among
 * the allowed ones, that fog never vanishes or stretches beyond the level,
 * and that the "weather" key of the maps reads the right names. */
#include <assert.h>
#include <stdio.h>
#include "../src/weather.c"

static LvP lv = {{0.10f, 0.14f, 0.17f}, 46, {0.01f, 0.02f, 0.05f}, {0.8f, 0.86f, 0.8f},
                 {1, 0.55f, 0.22f}, {0.5f, 0.62f, 0.82f}, 0, 0};
static int msgs;
const LvP *levelParams(void) { return &lv; }
void setMsg(const char *m) { (void)m; msgs++; }

static void in01(float v) { assert(v >= 0 && v <= 1); }

static unsigned run(float seconds) {
    unsigned seen = 0;
    for (float t = 0; t < seconds; t += 0.05f) {
        weatherUpdate(0.05f);
        seen |= 1u << wx.kind;
        in01(wx.rain); in01(wx.snow); in01(wx.fog); in01(wx.cover); in01(wx.storm);
        in01(wx.wet); in01(wx.snowCover);
        assert(wx.sight >= 0.45f && wx.sight <= 1);
        assert(wx.windS > 0 && wx.windS < 14 && isfinite(wx.windX) && isfinite(wx.windZ));
        LvP o;
        weatherApply(&o, &lv);
        assert(o.fogEnd >= 12 && o.fogEnd <= lv.fogEnd);
        for (int c = 0; c < 3; c++) assert(o.moon[c] <= lv.moon[c] && o.fog[c] >= 0 && o.fog[c] <= 1);
    }
    return seen;
}

Settings cfg = {.fog = 1};

int main(void) {
    assert(weatherKind("rain") == WX_RAIN && weatherKind("snow") == WX_SNOW);
    assert(weatherKind("Rain") < 0 && weatherKind("") < 0);

    /* map without "weather": all types pass */
    weatherReset();
    assert(run(4 * 3600) == (1u << WX_N) - 1);
    assert(msgs > 0);

    /* fog and snow only, starting with snow already fallen */
    lv.wxMask = 1u << WX_FOG | 1u << WX_SNOW; lv.wxFirst = WX_SNOW + 1;
    weatherReset();
    assert(wx.kind == WX_SNOW && wx.snowCover > 0.3f && wx.rain == 0);
    assert(run(3600) == lv.wxMask);
    assert(wx.rain == 0 && wx.storm == 0);

    /* a single type: it stays */
    lv.wxMask = 1u << WX_STORM; lv.wxFirst = WX_STORM + 1;
    weatherReset();
    assert(run(1800) == 1u << WX_STORM && wx.wet > 0.9f);

    /* --weather overrides the map */
    weatherForce = WX_CLEAR;
    weatherReset();
    assert(run(600) == 1u << WX_CLEAR && wx.rain < 0.01f);
    LvP o;
    weatherApply(&o, &lv);
    assert(o.fogEnd > 40);                /* in clear weather you see almost as far as the map says */

    puts("weather: ok");
    return 0;
}
