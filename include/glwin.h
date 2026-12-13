/* opengl32.dll only exports OpenGL 1.1: everything newer is loaded at run time (src/glwin.c). */
#ifndef GLWIN_H
#define GLWIN_H

/* windows.h leftovers that clash with variable names */
#undef near
#undef far

#define GL_WIN_FUNCS(X) \
    X(PFNGLACTIVETEXTUREPROC, dfglActiveTexture) \
    X(PFNGLATTACHSHADERPROC, dfglAttachShader) \
    X(PFNGLCOMPILESHADERPROC, dfglCompileShader) \
    X(PFNGLCREATEPROGRAMPROC, dfglCreateProgram) \
    X(PFNGLCREATESHADERPROC, dfglCreateShader) \
    X(PFNGLDELETEPROGRAMPROC, dfglDeleteProgram) \
    X(PFNGLDELETESHADERPROC, dfglDeleteShader) \
    X(PFNGLGENERATEMIPMAPPROC, dfglGenerateMipmap) \
    X(PFNGLGETPROGRAMINFOLOGPROC, dfglGetProgramInfoLog) \
    X(PFNGLGETPROGRAMIVPROC, dfglGetProgramiv) \
    X(PFNGLGETSHADERINFOLOGPROC, dfglGetShaderInfoLog) \
    X(PFNGLGETSHADERIVPROC, dfglGetShaderiv) \
    X(PFNGLGETUNIFORMLOCATIONPROC, dfglGetUniformLocation) \
    X(PFNGLLINKPROGRAMPROC, dfglLinkProgram) \
    X(PFNGLSHADERSOURCEPROC, dfglShaderSource) \
    X(PFNGLUNIFORM1FPROC, dfglUniform1f) \
    X(PFNGLUNIFORM1IPROC, dfglUniform1i) \
    X(PFNGLUNIFORM2FPROC, dfglUniform2f) \
    X(PFNGLUNIFORM3FPROC, dfglUniform3f) \
    X(PFNGLUNIFORM4FPROC, dfglUniform4f) \
    X(PFNGLUNIFORMMATRIX4FVPROC, dfglUniformMatrix4fv) \
    X(PFNGLUSEPROGRAMPROC, dfglUseProgram)

#define X(type, name) extern type name;
GL_WIN_FUNCS(X)
#undef X

#define glActiveTexture dfglActiveTexture
#define glAttachShader dfglAttachShader
#define glCompileShader dfglCompileShader
#define glCreateProgram dfglCreateProgram
#define glCreateShader dfglCreateShader
#define glDeleteProgram dfglDeleteProgram
#define glDeleteShader dfglDeleteShader
#define glGenerateMipmap dfglGenerateMipmap
#define glGetProgramInfoLog dfglGetProgramInfoLog
#define glGetProgramiv dfglGetProgramiv
#define glGetShaderInfoLog dfglGetShaderInfoLog
#define glGetShaderiv dfglGetShaderiv
#define glGetUniformLocation dfglGetUniformLocation
#define glLinkProgram dfglLinkProgram
#define glShaderSource dfglShaderSource
#define glUniform1f dfglUniform1f
#define glUniform1i dfglUniform1i
#define glUniform2f dfglUniform2f
#define glUniform3f dfglUniform3f
#define glUniform4f dfglUniform4f
#define glUniformMatrix4fv dfglUniformMatrix4fv
#define glUseProgram dfglUseProgram

int glWinLoad(void);    /* after creating the context; 0 = a function is missing */

#endif
