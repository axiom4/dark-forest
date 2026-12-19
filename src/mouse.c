/* MOUSE — does this machine give us relative mouse motion? */
#include "forest.h"

/* In a VM the guest gets an absolute pointer: the compositor never sends relative motion, so the
   game must read the plain cursor steps. FOREST_ABSMOUSE=0/1 overrides the guess. Linux desktop only. */
int mouseAbsolute(void) {
#if defined(__linux__) && !defined(MOBILE)
    const char *env = getenv("FOREST_ABSMOUSE");
    if (env) return atoi(env);
    char v[64] = "";
    FILE *f = fopen("/sys/class/dmi/id/sys_vendor", "r");
    if (f) { if (!fgets(v, sizeof v, f)) v[0] = 0; fclose(f); }
    return strstr(v, "Parallels") || strstr(v, "VMware") || strstr(v, "QEMU") || strstr(v, "innotek");
#else
    return 0;
#endif
}
