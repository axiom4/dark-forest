/* what src/map.c needs from the rest of the game, for the tests that link it */
Mon mons[MAXMON];      int nmon, npick, ndoor, nproj, horde, magAmmo[NWEAPONS];
GameState state;
Pickup picks[MAXPICK]; Door doors[MAXDOOR];
MonStats monStats[6];
float playerX, playerZ, playerYaw, pitch, camY, health, bullets, shells, atkCd, atkAnim, flashT, hurtT, levelTime, musicTension, msgT;
int owned[NWEAPONS], curWeapon;
char hudMsg[80];
float groundH(float x, float z) { (void)x; (void)z; return 0; }
void worldBuild(void) {}
void weatherReset(void) {}
void resetPlayerMotion(void) { horde = 0; magAmmo[1] = MAG_PISTOL; magAmmo[2] = MAG_SHOTGUN; magAmmo[3] = MAG_DEFENDER; }
int weatherKind(const char *s) { (void)s; return 0; }
void fxBurst(int type, float x, float y, float z, int n) { (void)type; (void)x; (void)y; (void)z; (void)n; }
void sfxRise(float x, float z) { (void)x; (void)z; }
