/* SHADER — GLSL 1.20 compilation (legacy OpenGL 2.1 context).
 * If a program does not compile, glslProgram returns 0 and its user
 * stays on the fixed pipeline. FOREST_NOSHADER=1 disables them all. */
#include "forest.h"

static GLuint compile(GLenum type, const char *src, const char *name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "shader %s (%s): %s\n", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint glslProgram(const char *name, const char *vs, const char *fs) {
    const char *off = getenv("FOREST_NOSHADER");
    if (off && *off && *off != '0') return 0;
    GLuint v = compile(GL_VERTEX_SHADER, vs, name), f = compile(GL_FRAGMENT_SHADER, fs, name);
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "shader %s (link): %s\n", name, log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}
