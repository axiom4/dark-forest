/* SAVE SLOTS — one text file per slot (save1.sav ...), in the user data folder with settings.cfg (userdata.c).
 * A save holds what changes while you play; the rest comes back from the map.
 * The file is read and checked in full before the game is touched. Not kept:
 * corpses, projectiles, breath, being knocked down, weather. */
#include "forest.h"
#include <time.h>

const char *saveDir = "";        /* prefix of the files (the test uses build/) */

typedef struct {
    int level, weapon, shotgun, mag1, mag2, defender, mag3, horde, nmon;
    float health, bullets, shells, levelTime, x, z, yaw, pitch;
    double playTime;
    struct { char c; float x, z, hp, rise, seen; } mon[MAXMON];
    struct { int set, taken; float respawn; } pick[MAXPICK];
    float door[MAXDOOR];         /* < 0 = not in the file */
} Snap;

static void savePath(int slot, const char *ext, char *out, size_t n) {
    snprintf(out, n, "%ssave%d.%s", saveDir, slot + 1, ext);
}

int saveUsed(int slot) {
    char path[1024];
    savePath(slot, "sav", path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (f) fclose(f);
    return f != NULL;
}

/* written aside and renamed: a failure leaves the old save as it was */
int saveGame(int slot, double playTime) {
    if (state != ST_PLAY) return 0;
    char path[1024], tmp[1024], date[32] = "";
    savePath(slot, "sav", path, sizeof(path));
    savePath(slot, "tmp", tmp, sizeof(tmp));
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    time_t now = time(NULL);
    strftime(date, sizeof(date), "%d.%m %H:%M", localtime(&now));
    fprintf(f, "darkforest-save 1\nlevel %d\ndate %s\nhealth %g\ntime %.3f %g\n", level, date, health, playTime, levelTime);
    fprintf(f, "player %g %g %g %g\nammo %g %g %d %d\n", playerX, playerZ, playerYaw, pitch, bullets, shells, magAmmo[1], magAmmo[2]);
    fprintf(f, "weapon %d %d\ndefender %d %d\nhorde %d\n", curWeapon, owned[2], owned[3], magAmmo[3], horde);
    for (int i = 0; i < nmon; i++) {
        const Mon *m = &mons[i];
        if (m->alive) fprintf(f, "mon %c %g %g %g %g %g\n", "EKDSRV"[m->type], m->x, m->z, m->hp, m->rise, m->seen);
    }
    for (int i = 0; i < npick; i++) fprintf(f, "pick %d %d %g\n", i, picks[i].taken, picks[i].respawn);
    for (int i = 0; i < ndoor; i++) fprintf(f, "door %d %g\n", i, doors[i].open);
    fputs("end\n", f);
    int ok = !ferror(f);
    if (fclose(f)) ok = 0;
#ifdef _WIN32
    if (ok) remove(path);                       /* rename does not overwrite there */
#endif
    if (ok && rename(tmp, path)) ok = 0;
    if (!ok) remove(tmp);
    return ok;
}

static int inMap(float x, float z) { return x > 0 && z > 0 && x < MAPW * T && z < MAPH * T; }

/* 1 = complete and sensible */
static int readSnap(int slot, Snap *s) {
    char path[1024], line[128];
    savePath(slot, "sav", path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    memset(s, 0, sizeof(*s));
    s->level = -1;
    s->mag3 = MAG_DEFENDER;                      /* saves older than the Defender have no line for it */
    for (int i = 0; i < MAXDOOR; i++) s->door[i] = -1;
    int got = 0, end = 0, ok = fgets(line, sizeof(line), f) && !strncmp(line, "darkforest-save 1", 17);
    while (ok && !end && fgets(line, sizeof(line), f)) {
        int i, taken;
        float a, b, hp, rise, seen;
        char c;
        if (sscanf(line, "level %d", &s->level) == 1) got |= 1;
        else if (sscanf(line, "health %f", &s->health) == 1) got |= 2;
        else if (sscanf(line, "time %lf %f", &s->playTime, &s->levelTime) == 2) got |= 4;
        else if (sscanf(line, "player %f %f %f %f", &s->x, &s->z, &s->yaw, &s->pitch) == 4) got |= 8;
        else if (sscanf(line, "ammo %f %f %d %d", &s->bullets, &s->shells, &s->mag1, &s->mag2) == 4) got |= 16;
        else if (sscanf(line, "weapon %d %d", &s->weapon, &s->shotgun) == 2) got |= 32;
        else if (sscanf(line, "defender %d %d", &s->defender, &s->mag3) == 2) ;
        else if (sscanf(line, "horde %d", &s->horde) == 1) got |= 64;
        else if (sscanf(line, "mon %c %f %f %f %f %f", &c, &a, &b, &hp, &rise, &seen) == 6) {
            ok = s->nmon < MAXMON && c && strchr("EKDSRV", c) && inMap(a, b) && hp > 0 && rise >= 0 && rise <= 1 && isfinite(seen);
            if (ok) {
                s->mon[s->nmon].c = c; s->mon[s->nmon].x = a; s->mon[s->nmon].z = b;
                s->mon[s->nmon].hp = hp; s->mon[s->nmon].rise = rise; s->mon[s->nmon].seen = seen;
                s->nmon++;
            }
        }
        else if (sscanf(line, "pick %d %d %f", &i, &taken, &a) == 3) {
            if (i >= 0 && i < MAXPICK && isfinite(a)) { s->pick[i].set = 1; s->pick[i].taken = taken != 0; s->pick[i].respawn = a; }
        }
        else if (sscanf(line, "door %d %f", &i, &a) == 2) { if (i >= 0 && i < MAXDOOR && a >= 0 && a <= 1) s->door[i] = a; }
        else if (!strncmp(line, "end", 3)) end = 1;
    }
    fclose(f);
    return ok && end && got == 127 && s->level >= 0 && s->level < nlevels && s->health > 0 && s->health <= 100 &&
           inMap(s->x, s->z) && isfinite(s->yaw) && fabsf(s->pitch) <= 1.6f && s->playTime >= 0 && s->playTime < 1e9 && s->levelTime >= 0 && s->levelTime < 1e9 &&
           s->bullets >= 0 && s->bullets <= 1e6 && s->shells >= 0 && s->shells <= 1e6 && s->mag1 >= 0 && s->mag1 <= MAG_PISTOL && s->mag2 >= 0 && s->mag2 <= MAG_SHOTGUN && s->mag3 >= 0 && s->mag3 <= MAG_DEFENDER &&
           s->weapon >= 0 && s->weapon < NWEAPONS && (s->weapon != 2 || s->shotgun) && (s->weapon != 3 || s->defender) && s->horde >= 0 && s->horde <= MAXWAVES;
}

int loadGame(int slot, double *playTime) {
    static Snap s;
    if (!readSnap(slot, &s)) return 0;
    level = s.level;
    resetLevel();                                /* the map as it starts, then what had changed */
    playerX = s.x; playerZ = s.z; playerYaw = s.yaw; pitch = s.pitch;
    health = s.health; bullets = s.bullets; shells = s.shells;
    curWeapon = s.weapon; owned[2] = s.shotgun != 0; owned[3] = s.defender != 0;
    resetPlayerMotion();                         /* body at the new place; clears horde and magazines */
    magAmmo[1] = s.mag1; magAmmo[2] = s.mag2; magAmmo[3] = s.mag3; horde = s.horde;
    levelTime = s.levelTime; *playTime = s.playTime;
    camY = groundH(playerX, playerZ) + 1.8f;
    nmon = 0;
    for (int i = 0; i < s.nmon; i++) {
        Mon *m = addMon(s.mon[i].c, s.mon[i].x, s.mon[i].z);
        if (!m) break;
        m->y = groundH(m->x, m->z) + monStats[m->type].altitude;
        m->hp = fminf(s.mon[i].hp, m->maxhp);
        m->rise = s.mon[i].rise; m->rising = m->rise > 0 && m->rise < 1; m->seen = s.mon[i].seen;
    }
    for (int i = 0; i < npick; i++)
        if (s.pick[i].set) { picks[i].taken = s.pick[i].taken; picks[i].respawn = s.pick[i].respawn; }
    for (int i = 0; i < ndoor; i++)
        if (s.door[i] >= 0) doors[i].open = s.door[i];
    setMsg("GAME LOADED");
    return 1;
}

/* what the menu shows for a slot */
const char *saveLabel(int slot) {
    static char out[64];
    static Snap s;
    char path[1024], line[128], date[32] = "";
    if (!saveUsed(slot)) snprintf(out, sizeof(out), "%d  EMPTY", slot + 1);
    else if (!readSnap(slot, &s)) snprintf(out, sizeof(out), "%d  DAMAGED", slot + 1);
    else {
        savePath(slot, "sav", path, sizeof(path));
        FILE *f = fopen(path, "r");
        while (f && fgets(line, sizeof(line), f))
            if (sscanf(line, "date %31[^\r\n]", date) == 1) break;
        if (f) fclose(f);
        snprintf(out, sizeof(out), "%d  LEVEL %d  %s", slot + 1, s.level + 1, date);
    }
    return out;
}
