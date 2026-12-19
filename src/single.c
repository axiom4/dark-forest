/* SINGLE — one copy of the game at a time (desktop only). The OS drops the lock if the game dies. */
#include "forest.h"
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
static HANDLE mutex;
#elif !defined(MOBILE)
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
static int lockFd = -1;
#endif

/* 1 = we are the only one (or cannot tell: never block the game on a lock failure); 0 = another copy runs.
   FOREST_MULTI=1 skips the check, for tests that start several. */
int singleAcquire(void) {
    if (getenv("FOREST_MULTI")) return 1;
#if defined(_WIN32)
    mutex = CreateMutexA(NULL, FALSE, "Local\\DarkForestSingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex); mutex = NULL;
        if (!getenv("FOREST_AUTOPLAY") && !getenv("FOREST_SHOT"))
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "DARK FOREST", "The game is already running.", NULL);
        return 0;
    }
#elif !defined(MOBILE)
    char path[1024] = "/tmp/dark-forest.lock";
    char *dir = SDL_GetPrefPath("dark-forest", "dark-forest");
    if (dir) { snprintf(path, sizeof path, "%slock", dir); SDL_free(dir); }
    lockFd = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lockFd >= 0 && flock(lockFd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK) {
        close(lockFd); lockFd = -1;
        fprintf(stderr, "DARK FOREST is already running (FOREST_MULTI=1 allows several)\n");
        if (!getenv("FOREST_AUTOPLAY") && !getenv("FOREST_SHOT"))      /* a test run has nobody to click the box */
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "DARK FOREST", "The game is already running.", NULL);
        return 0;
    }
#endif
    return 1;
}

/* before relaunching ourselves (renderer change): the new copy must find the lock free */
void singleRelease(void) {
#if defined(_WIN32)
    if (mutex) CloseHandle(mutex);
    mutex = NULL;
#elif !defined(MOBILE)
    if (lockFd >= 0) close(lockFd);
    lockFd = -1;
#endif
}
