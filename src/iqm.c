/* IQM version 2 reader (http://sauerbraten.org/iqm/): positions, normals,
 * blend weights, joints and animations. The file is not trusted: every offset,
 * count and index is checked. Assumes a little-endian CPU. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iqm.h"

#define MAXFILE (32 * 1024 * 1024)

enum { H_VERSION, H_SIZE, H_FLAGS, H_NTEXT, H_OTEXT, H_NMESH, H_OMESH, H_NVA, H_NVERT, H_OVA,
       H_NTRI, H_OTRI, H_OADJ, H_NJOINT, H_OJOINT, H_NPOSE, H_OPOSE, H_NANIM, H_OANIM,
       H_NFRAME, H_NCHAN, H_OFRAME, H_COUNT = 27 };

/* n elements of size bytes at ofs are inside the file */
static int inside(size_t len, uint32_t ofs, uint32_t n, size_t size) {
    return ofs <= len && n <= (len - ofs) / size;
}

static void getName(char out[32], const unsigned char *d, const uint32_t *h, uint32_t at) {
    out[0] = 0;
    if (at < h[H_NTEXT]) snprintf(out, 32, "%.*s", (int)(h[H_NTEXT] - at), (const char *)d + h[H_OTEXT] + at);
}

static int parse(Iqm *q, const unsigned char *d, size_t len) {
    uint32_t h[H_COUNT];
    if (len < 16 + sizeof(h) || memcmp(d, "INTERQUAKEMODEL", 16)) return 0;
    memcpy(h, d + 16, sizeof(h));
    if (h[H_VERSION] != 2 || h[H_SIZE] != len) return 0;
    uint32_t nv = h[H_NVERT], nt = h[H_NTRI], nj = h[H_NJOINT], nm = h[H_NMESH], na = h[H_NANIM],
             nf = h[H_NFRAME], nc = h[H_NCHAN];
    if (!nv || !nt || !nm || !na || !nf || !nj || nj > IQM_MAXJOINTS || h[H_NPOSE] != nj ||
        nv > 1000000 || nt > 1000000 || nm > 256 || na > 64 || nf > 10000 || nc > nj * 10) return 0;
    if (!inside(len, h[H_OTEXT], h[H_NTEXT], 1) || !inside(len, h[H_OMESH], nm, 24) ||
        !inside(len, h[H_OVA], h[H_NVA], 20) || !inside(len, h[H_OTRI], nt, 12) ||
        !inside(len, h[H_OJOINT], nj, 48) || !inside(len, h[H_OPOSE], nj, 88) ||
        !inside(len, h[H_OANIM], na, 20) || !inside(len, h[H_OFRAME], nf * nc, 2)) return 0;
    q->nvert = (int)nv; q->ntri = (int)nt; q->njoint = (int)nj; q->nmesh = (int)nm;
    q->nanim = (int)na; q->nframe = (int)nf;
    q->pos = malloc(nv * 3 * sizeof(float));
    q->nrm = malloc(nv * 3 * sizeof(float));
    q->bi = malloc((size_t)nv * 4);
    q->bw = malloc((size_t)nv * 4);
    q->tri = malloc(nt * 3 * sizeof(unsigned));
    q->mesh = calloc(nm, sizeof(IqmMesh));
    q->anim = calloc(na, sizeof(IqmAnim));
    q->frames = malloc((size_t)nf * nj * IQM_POSE * sizeof(float));
    if (!q->pos || !q->nrm || !q->bi || !q->bw || !q->tri || !q->mesh || !q->anim || !q->frames) return 0;

    int found = 0;
    for (uint32_t i = 0; i < h[H_NVA]; i++) {
        uint32_t va[5];                             /* type, flags, format, size, offset */
        memcpy(va, d + h[H_OVA] + i * 20, sizeof(va));
        void *dst = 0;
        uint32_t fmt = 7, size = 3;                 /* 7 float, 1 ubyte */
        int bit = 0;
        if (va[0] == 0) { dst = q->pos; bit = 1; }
        else if (va[0] == 1) { dst = q->uv = realloc(q->uv, nv * 2 * sizeof(float)); size = 2; if (!dst) return 0; }     /* optional */
        else if (va[0] == 2) { dst = q->nrm; bit = 2; }
        else if (va[0] == 4) { dst = q->bi; bit = 4; fmt = 1; size = 4; }
        else if (va[0] == 5) { dst = q->bw; bit = 8; fmt = 1; size = 4; }
        else continue;
        uint32_t each = size * (fmt == 7 ? 4 : 1);
        if (va[2] != fmt || va[3] != size || !inside(len, va[4], nv, each)) return 0;
        memcpy(dst, d + va[4], (size_t)nv * each);
        found |= bit;
    }
    if (found != 15) return 0;
    for (size_t i = 0; i < (size_t)nv * 4; i++) if (q->bi[i] >= nj) return 0;
    memcpy(q->tri, d + h[H_OTRI], (size_t)nt * 12);
    for (size_t i = 0; i < (size_t)nt * 3; i++) if (q->tri[i] >= nv) return 0;

    for (uint32_t i = 0; i < nm; i++) {
        uint32_t m[6];                              /* name, material, first vert, verts, first tri, tris */
        memcpy(m, d + h[H_OMESH] + i * 24, sizeof(m));
        if (m[2] > nv || m[3] > nv - m[2] || m[4] > nt || m[5] > nt - m[4]) return 0;
        getName(q->mesh[i].name, d, h, m[0]);
        q->mesh[i].first_vert = (int)m[2]; q->mesh[i].nvert = (int)m[3];
        q->mesh[i].first_tri = (int)m[4];  q->mesh[i].ntri = (int)m[5];
    }
    for (uint32_t i = 0; i < nj; i++) {
        uint32_t name;
        int32_t parent;
        float t[3];
        const unsigned char *j = d + h[H_OJOINT] + i * 48;
        memcpy(&name, j, 4); memcpy(&parent, j + 4, 4); memcpy(t, j + 8, 12);
        if (parent < -1 || parent >= (int32_t)i) return 0;          /* parents first */
        getName(q->joint[i].name, d, h, name);
        q->joint[i].parent = parent;
        for (int k = 0; k < 3; k++) q->joint[i].head[k] = t[k] + (parent >= 0 ? q->joint[parent].head[k] : 0);
    }
    for (uint32_t i = 0; i < na; i++) {
        uint32_t a[5];                              /* name, first frame, frames, rate, flags */
        memcpy(a, d + h[H_OANIM] + i * 20, sizeof(a));
        if (!a[2] || a[1] > nf || a[2] > nf - a[1]) return 0;
        getName(q->anim[i].name, d, h, a[0]);
        q->anim[i].first = (int)a[1]; q->anim[i].n = (int)a[2];
    }
    uint32_t mask[IQM_MAXJOINTS], used = 0;
    float range[IQM_MAXJOINTS][20];                 /* 10 offsets, 10 scales */
    for (uint32_t i = 0; i < nj; i++) {
        const unsigned char *p = d + h[H_OPOSE] + i * 88;
        memcpy(&mask[i], p + 4, 4);
        memcpy(range[i], p + 8, sizeof(range[i]));
        for (int c = 0; c < 10; c++) used += (mask[i] >> c) & 1;
    }
    if (used != nc) return 0;
    const unsigned char *src = d + h[H_OFRAME];
    float *out = q->frames;
    for (uint32_t f = 0; f < nf; f++)
        for (uint32_t i = 0; i < nj; i++, out += IQM_POSE) {
            float v[10];
            for (int c = 0; c < 10; c++) {
                v[c] = range[i][c];
                if ((mask[i] >> c) & 1) {
                    uint16_t u;
                    memcpy(&u, src, 2);
                    src += 2;
                    v[c] += u * range[i][10 + c];
                }
            }
            memcpy(out, v, IQM_POSE * sizeof(float));               /* scale is ignored */
        }
    return 1;
}

