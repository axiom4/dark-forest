/* Static models from assets/models/<type>/<name>.obj: world props, gate,
 * menhir, mound of the buried (props/), first-person hands (player/),
 * arm from the ground (monsters/). The name passed includes the folder.
 *
 * Format (written by tools/gen_props.py and tools/gen_hands.c, editable in
 * Blender): "v x y z [r g b]" with optional per-vertex color, vt, vn,
 * faces v/vt/vn or v//vn (polygons as fans). mtllib + usemtl: map_Kd is the
 * name of a texture in assets/textures, Ke the emission; "none" or no
 * usemtl = leaves the texture alone (the caller picks it). Game
 * coordinates, without the monster rotation (BAKEX/BAKEZ in model.c).
 *
 * objList compiles a display list on the first call and remembers it. */
#include "forest.h"
#include <ctype.h>

void objFree(ObjMesh *o) { free(o->v); free(o->mat); free(o->grp); free(o->gname); memset(o, 0, sizeof(*o)); }

static void readMtl(ObjMesh *o, const char *obj, const char *file) {   /* file next to obj */
    char path[200], line[256];
    if (strchr(file, '/') || strchr(file, '\\')) return;         /* only in the model's folder */
    const char *sl = strrchr(obj, '/');
    snprintf(path, sizeof(path), "%.*s%s", sl ? (int)(sl - obj + 1) : 0, obj, file);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "newmtl ", 7) && o->nm < 32) {
            ObjMat *m = &o->m[o->nm++];
            memset(m, 0, sizeof(*m));
            m->kd[0] = m->kd[1] = m->kd[2] = 0.8f;
            sscanf(line + 7, "%31s", m->name);
        } else if (o->nm && !strncmp(line, "Kd ", 3)) sscanf(line + 3, "%f %f %f", &o->m[o->nm - 1].kd[0], &o->m[o->nm - 1].kd[1], &o->m[o->nm - 1].kd[2]);
        else if (o->nm && !strncmp(line, "map_Kd ", 7)) sscanf(line + 7, "%31s", o->m[o->nm - 1].tex);
        else if (o->nm && !strncmp(line, "Ke ", 3)) sscanf(line + 3, "%f %f %f", &o->m[o->nm - 1].ke[0], &o->m[o->nm - 1].ke[1], &o->m[o->nm - 1].ke[2]);
    }
    fclose(f);
}

/* indices of a face vertex "v", "v/t", "v//n", "v/t/n" (1-based, negatives from the end) */
static int idx1(const char **s) {          /* outside int = 0, i.e. invalid index */
    long v = strtol(*s, (char **)s, 10);
    return v < -100000000 || v > 100000000 ? 0 : (int)v;
}
static const char *faceIdx(const char *s, int *vi, int *ti, int *ni) {
    *vi = idx1(&s); *ti = *ni = 0;
    if (*s == '/') {
        s++;
        if (*s != '/') *ti = idx1(&s);
        if (*s == '/') { s++; *ni = idx1(&s); }
    }
    return s;
}

static int grow(void **p, int *cap, int n, size_t sz) {
    if (n < *cap) return 1;
    int c = *cap ? *cap * 2 : 1024;
    void *q = realloc(*p, (size_t)c * sz);
    if (!q) return 0;
    *p = q; *cap = c;
    return 1;
}

