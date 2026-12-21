/* SETTINGS AND MENU — the menu tree, the values it changes and their file, settings.cfg
 * (one "key value" per line, so files written by older versions still load). */
#include "forest.h"
#include <fcntl.h>
#include <unistd.h>

const int WINRES[NWIN][2] = {{960, 600}, {1280, 720}, {1280, 800}, {1600, 900},
                             {1920, 1080}, {2560, 1440},
                             {2560, 1600}, {3440, 1440}, {3840, 2160}};      /* new ones go last: saved by index */
const int FSH[NFS] = {0, 540, 600, 720, 900, 1080, 1440, 1600, 1800, 2160};   /* heights; 0 = native */

const int FPS_LIMITS[NFPS] = {0, 30, 60, 120, 144, 240};

static int winMaxW = 1 << 30, winMaxH = 1 << 30, pixW, pixH = 1 << 30;

void settingsScreen(int w, int h, int pw, int ph) { winMaxW = w; winMaxH = h; pixW = pw; pixH = ph; }

#ifdef QUEST
#define BRIGHT0 8                               /* a little darker: more contrast in the dark forest */
#else
#define BRIGHT0 10
#endif
#if defined(MOBILE) && !defined(QUEST)          /* a phone GPU: the costly effects start off */
Settings cfg = {.bloom = 0, .shaders = 1, .reflections = 0, .fullscreen = 1,
#elif defined(QUEST)                            /* two eyes at 72-90 Hz: no bloom or reflections, 4x MSAA (it is cheap on this GPU) */
Settings cfg = {.bloom = 0, .shaders = 1, .reflections = 0, .msaa = 2, .vrLeftHand = 1, .vrPassthrough = 0, .vrFoveation = 2, .vrMultiview = 1,
#else
Settings cfg = {.bloom = 1, .shaders = 1, .reflections = 1,
#endif
                .fog = 1, .blending = 1, .master = 10, .effects = 10,
                .ambience = 10, .difficulty = 1, .sensitivity = 10, .vrComfort = 2, .brightness = BRIGHT0, .fov = 15, .vsync = 1};

/* key NULL = not saved here (resolution has two keys, weather lasts one session) */
static const struct { const char *key, *label; int *v, min, max; } ROWS[ITEM_N] = {
    [SET_DISPLAY]  = {"fullscreen",  "DISPLAY",           &cfg.fullscreen,  0, 1},
    [SET_RES]      = {NULL,          "RESOLUTION", NULL, 0, 0},
    [SET_MSAA]     = {"msaa",        "ANTIALIASING (RESTART)", &cfg.msaa,        0, 3},
    [SET_BLOOM]    = {"bloom",       "BLOOM",             &cfg.bloom,       0, 1},
    [SET_SHADERS]  = {"shaders",     "SHADERS",           &cfg.shaders,     0, 1},
    [SET_REFLECT]  = {"reflections", "WATER REFLECTIONS", &cfg.reflections, 0, 1},
    [SET_FOG]      = {"fog",         "FOG",               &cfg.fog,         0, 1},
    [SET_BLEND]    = {"blending",    "BLENDING EFFECTS",  &cfg.blending,    0, 1},
    [SET_BRIGHT]   = {"brightness",  "BRIGHTNESS",        &cfg.brightness,  5, 20},
    [SET_FOV]      = {"fov",         "FIELD OF VIEW",     &cfg.fov,        12, 20},
    [SET_VSYNC]    = {"vsync",       "V-SYNC",            &cfg.vsync,       0, 1},
    [SET_LIMIT]    = {"fpslimit",    "FPS LIMIT",         &cfg.fpsLimit,    0, NFPS - 1},
    [SET_SHOWFPS]  = {"showfps",     "FPS COUNTER",       &cfg.showFps,     0, 1},
    [SET_MASTER]   = {"master",      "MASTER VOLUME",     &cfg.master,      0, 10},
    [SET_EFFECTS]  = {"effects",     "SOUND EFFECTS",     &cfg.effects,     0, 10},
    [SET_AMBIENCE] = {"ambience",    "MUSIC & AMBIENCE",  &cfg.ambience,    0, 10},
    [SET_SENS]     = {"sensitivity", "MOUSE SENSITIVITY", &cfg.sensitivity, 1, 20},
    [SET_INVERT]   = {"inverty",     "INVERT MOUSE Y",    &cfg.invertY,     0, 1},
    [SET_VRTURN]   = {"vrsmooth",    "VR SMOOTH TURN",    &cfg.vrSmooth,    0, 1},
    [SET_VRCOMFORT] = {"vrcomfort",  "VR COMFORT VIGNETTE", &cfg.vrComfort, 0, 3},
    [SET_VRMOVE]   = {"vrmovehand",  "MOVE WITH LEFT HAND", &cfg.vrMoveHand, 0, 1},
    [SET_VRFOV]    = {"vrfov2", "VR FOVEATION (RESTART)", &cfg.vrFoveation, 0, 3},
    [SET_VRLEFT]   = {"vrlefthand",  "VR LEFT HAND",        &cfg.vrLeftHand,  0, 1},
    [SET_VRMV]     = {"vrmv2", "VR MULTIVIEW (RESTART)", &cfg.vrMultiview, 0, 1},
    [SET_VRPT]     = {"vrroom2", "VR ROOM IN MENUS",   &cfg.vrPassthrough, 0, 1},
    [SET_WEATHER]  = {NULL,          "WEATHER",           &weatherForce,   -1, WX_N - 1},
    [SET_DIFFICULTY] = {"difficulty", "DIFFICULTY",      &cfg.difficulty,  0, 2},
    [SET_GOD]      = {"god",         "GOD MODE",          &cfg.god,         0, 1},
    [SET_BACKEND]  = {"backend",     "RENDERER (RESTARTS)", &cfg.backend,   0, 2},
    [ACT_PLAY]     = {NULL, "PLAY", NULL, 0, 0},
    [ACT_RESUME]   = {NULL, "RESUME", NULL, 0, 0},
    [ACT_RESTART]  = {NULL, "RESTART LEVEL", NULL, 0, 0},
    [ACT_TITLE]    = {NULL, "QUIT TO TITLE", NULL, 0, 0},
    [ACT_QUIT]     = {NULL, "QUIT GAME", NULL, 0, 0},
    [ACT_BACK]     = {NULL, "BACK", NULL, 0, 0},
    [ACT_EXIT]     = {NULL, "YES, QUIT", NULL, 0, 0},
    [ACT_SLOT]     = {NULL, "SLOT", NULL, 0, 0},           /* drawn with saveLabel */
    [ACT_SLOT + 1] = {NULL, "SLOT", NULL, 0, 0},
    [ACT_SLOT + 2] = {NULL, "SLOT", NULL, 0, 0},
    [ACT_SLOT + 3] = {NULL, "SLOT", NULL, 0, 0},
    [ACT_SLOT + 4] = {NULL, "SLOT", NULL, 0, 0},
    [GO_SETTINGS]  = {NULL, "SETTINGS", NULL, 0, 0},
    [GO_VIDEO]     = {NULL, "VIDEO", NULL, 0, 0},
    [GO_EFFECTS]   = {NULL, "EFFECTS", NULL, 0, 0},
    [GO_AUDIO]     = {NULL, "AUDIO", NULL, 0, 0},
    [GO_CONTROLS]  = {NULL, "CONTROLS", NULL, 0, 0},
    [GO_GAME]      = {NULL, "GAME", NULL, 0, 0},
    [GO_SAVE]      = {NULL, "SAVE GAME", NULL, 0, 0},
    [GO_LOAD]      = {NULL, "LOAD GAME", NULL, 0, 0},
};

#define MAXROWS 9
static const struct { int n, item[MAXROWS]; } PAGES[PG_N] = {
    [PG_TITLE]    = {4, {ACT_PLAY, GO_LOAD, GO_SETTINGS, ACT_QUIT}},
    [PG_PAUSE]    = {7, {ACT_RESUME, GO_SAVE, GO_LOAD, GO_SETTINGS, ACT_RESTART, ACT_TITLE, ACT_QUIT}},
    [PG_SETTINGS] = {6, {GO_VIDEO, GO_EFFECTS, GO_AUDIO, GO_CONTROLS, GO_GAME, ACT_BACK}},
#ifdef MOBILE                                    /* always full screen */
    [PG_VIDEO]    = {7, {SET_RES, SET_BRIGHT, SET_FOV, SET_VSYNC, SET_LIMIT, SET_SHOWFPS, ACT_BACK}},
#else
    [PG_VIDEO]    = {8, {SET_DISPLAY, SET_RES, SET_BRIGHT, SET_FOV, SET_VSYNC, SET_LIMIT,
                         SET_SHOWFPS, ACT_BACK}},
#endif
#ifdef MOBILE
    [PG_EFFECTS]  = {7, {SET_MSAA, SET_BLOOM, SET_SHADERS, SET_REFLECT, SET_FOG, SET_BLEND, ACT_BACK}},
#else
    [PG_EFFECTS]  = {8, {SET_BACKEND, SET_MSAA, SET_BLOOM, SET_SHADERS, SET_REFLECT, SET_FOG, SET_BLEND, ACT_BACK}},
#endif
    [PG_AUDIO]    = {4, {SET_MASTER, SET_EFFECTS, SET_AMBIENCE, ACT_BACK}},
#ifdef QUEST
    [PG_CONTROLS] = {9, {SET_SENS, SET_INVERT, SET_VRTURN, SET_VRCOMFORT, SET_VRMOVE, SET_VRFOV, SET_VRMV, SET_VRPT, ACT_BACK}},
#else
    [PG_CONTROLS] = {3, {SET_SENS, SET_INVERT, ACT_BACK}},
#endif
    [PG_GAME]     = {4, {SET_DIFFICULTY, SET_GOD, SET_WEATHER, ACT_BACK}},
    [PG_SAVE]     = {6, {ACT_SLOT, ACT_SLOT + 1, ACT_SLOT + 2, ACT_SLOT + 3, ACT_SLOT + 4, ACT_BACK}},
    [PG_LOAD]     = {6, {ACT_SLOT, ACT_SLOT + 1, ACT_SLOT + 2, ACT_SLOT + 3, ACT_SLOT + 4, ACT_BACK}},
    [PG_CONFIRM]  = {2, {ACT_BACK, ACT_EXIT}},        /* BACK first: two quick ENTERs do not quit */
};

/* the path from the root to the page on screen, with the selected row of each */
static struct { int page, sel; } path[4];
static int depth;

void menuReset(int page) { depth = 0; path[0].page = page; path[0].sel = 0; }
int menuPage(void) { return path[depth].page; }
int menuCount(void) { return PAGES[menuPage()].n; }
int menuItem(int row) { return PAGES[menuPage()].item[row]; }
int menuSel(void) { return path[depth].sel; }
void menuSelect(int row) { if (row >= 0 && row < menuCount()) path[depth].sel = row; }
void menuMove(int dir) { path[depth].sel = (menuSel() + dir + menuCount()) % menuCount(); }
int menuBack(void) { if (!depth) return 0; depth--; return 1; }

void menuQuit(void) {
    if (menuPage() == PG_CONFIRM) return;
    depth++;
    path[depth].page = PG_CONFIRM;
    path[depth].sel = 0;
}

int menuActivate(void) {
    int item = menuItem(menuSel());
    if (item >= GO_SETTINGS) {
        depth++;
        path[depth].page = PG_SETTINGS + (item - GO_SETTINGS);
        path[depth].sel = 0;
        return -1;
    }
    if (item == ACT_BACK) { menuBack(); return -1; }
    if (item == ACT_QUIT) { menuQuit(); return -1; }
    return item >= SET_N ? item : -1;
}

static void setKey(const char *key, int v) {
    if (!strcmp(key, "window")) { if (v >= 0 && v < NWIN) cfg.winRes = v; return; }
    if (!strcmp(key, "fullres")) { if (v >= 0 && v < NFS) cfg.fsRes = v; return; }
    for (int i = 0; i < SET_N; i++)
        if (ROWS[i].key && !strcmp(key, ROWS[i].key) && v >= ROWS[i].min && v <= ROWS[i].max) *ROWS[i].v = v;
}

void settingsLoad(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char key[16];
    int v;
    while (fscanf(f, "%15s %d", key, &v) == 2) setKey(key, v);
    fclose(f);
}

/* written aside and renamed: a crash or a full disk leaves the old file as it was */
void settingsSave(const char *path) {
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    FILE *f = fd < 0 ? 0 : fdopen(fd, "w");
    if (!f) { if (fd >= 0) close(fd); return; }
    fprintf(f, "window %d\nfullres %d\n", cfg.winRes, cfg.fsRes);
    for (int i = 0; i < SET_N; i++)
        if (ROWS[i].key) fprintf(f, "%s %d\n", ROWS[i].key, *ROWS[i].v);
    int ok = !ferror(f);
    if (fclose(f)) ok = 0;
#ifdef _WIN32
    if (ok) remove(path);                       /* rename does not overwrite there */
#endif
    if (!ok || rename(tmp, path)) remove(tmp);
}

/* dir -1 / +1: switches and lists wrap around, sliders stop at the ends */
void settingsChange(int row, int dir) {
    if (row == SET_RES) {
        /* skip what the screen cannot show; the first entry of each list always fits */
        if (cfg.fullscreen)
            do cfg.fsRes = (cfg.fsRes + dir + NFS) % NFS;
            while (cfg.fsRes && FSH[cfg.fsRes] >= pixH);
        else
            do cfg.winRes = (cfg.winRes + dir + NWIN) % NWIN;
            while (cfg.winRes && (WINRES[cfg.winRes][0] > winMaxW || WINRES[cfg.winRes][1] > winMaxH));
        return;
    }
    if (row < 0 || row >= SET_N) return;
    int *v = ROWS[row].v, min = ROWS[row].min, max = ROWS[row].max;
    int wrap = max - min == 1 || row == SET_WEATHER || row == SET_MSAA || row == SET_BACKEND || row == SET_LIMIT || row == SET_DIFFICULTY;
    *v += dir;
    if (*v < min) *v = wrap ? max : min;
    if (*v > max) *v = wrap ? min : max;
    if (row == SET_BACKEND && *v == 2 && !gfxGpuOk()) *v = dir > 0 ? 0 : 1;      /* not offered where it cannot run */
}

const char *settingsLabel(int row) { return ROWS[row].label; }

void settingsValue(int row, char *out, size_t n) {
    static const char *const WEATHER[WX_N + 1] = {"FROM MAP", "CLEAR", "FOG", "RAIN", "STORM", "SNOW"};
    out[0] = 0;
    if (row < 0 || row >= SET_N) return;
    if (row == SET_DISPLAY) snprintf(out, n, "%s", cfg.fullscreen ? "FULLSCREEN" : "WINDOW");
    else if (row == SET_RES) {
        if (!cfg.fullscreen) snprintf(out, n, "%dX%d", WINRES[cfg.winRes][0], WINRES[cfg.winRes][1]);
        else if (FSH[cfg.fsRes]) snprintf(out, n, "%dP", FSH[cfg.fsRes]);
        else if (pixW) snprintf(out, n, "NATIVE %dX%d", pixW, pixH);
        else snprintf(out, n, "NATIVE");
    } else if (row == SET_MSAA) {
        static const char *const MSAA[4] = {"OFF", "2X", "4X", "8X"};
        snprintf(out, n, "%s", MSAA[cfg.msaa]);
    } else if (row == SET_BACKEND) {
        static const char *const BE[3] = {"AUTO", "OPENGL", "GPU"};
        snprintf(out, n, "%s", BE[cfg.backend]);
    } else if (row == SET_BRIGHT) snprintf(out, n, "%d%%", cfg.brightness * 10);
    else if (row == SET_FOV) snprintf(out, n, "%d", cfg.fov * 5);
    else if (row == SET_LIMIT) {
        if (FPS_LIMITS[cfg.fpsLimit]) snprintf(out, n, "%d", FPS_LIMITS[cfg.fpsLimit]);
        else snprintf(out, n, "OFF");
    } else if (row == SET_WEATHER) snprintf(out, n, "%s", WEATHER[weatherForce + 1]);
    else if (row == SET_DIFFICULTY) {
        static const char *const DIFF[3] = {"EASY", "NORMAL", "HARD"};
        snprintf(out, n, "%s", DIFF[cfg.difficulty]);
    }
    else if (ROWS[row].max == 1) snprintf(out, n, "%s", *ROWS[row].v ? "ON" : "OFF");
    else snprintf(out, n, "%d", *ROWS[row].v);
}