Iqm *iqmLoad(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    long len = -1;
    if (!fseek(f, 0, SEEK_END)) len = ftell(f);
    unsigned char *d = len > 0 && len <= MAXFILE && !fseek(f, 0, SEEK_SET) ? malloc((size_t)len) : 0;
    int read = d && fread(d, 1, (size_t)len, f) == (size_t)len;
    fclose(f);
    Iqm *q = read ? calloc(1, sizeof(Iqm)) : 0;
    if (q && !parse(q, d, (size_t)len)) { iqmFree(q); q = 0; }
    if (!q) fprintf(stderr, "iqm: invalid file %s\n", path);
    free(d);
    return q;
}

void iqmFree(Iqm *q) {
    if (!q) return;
    free(q->pos); free(q->nrm); free(q->uv); free(q->bi); free(q->bw); free(q->tri);
    free(q->mesh); free(q->anim); free(q->frames); free(q);
}

int iqmAnim(const Iqm *q, const char *name) {
    for (int i = 0; i < q->nanim; i++) if (!strcmp(q->anim[i].name, name)) return i;
    return -1;
}

int iqmJoint(const Iqm *q, const char *name) {
    for (int i = 0; i < q->njoint; i++) if (!strcmp(q->joint[i].name, name)) return i;
    return -1;
}

void iqmBlend(float *pose, const float *other, int njoint, float w) {
    if (w <= 0) return;
    if (w > 1) w = 1;
    for (int j = 0; j < njoint; j++, pose += IQM_POSE, other += IQM_POSE) {
        float dot = pose[3] * other[3] + pose[4] * other[4] + pose[5] * other[5] + pose[6] * other[6];
        float sign = dot < 0 ? -1 : 1, len = 0;
        for (int k = 0; k < 3; k++) pose[k] += (other[k] - pose[k]) * w;
        for (int k = 3; k < 7; k++) { pose[k] += (other[k] * sign - pose[k]) * w; len += pose[k] * pose[k]; }
        len = sqrtf(len > 1e-12f ? len : 1);
        for (int k = 3; k < 7; k++) pose[k] /= len;
    }
}

