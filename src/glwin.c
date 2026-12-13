/* Loader for the OpenGL functions newer than 1.1 (Windows only, see include/glwin.h). */
#include "forest.h"

#ifdef _WIN32
#define X(type, name) type name;
GL_WIN_FUNCS(X)
#undef X

int glWinLoad(void) {
    int ok = 1;
#define X(type, name) if (!(name = (type)SDL_GL_GetProcAddress(#name + 2))) ok = 0;    /* + 2 skips "df" */
    GL_WIN_FUNCS(X)
#undef X
    return ok;
}
#endif
