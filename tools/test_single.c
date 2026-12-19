/* One copy at a time: while we hold the lock a second process is refused, and gets it after the release. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "forest.h"
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>

static int otherProcessGetsIt(void) {              /* a second copy of the game, as a child */
    pid_t p = fork();
    if (!p) _exit(singleAcquire() ? 0 : 1);
    int st;
    waitpid(p, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

int main(void) {
    setenv("FOREST_AUTOPLAY", "1", 1);               /* no message box in a test */
    if (!singleAcquire()) { puts("single: the game is running, skipped"); return 0; }
    assert(!otherProcessGetsIt());                   /* we hold it: refused */
    singleRelease();
    assert(otherProcessGetsIt());                    /* free again, as after a relaunch */
    puts("single: ok");
    return 0;
}
#else
int main(void) { puts("single: skipped on Windows"); return 0; }
#endif