void iqmSample(const Iqm *q, int anim, float frame, int loop, float *pose) {
    const IqmAnim *a = &q->anim[anim];
    /* a looping animation repeats its first frame at the end */
    float last = (float)(a->n - 1);
    if (loop && last > 0) { frame = fmodf(frame, last); if (frame < 0) frame += last; }
    if (!(frame > 0)) frame = 0;
    if (frame > last) frame = last;
    int i = (int)frame, j = i + 1 < a->n ? i + 1 : i;
    size_t size = (size_t)q->njoint * IQM_POSE;
    memcpy(pose, q->frames + (size_t)(a->first + i) * size, size * sizeof(float));
    iqmBlend(pose, q->frames + (size_t)(a->first + j) * size, q->njoint, frame - (float)i);
}

void iqmPoint(const IqmMat m, const float p[3], float out[3]) {
    for (int r = 0; r < 3; r++)
        out[r] = m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3];
}

void iqmMul(IqmMat out, const IqmMat a, const IqmMat b) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            out[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c]
                           + (c == 3 ? a[r * 4 + 3] : 0);
}

/* rotation from a quaternion, with the point c moving to "to" */
static void matQuat(IqmMat m, const float *q, const float c[3], const float to[3]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
                  2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                  2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
    for (int i = 0; i < 3; i++) {
        memcpy(m + i * 4, r + i * 3, 3 * sizeof(float));
        m[i * 4 + 3] = to[i] - r[i * 3] * c[0] - r[i * 3 + 1] * c[1] - r[i * 3 + 2] * c[2];
    }
}

void iqmRotation(IqmMat out, const float axis[3], float a, const float c[3]) {
    float s = sinf(a / 2), q[4] = {axis[0] * s, axis[1] * s, axis[2] * s, cosf(a / 2)};
    matQuat(out, q, c, c);
}

void iqmAim(IqmMat out, const float from[3], const float to[3], const float c[3], const float at[3]) {
    float a[3], b[3], la = sqrtf(from[0] * from[0] + from[1] * from[1] + from[2] * from[2]),
          lb = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    for (int k = 0; k < 3; k++) { a[k] = from[k] / fmaxf(la, 1e-6f); b[k] = to[k] / fmaxf(lb, 1e-6f); }
    float v[4] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0],
                  1 + a[0] * b[0] + a[1] * b[1] + a[2] * b[2]};
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
    if (len < 1e-3f) v[0] = 1, v[1] = v[2] = v[3] = 0, len = 1;     /* opposite: half turn around X */
    for (int k = 0; k < 4; k++) v[k] /= len;
    matQuat(out, v, c, at);
}

void iqmFollow(const Iqm *q, IqmMat *skin, int joint, const IqmMat before) {
    IqmMat inv, move, t;                            /* rigid: the inverse is the transpose */
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) inv[r * 4 + c] = before[c * 4 + r];
        inv[r * 4 + 3] = -(before[r] * before[3] + before[4 + r] * before[7] + before[8 + r] * before[11]);
    }
    iqmMul(move, skin[joint], inv);
    for (int j = joint + 1; j < q->njoint; j++) {   /* parents come first */
        int p = j;
        while (p > joint) p = q->joint[p].parent;
        if (p != joint) continue;
        iqmMul(t, move, skin[j]);
        memcpy(skin[j], t, sizeof(IqmMat));
    }
}

void iqmSkin(const Iqm *q, const float *pose, IqmMat *skin) {
    for (int j = 0; j < q->njoint; j++, pose += IQM_POSE) {
        int p = q->joint[j].parent;
        float to[3];                                /* where the joint goes, in the parent's rest frame */
        for (int k = 0; k < 3; k++) to[k] = pose[k] + (p >= 0 ? q->joint[p].head[k] : 0);
        IqmMat local;
        matQuat(local, pose + 3, q->joint[j].head, to);
        if (p < 0) memcpy(skin[j], local, sizeof(IqmMat));
        else iqmMul(skin[j], skin[p], local);
    }
}

void iqmVertex(const Iqm *q, const IqmMat *skin, int v, float pos[3], float nrm[3]) {
    const float *p = q->pos + v * 3, *n = q->nrm + v * 3;
    float x = 0, y = 0, z = 0, a = 0, b = 0, c = 0;
    for (int k = 0; k < 4; k++) {
        int w8 = q->bw[v * 4 + k];
        if (!w8) continue;
        float w = (float)w8 * (1.0f / 255.0f);
        const float *m = skin[q->bi[v * 4 + k]];
        x += w * (m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3]);
        y += w * (m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7]);
        z += w * (m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]);
        if (nrm) {                                  /* not renormalized: GL_NORMALIZE is on */
            a += w * (m[0] * n[0] + m[1] * n[1] + m[2] * n[2]);
            b += w * (m[4] * n[0] + m[5] * n[1] + m[6] * n[2]);
            c += w * (m[8] * n[0] + m[9] * n[1] + m[10] * n[2]);
        }
    }
    pos[0] = x; pos[1] = y; pos[2] = z;
    if (nrm) nrm[0] = a, nrm[1] = b, nrm[2] = c;
}
