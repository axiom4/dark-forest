/* Test of src/settings.c: make test */
#include <assert.h>
#include <stdio.h>
#include "../src/settings.c"

int weatherForce = -1;
int gfxGpuOk(void) { return 1; }

/* every submenu opens, goes back to where it was, and every value is reachable */
static void testMenu(void) {
    int seen[SET_N] = {0};
    for (int root = PG_TITLE; root <= PG_PAUSE; root++) {
        menuReset(root);
        assert(!menuBack());
        menuMove(-1); assert(menuSel() == menuCount() - 1);
        int at = 0;
        while (menuItem(at) != GO_SETTINGS) at++;
        menuSelect(at); assert(menuActivate() == -1);
        assert(menuPage() == PG_SETTINGS);
        for (int c = 0; c <= PG_GAME - PG_VIDEO; c++) {
            menuSelect(c); menuActivate();
            assert(menuPage() == PG_VIDEO + c);
            for (int i = 0; i + 1 < menuCount(); i++) seen[menuItem(i)] = 1;
            menuSelect(menuCount() - 1); menuActivate();             /* BACK */
            assert(menuPage() == PG_SETTINGS && menuSel() == c);
        }
        assert(menuBack() && menuPage() == root && menuSel() == at);
        for (int go = GO_SAVE; go <= GO_LOAD; go++) {     /* save only while playing, load from both */
            int row = 0;
            while (row < menuCount() && menuItem(row) != go) row++;
            assert((row < menuCount()) == (go == GO_LOAD || root == PG_PAUSE));
            if (row == menuCount()) continue;
            menuSelect(row); assert(menuActivate() == -1 && menuPage() == PG_SAVE + (go - GO_SAVE));
            assert(menuCount() == NSLOTS + 1 && menuActivate() == ACT_SLOT);
            assert(menuBack() && menuPage() == root);
        }
    }
    for (int i = 0; i < SET_N; i++) {
#ifndef QUEST
        if (i == SET_VRTURN || i == SET_VRCOMFORT || i == SET_VRMOVE || i == SET_VRFOV || i == SET_VRLEFT || i == SET_VRMV || i == SET_VRPT) continue;     /* headset rows: only in the Quest menu */
#endif
        assert(seen[i]);
    }
    menuReset(PG_TITLE); assert(menuActivate() == ACT_PLAY);

    /* quitting asks first, BACK preselected; asking twice does not stack pages */
    menuSelect(menuCount() - 1); assert(menuItem(menuSel()) == ACT_QUIT && menuActivate() == -1);
    menuQuit();
    assert(menuPage() == PG_CONFIRM && menuItem(menuSel()) == ACT_BACK);
    menuSelect(1); assert(menuActivate() == ACT_EXIT);
    assert(menuBack() && menuPage() == PG_TITLE && !menuBack());
}

int main(void) {
    const char *path = "build/test_settings.cfg";
    char v[32];

    /* limits: volumes stop at the ends, switches and lists wrap */
    testMenu();
    settingsChange(SET_WEATHER, -1); assert(weatherForce == WX_SNOW);     /* wraps to the last */
    settingsValue(SET_WEATHER, v, sizeof(v)); assert(!strcmp(v, "SNOW"));
    settingsChange(SET_WEATHER, 1);  assert(weatherForce == -1);
    settingsValue(SET_DIFFICULTY, v, sizeof(v)); assert(!strcmp(v, "NORMAL"));
    settingsChange(SET_DIFFICULTY, 1);  settingsValue(SET_DIFFICULTY, v, sizeof(v)); assert(!strcmp(v, "HARD"));
    settingsChange(SET_DIFFICULTY, 1);  assert(cfg.difficulty == 0);                  /* wraps */
    settingsValue(SET_GOD, v, sizeof(v)); assert(!cfg.god && !strcmp(v, "OFF"));
    settingsChange(SET_GOD, 1); settingsValue(SET_GOD, v, sizeof(v)); assert(cfg.god == 1 && !strcmp(v, "ON"));
    settingsChange(SET_GOD, 1); assert(cfg.god == 0);
    for (int i = 0; i < 30; i++) settingsChange(SET_SENS, -1);
    assert(cfg.sensitivity == 1);
    settingsValue(SET_FOV, v, sizeof(v));    assert(!strcmp(v, "75"));
    settingsValue(SET_BRIGHT, v, sizeof(v)); assert(!strcmp(v, "100%"));
    settingsChange(SET_LIMIT, -1);   assert(FPS_LIMITS[cfg.fpsLimit] == 240);     /* lists wrap */
    settingsChange(SET_LIMIT, 1);    assert(FPS_LIMITS[cfg.fpsLimit] == 0);
    for (int i = 0; i < 30; i++) settingsChange(SET_FOV, 1);
    assert(cfg.fov == 20);
    settingsChange(SET_MASTER, 1);   assert(cfg.master == 10);
    for (int i = 0; i < 15; i++) settingsChange(SET_EFFECTS, -1);
    assert(cfg.effects == 0);
    settingsChange(SET_BLOOM, 1);    assert(!cfg.bloom);
    settingsChange(SET_RES, -1);     assert(cfg.winRes == NWIN - 1);
    settingsValue(SET_RES, v, sizeof(v)); assert(!strcmp(v, "3840X2160"));

    /* a 1512x982 screen with 2 pixels per point: only what fits is offered */
    settingsScreen(1512, 982, 3024, 1964);
    cfg.winRes = 0; cfg.fullscreen = 0;
    settingsChange(SET_RES, -1);     assert(WINRES[cfg.winRes][0] == 1280 && WINRES[cfg.winRes][1] == 800);
    cfg.fullscreen = 1; cfg.fsRes = 0;
    settingsValue(SET_RES, v, sizeof(v)); assert(!strcmp(v, "NATIVE 3024X1964"));
    settingsChange(SET_RES, -1);     assert(FSH[cfg.fsRes] == 1800);
    cfg.fullscreen = 0;

    /* round trip */
    settingsSave(path);
    Settings saved = cfg;
    memset(&cfg, 0, sizeof(cfg));
    settingsLoad(path);
    assert(!memcmp(&cfg, &saved, sizeof(cfg)));

    /* file of the previous version, then bad values: ignored */
    FILE *f = fopen(path, "w");
    fputs("window 2\nfullres 3\nfullscreen 1\nmaster 99\nwindow -1\nnonsense 4\n", f);
    fclose(f);
    settingsLoad(path);
    assert(cfg.winRes == 2 && cfg.fsRes == 3 && cfg.fullscreen == 1 && cfg.master == 10);
    puts("settings: ok");
    return 0;
}
