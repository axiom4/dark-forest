/* Skinned models in IQM format (tools/gen_anim_grunt.py, gen_hero_blend.py): loading, poses and
 * CPU skinning. No GL. Joints have no bind rotation: a pose is, per joint,
 * the translation from the parent and a rotation around the model axes. */
#ifndef IQM_H
#define IQM_H

#define IQM_MAXJOINTS 64
#define IQM_POSE 7                  /* per joint: translation xyz, quaternion xyzw */

typedef struct { char name[32]; int first_vert, nvert, first_tri, ntri; } IqmMesh;
typedef struct { char name[32]; int parent; float head[3]; } IqmJoint;      /* head: rest position */
typedef struct { char name[32]; int first, n; } IqmAnim;

typedef struct {
    int nvert, ntri, njoint, nmesh, nanim, nframe;
    float *pos, *nrm;               /* 3 per vertex, rest pose */
    float *uv;                      /* 2 per vertex, 0 if the file has none */
    unsigned char *bi, *bw;         /* 4 joints and weights (/255) per vertex */
    unsigned *tri;                  /* 3 per triangle */
    float *frames;                  /* nframe * njoint * IQM_POSE */
    IqmMesh *mesh;
    IqmAnim *anim;
    IqmJoint joint[IQM_MAXJOINTS];
} Iqm;

typedef float IqmMat[12];           /* rows of a 3x4: rotation, translation */

Iqm *iqmLoad(const char *path);     /* 0 if missing or invalid */
void iqmFree(Iqm *q);
int iqmAnim(const Iqm *q, const char *name);        /* -1 if not there */
int iqmJoint(const Iqm *q, const char *name);
/* frame counted from the start of the animation, interpolated; loop wraps, else clamps */
void iqmSample(const Iqm *q, int anim, float frame, int loop, float *pose);
void iqmBlend(float *pose, const float *other, int njoint, float w);
/* after skin[joint] was replaced (it was before): the joints below it move with it */
void iqmFollow(const Iqm *q, IqmMat *skin, int joint, const IqmMat before);
void iqmSkin(const Iqm *q, const float *pose, IqmMat *skin);
/* skinned vertex v; nrm may be 0 */
void iqmVertex(const Iqm *q, const IqmMat *skin, int v, float pos[3], float nrm[3]);

/* rotation of angle a (radians, like glRotatef) around the unit axis, about point c */
void iqmRotation(IqmMat out, const float axis[3], float a, const float c[3]);
/* shortest rotation taking direction "from" to "to", with the point c moving to "at" */
void iqmAim(IqmMat out, const float from[3], const float to[3], const float c[3], const float at[3]);
void iqmMul(IqmMat out, const IqmMat a, const IqmMat b);        /* a after b; out != a, b */
void iqmPoint(const IqmMat m, const float p[3], float out[3]);

#endif