int objParse(const char *path, ObjMesh *o) {
    memset(o, 0, sizeof(*o));
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    float *VP = 0, *VT = 0, *VN = 0;          /* VP: 6 floats (pos + color) */
    int np = 0, nt = 0, nn = 0, cp = 0, ct = 0, cn = 0, cv = 0, cm = 0, cg = 0, cgn = 0, cur = -1, curg = -1;
    char line[4096];                          /* 64 "v/t/n" vertices of 7 digits fit comfortably */
    while (fgets(line, sizeof(line), f)) {
        if (!strchr(line, '\n')) {                 /* longer than the buffer: drop the rest, it is not a new line */
            int ch;
            while ((ch = fgetc(f)) != '\n' && ch != EOF) {}
        }
        if (line[0] == 'v' && line[1] == ' ') {
            if (!grow((void **)&VP, &cp, np, 6 * sizeof(float))) break;
            float *q = VP + np * 6;
            q[3] = q[4] = q[5] = 1;
            if (sscanf(line + 2, "%f %f %f %f %f %f", q, q + 1, q + 2, q + 3, q + 4, q + 5) >= 3) np++;
        } else if (line[0] == 'v' && line[1] == 't') {
            if (!grow((void **)&VT, &ct, nt, 2 * sizeof(float))) break;
            if (sscanf(line + 3, "%f %f", VT + nt * 2, VT + nt * 2 + 1) == 2) nt++;
        } else if (line[0] == 'v' && line[1] == 'n') {
            if (!grow((void **)&VN, &cn, nn, 3 * sizeof(float))) break;
            if (sscanf(line + 3, "%f %f %f", VN + nn * 3, VN + nn * 3 + 1, VN + nn * 3 + 2) == 3) nn++;
        } else if (!strncmp(line, "mtllib ", 7)) {
            char file[64] = "";
            sscanf(line + 7, "%63s", file);
            readMtl(o, path, file);
        } else if (!strncmp(line, "usemtl ", 7)) {
            char mn[32] = "";
            sscanf(line + 7, "%31s", mn);
            cur = -1;
            for (int k = 0; k < o->nm; k++) if (!strcmp(o->m[k].name, mn)) cur = k;
        } else if ((line[0] == 'o' || line[0] == 'g') && line[1] == ' ') {
            if (!grow((void **)&o->gname, &cgn, o->ng, 32)) break;
            o->gname[o->ng][0] = 0;
            sscanf(line + 2, "%31s", o->gname[o->ng]);
            curg = o->ng++;
        } else if (line[0] == 'f' && line[1] == ' ') {
            int vi[64], ti[64], ni[64], n = 0;            /* hero.obj has 48-sided polygons */
            const char *s = line + 2;
            while (n < 64) {
                while (*s == ' ' || *s == '\t') s++;
                if (!isdigit((unsigned char)*s) && *s != '-') break;
                s = faceIdx(s, &vi[n], &ti[n], &ni[n]);
                if (vi[n] < 0) vi[n] += np + 1;
                if (ti[n] < 0) ti[n] += nt + 1;
                if (ni[n] < 0) ni[n] += nn + 1;
                n++;
            }
            for (int k = 1; k + 1 < n; k++) {
                int c3[3] = {0, k, k + 1}, ok = 1;
                for (int q = 0; q < 3; q++) ok &= vi[c3[q]] >= 1 && vi[c3[q]] <= np;
                if (!ok) continue;
                if (!grow((void **)&o->v, &cv, o->ntri, 33 * sizeof(float)) ||
                    !grow((void **)&o->mat, &cm, o->ntri, sizeof(int)) ||
                    !grow((void **)&o->grp, &cg, o->ntri, sizeof(int))) goto done;
                float *d = o->v + o->ntri * 33;
                for (int q = 0; q < 3; q++, d += 11) {
                    int a = vi[c3[q]] - 1, t = ti[c3[q]] - 1, m = ni[c3[q]] - 1;
                    memcpy(d, VP + a * 6, 3 * sizeof(float));
                    if (m >= 0 && m < nn) memcpy(d + 3, VN + m * 3, 3 * sizeof(float)); else d[3] = d[5] = 0, d[4] = 1;
                    if (t >= 0 && t < nt) memcpy(d + 6, VT + t * 2, 2 * sizeof(float)); else d[6] = d[7] = 0;
                    memcpy(d + 8, VP + a * 6 + 3, 3 * sizeof(float));
                }
                o->grp[o->ntri] = curg;
                o->mat[o->ntri++] = cur;
            }
        }
    }
done:
    fclose(f);
    free(VP); free(VT); free(VN);
    return o->ntri > 0;
}

/* triangles only, 9 floats per vertex (position, normal, color), no GL:
 * can be called from another thread. NULL if the file is missing */
float *objTris9(const char *name, int *nverts) {
    char path[160];
    snprintf(path, sizeof(path), "assets/models/%s.obj", name);
    ObjMesh o;
    *nverts = 0;
    if (!objParse(path, &o)) { objFree(&o); fprintf(stderr, "objmesh: loading failed %s\n", path); return 0; }
    float *t = malloc(sizeof(float) * 27 * o.ntri);
    if (t)
        for (int v = 0; v < o.ntri * 3; v++) {
            memcpy(t + v * 9, o.v + v * 11, 6 * sizeof(float));
            memcpy(t + v * 9 + 6, o.v + v * 11 + 8, 3 * sizeof(float));
        }
    *nverts = t ? o.ntri * 3 : 0;
    objFree(&o);
    return t;
}

#ifndef OBJMESH_NO_GL
GLuint objList(const char *name) {
    static struct { char name[32]; GLuint list; } cache[64];
    static int ncache;
    for (int i = 0; i < ncache; i++) if (!strcmp(cache[i].name, name)) return cache[i].list;
    char path[160];
    snprintf(path, sizeof(path), "assets/models/%s.obj", name);
    ObjMesh o;
    if (!objParse(path, &o)) fprintf(stderr, "objmesh: loading failed %s\n", path);
    GLuint tex[32] = {0};
    for (int k = 0; k < o.nm; k++) if (o.m[k].tex[0]) tex[k] = texGet(o.m[k].tex);   /* before glNewList: the loading does not end up in the list */
    GLuint l = gfxMeshNew();
    gfxMeshBegin(l);
    int cur = -2, emis = 0;
    static const GLfloat noem[4] = {0, 0, 0, 1};
    gfxBegin(GL_TRIANGLES);
    for (int t = 0; t < o.ntri; t++) {
        if (o.mat[t] != cur) {
            cur = o.mat[t];
            gfxEnd();
            if (cur >= 0 && tex[cur]) gfxBindTexture(GL_TEXTURE_2D, tex[cur]);
            const float *ke = cur >= 0 ? o.m[cur].ke : noem;
            if (emis || ke[0] + ke[1] + ke[2] > 0) {
                GLfloat em[4] = {ke[0], ke[1], ke[2], 1};
                gfxMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, em);
                emis = ke[0] + ke[1] + ke[2] > 0;
            }
            gfxBegin(GL_TRIANGLES);
        }
        const float *d = o.v + t * 33;
        for (int q = 0; q < 3; q++, d += 11) {
            gfxColor3fv(d + 8); gfxNormal3fv(d + 3); gfxTexCoord2fv(d + 6); gfxVertex3fv(d);
        }
    }
    gfxEnd();
    if (emis) gfxMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noem);
    gfxMeshEnd();
    objFree(&o);
    if (ncache < 64) { snprintf(cache[ncache].name, 32, "%s", name); cache[ncache++].list = l; }
    else fprintf(stderr, "objmesh: list cache full (64), raise it\n");
    return l;
}
#endif
