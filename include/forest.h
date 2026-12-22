/* DARK FOREST — shared header
 * Horror FPS in a haunted forest: 4 levels, hilly terrain,
 * trees/tombstones/ruins as cover, zombies and wraiths.
 * SDL3 behind src/gfx.c (OpenGL 3.3 / ES 3.0 or the SDL3 GPU API).
 */
#ifndef FOREST_H
#define FOREST_H

#define GL_SILENCE_DEPRECATION
#include <SDL3/SDL.h>
/* MOBILE: phone, tablet or headset (touch, ES). GLES: OpenGL ES 3.0 instead of desktop GL.
 * QUEST (set by the Quest build in Gradle): the headset, with OpenXR and the stereo view. */
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
#define MOBILE 1
#define GLES 1
#endif
#ifdef SDL_PLATFORM_ANDROID
#include <GLES3/gl3.h>
#define GL_R16 0x822A              /* GL_R16_EXT: needs GL_EXT_texture_norm16, which the Quest GPU has */
#elif defined(SDL_PLATFORM_IOS)
#include <OpenGLES/ES3/gl.h>       /* deprecated by Apple: iOS draws with the GPU backend (Metal) */
#define GL_R16 0x822A
#elif defined(__APPLE__)
#include <OpenGL/gl3.h>             /* core profile: no fixed pipeline here, see gfx.c */
#else
#ifndef _WIN32
#define GL_GLEXT_PROTOTYPES
#endif
#include <SDL3/SDL_opengl.h>
#ifdef _WIN32
#include "glwin.h"
#endif
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"

/* W×H: virtual space for HUD and text (600 high, width follows the window
 * aspect); winW×winH: real viewport pixels. See main.c. */
extern int screenW, screenH, winW, winH;
#define T 4.0f          /* cell size */
#define WH 4.0f         /* wall height */
#define MAPW 32
#define MAPH 32
#define HUDH 72         /* status bar height */
extern float safeL, safeR, safeB;      /* notch, rounded corners and home bar, in the virtual screen (0 on a desktop) */
#define BARH (HUDH + safeB)           /* the bar with the home bar's strip below its text */

/* ------------------------------------------------------------------ */
/* TYPES                                                               */

typedef enum { ST_TITLE, ST_PLAY, ST_DEAD, ST_WIN } GameState;

/* physical body (physics.c): AI and keys write w*, physics does the rest */
enum { BODY_WALK, BODY_FLY, BODY_GHOST };
enum { LIMP_FALL = 1, LIMP_TUMBLE };   /* falls like a pole; plummets tumbling and stays flat */
#define GRAV 9.81f
#define BODY_FIELDS \
    float x, y, z;       /* feet, absolute y */ \
    float vx, vy, vz;    /* velocity (m/s) */ \
    float wx, wy, wz;    /* wanted velocity; wy only for flyers */ \
    float ax, az;        /* thrust of legs or wings (m/s²) */ \
    float tx, tz, tvx, tvz;  /* lean towards +x/+z (rad) and its rate */ \
    float mass, r, h;    /* kg, radius, height */ \
    float accel, brake;  /* m/s² that legs or wings can give */ \
    float land;          /* impact speed of the last landing; whoever reads it resets it */ \
    float sx, sz;        /* dead on four legs: the flank it falls on */ \
    int mode, ground, quad, limp;   /* BODY_*, standing on ground, four legs, limp (LIMP_*) */ \
    int held, slowed;    /* in this step: the corpse rests on an obstacle (1) or a corpse (2); the living one treads on a body */ \
    float perch;         /* dead flyer: height of the body it fell on */ \
    float arm, fore, shx, shy, face;   /* corpse with arms: shoulder-elbow (0 = none), elbow-hand, shoulder, orientation */ \
    float elb[2][3], ev[2][3];   /* left and right elbows: position and velocity */ \
    float hand[2][3], hv[2][3];  /* left and right hands */ \
    float pole[2][3];            /* which way the elbow bends: normal to the arm */ \
    float head[3], headR, horn[3];   /* corpse: center and radius of the head, tip of the left horn (y 0 = none), in model space */
typedef struct { BODY_FIELDS } Body;

typedef struct {
    union { Body b; struct { BODY_FIELDS }; };   /* m->x is m->b.x */
    int type;            /* 0 grunt, 1 knight, 2 dog, 3 wraith */
    float hp, maxhp;
    int alive;
    float atk;           /* attack cooldown */
    float pain;          /* white flash */
    float die;           /* death animation */
    float wanderA, wanderT;
    float seen;          /* has seen the player (chasing) */
    float walkT;         /* phase of the walk cycle */
    float moving;        /* 0..1: how much it is walking (animation) */
    float faceA;         /* orientation (radians, forward = sin/cos) */
    float rise;          /* 1 = buried, 0 = standing (emerges from the ground) */
    int rising;          /* is emerging */
    float phase;         /* wraith: visible/incorporeal cycle */
    float groanT;        /* next moan */
    float wind, windMax; /* attack wind-up (you see it coming) */
    float strike;        /* strike in progress: 0.25s pose */
    float roost;         /* perchers: >0 seconds left on the ground, <0 wait before perching */
    float crouch, leapT, pin;   /* dog: crouching (s left), airborne in the pounce (s), on top of you on the ground (s) */
} Mon;
#define CROUCH_TIME 0.4f
#define LEAP_TIME 0.9f      /* dog: longest time in the air */
#define PIN_TIME 8.0f       /* the dog pins you until you throw it off (at most, s): pin counts down */
Mon *heldDog(void);                              /* game.c: the dog you hold in your hands (on the ground, pin > 0), or NULL */
extern float heldPull[3];
int heroLying(void);                             /* player.c: on the ground or getting up: no weapon in hand */
extern float fallYaw;                            /* player.c: which way the body lies */
void fendTrack(void);                            /* player.c: before the world is drawn, brings the pinning dog (heldPull) to its place in the fight */
extern const Mon *pullMon;                       /* player.c: the dog heldPull applies to */
#define FIGHT_DOG {-0.05f, -0.01f, -0.29f}       /* the dog's origin in the hero's space, game axes (DOG in tools/gen_dog_fight.py) */
#define FIGHT_MOUTH {0, 0.850f, 0.985f}          /* between its teeth at rest, in its own space (MOUTH there) */
float fightFrame(const Mon *m);                  /* model.c: frame of the two fight loops */
float fightIn(const Mon *m);                     /* model.c: 0..1 from the fall into the fight */
void dogMouth(const Mon *m, float out[3]);
/* hands that sprout from the ground and hold you by the ankles */
#define MAXGRAB 4
typedef struct { float x, z, yaw, t, hp, rel; int on; } Grab;   /* rel: instant it lets go (0 = holding) */
extern Grab grabs[MAXGRAB];
void drawGraspArm(float x, float y, float z, float yaw, float lean, float out);   /* ghoul arm, hand up */
void sfxGrab(float x, float z);
void sfxPounce(float x, float z);
void sfxBite(float x, float z);
void sfxShake(float x, float z);   /* the dog you shake by the neck: growl, fur, claws */
void sfxHandHit(float x, float y, float z, int axe);
void sfxShove(int hit, float x, float z);
#define DIE_TIME 8.0f    /* gives way, falls, stays down, sinks */
#define STRIKE_TIME 0.25f

/* forest objects: trees, tombstones, boulders, lanterns... */
enum { PR_PINE, PR_DEAD, PR_GRAVE, PR_ROCK, PR_LANTERN, PR_STUMP, PR_LOG,
       PR_COLL,          /* collision only (invisible) */
       PR_PILLAR, PR_PEW, PR_ALTAR };          /* church */
#define TREEVARS 6      /* models per kind of tree (tools/gen_trees.py) */
typedef struct {
    int type, var;       /* var = model variant */
    float x, z, r;       /* r = collision radius (0 = passable) */
    float rot, s;        /* Y rotation (degrees), scale */
    float h;             /* height: if the jump clears it, you go over */
} Prop;
#define MAXPROP 2048

typedef struct {
    int type;            /* 0 health, 1 ammo, 2 pistol, 3 shotgun, 4 defender */
    float x, z;
    int taken;
    float respawn;
} Pickup;

typedef struct {
    float x, z;
    float open;          /* 0 closed, 1 open */
} Door;

typedef struct {
    float x, z, dx, dz;
    int alive, dmg;
} Proj;
typedef struct {              /* monster stats (assets/models/monsters/<name>.stats) */
    float health, speed, sight, reach, projspeed, windup, cooldown, damage, knockback, altitude;
    float mass, radius, height, accel;
    float flutter, drain;     /* jerky flight (0..1), share of the bite that heals it */
    int stagger, ranged, ghost, fly, perch;   /* perch: flyers land on the ground now and then */
} MonStats;
#define NMONTYPES 6           /* ghoul, brute, dog, wraith, crow, bat */
extern MonStats monStats[NMONTYPES];
int loadMonStats(void);       /* game.c: 0 = some file missing or wrong */
int monArm(int type, float *shx, float *shy, float *arm, float *fore);   /* model.c: 0 = no arms */
void monHead(int type, float head[3], float *r, float horn[3]);   /* model.c: head and horns */
const char *monName(int type);   /* model.c: name of the monster's files */

#define MAXMON 64          /* hordes: living ones plus the corpses not yet sunk */
#define MAXWAVES 8         /* hordes per map ("wave" lines) */
#define WAVELEN 24         /* monsters per horde */
#define MAXPICK 16
#define MAXDOOR 16
#define MAXPROJ 16

/* ------------------------------------------------------------------ */
/* GLOBAL STATE (defined in src/game.c)                                */

extern const char **levelMap;
extern int level;             /* current level 0..nlevels-1 */
extern int nlevels;           /* maps loaded from assets/maps/ */
#define MAXLEVELS 99
typedef struct { float x0, z0, x1, z1, spring, crown; int alongZ, n; } Vault;   /* n pointed arches side by side along z (or x), swept across the rectangle; meters */
#define MAXVAULT 24
#define MAXHOLE 6
typedef struct {              /* level atmosphere (from the .map file) */
    float fog[3], fogEnd;
    float zen[3];                 /* sky at the zenith */
    float tint[3];                /* ground tint */
    float lant[3];                /* lantern color */
    float moon[3];                /* moonlight */
    unsigned wxMask;              /* allowed weather: WX_* bits, 0 = all */
    int wxFirst;                  /* starting weather + 1, 0 = random among the allowed */
    float roof;                   /* > 0: indoors, height of the ceiling where there is no vault */
    Vault vault[MAXVAULT]; int nvault;
    float hole[MAXHOLE][3]; int nhole;       /* fallen vault: x, z, radius */
} LvP;

/* weather.c — changing weather: clear, fog, rain, storm, snow */
enum { WX_CLEAR, WX_FOG, WX_RAIN, WX_STORM, WX_SNOW, WX_N };
typedef struct {
    float rain, snow, fog, cover, storm;   /* intensity 0..1, they slide towards the phase */
    float windX, windZ, windS;             /* wind in m/s, gusts included */
    float wet, snowCover;                  /* wet / snowy ground 0..1 */
    float mistX, mistZ, cloudX, cloudZ;    /* distance travelled by haze and clouds with the wind */
    float sight;                           /* factor on monster sight, 0.45..1 */
    int kind;                              /* current phase, WX_* */
} Weather;
extern Weather wx;
extern int weatherForce;                   /* --weather: fixed phase, -1 = from the map */
int weatherKind(const char *name);         /* "rain" → WX_RAIN, -1 = unknown */
void weatherReset(void);                   /* at level start */
void weatherUpdate(float dt);
void weatherApply(LvP *out, const LvP *in);   /* fog, sky and moon of the level with the current weather */
extern Prop props[MAXPROP];   extern int nprop;
extern float portalX, portalZ;
extern int portalOpen;
extern float camY;            /* eye height (follows the ground) */
extern float viewTan;         /* tangent of half the vertical field of view: 75° normally, wider when you struggle on the ground */
/* stereo view (headset, or FOREST_STEREO on the desktop) */
/* frustum tangents from the view axis, lateral offset of the eye (m); in the headset also the
 * full head view matrix (NULL on the desktop) and the yaw of the body under the head */
typedef struct { float l, r, d, u, x; const float *view; float yaw; const float *hand, *handL; } Eye;   /* hand, handL: the right (aim) and left (grip) controller in the eye's space, or NULL */
extern int stereo;
#ifdef QUEST
#define EYE_H 1.8f          /* the headset's camera: the real head */
#else
#define EYE_H 1.68f         /* the eyes above the feet: where hero.blend's eyes are in the body's stance (player.c draws it, gen_hero_actions.py EYE) */
#endif
extern float bodyLift; extern int bodyDown;   /* knocked down: first person has no standing body to show */
int heroFall(int up, float t, float amount, float *drop, float *tilt);   /* hero.blend's knockdown / getup / hardland: the camera rides its head (player.c) */
extern const Eye *eye;        /* the eye being drawn, NULL on a flat screen */
extern float jumpY;           /* height above the support, 0 = on the ground */

/* weapons: state of the current action (animations in player.c) */
enum { WS_READY, WS_FIRE, WS_RELOAD, WS_DOWN, WS_UP, WS_SWING };
extern int wState, nextWeapon, shotSerial;
extern float weaponT;              /* time spent in the state */
#define NWEAPONS 4         /* axe, pistol, shotgun, defender */
extern int magAmmo[NWEAPONS];            /* rounds in the magazine / in the barrels */
#define MAG_PISTOL 6      /* Colt: 6-round cylinder */
#define MAG_SHOTGUN 2
#define MAG_DEFENDER 9    /* Winchester 1300: 8 in the tube + 1 in the chamber */
#define FIRE_DEFENDER 0.85f   /* the shot and the rack of the forend */
extern int loadPart;               /* defender: the piece of the reload being played: 0 raise, 1 shell, 2 rack, 3 back on aim */
extern const float LOAD_T[4];      /* their seconds (defender_reload in gen_hero_actions.py) */
#define RELOAD_PISTOL 1.9f
#define WEAPON_LOWER 0.32f     /* weapon change: the old one down, the new one up */
#define WEAPON_RAISE 0.40f
#define RELOAD_SHOTGUN 1.8f
#define SWING_TIME 0.55f
void requestWeapon(int w);
extern int owned[NWEAPONS];                     /* owned weapons */
void reloadWeapon(void);
void resetPlayerMotion(void);

/* "physical" camera */
extern float viewKick, viewRoll, shake, stamina, speedNow;
extern float fendK, shoveT, shoveAmp, biteT, struggleK;
extern int sprinting;
extern float musicTension;    /* 0..1: monsters hunting → drums */

extern Mon mons[MAXMON];      extern int nmon;
extern Pickup picks[MAXPICK]; extern int npick;
extern Door doors[MAXDOOR];   extern int ndoor;
extern Proj projs[MAXPROJ];   extern int nproj;

extern float playerX, playerZ, playerYaw, pitch;
extern float health, bullets, shells;
/* limp on the right leg: 0 = sound (health 80 or more) .. 1 = full (35 or less) */
static inline float limpK(float hp) { return fminf(1, fmaxf(0, (80 - hp) / 45)); }
extern float limpDip;         /* 0..1: how far the view is dropping onto the bad leg */
extern int curWeapon;         /* 0 axe, 1 pistol, 2 shotgun, 3 defender */
extern float atkCd;           /* current weapon cooldown */
extern float atkAnim;         /* strike animation 0..1 */
extern float flashT;          /* muzzle flash */
extern float bobT;            /* walk bobbing */
extern float hurtT;           /* red damage flash */
extern float levelTime;
extern GameState state;

extern char hudMsg[80];
extern float msgT;

/* ------------------------------------------------------------------ */
/* PROTOTYPES                                                          */

/* map.c — map, utilities, level reset */
float rndf(void);
/* rand() is 15 bits on Windows (RAND_MAX 32767) and 31 elsewhere: own 31-bit generator, same forest everywhere */
int dfRand(void);
void dfSrand(unsigned seed);
#define rand dfRand
#define srand dfSrand
int cellChar(int i, int j);
int doorAt(int i, int j);
int cellFree(float x, float z);
int cellFreeH(float x, float z, float footH);
int surfaceStone(float x, float z);   /* 1 stone/iron, 0 wood/earth */
int cellWall(int i, int j);            /* solid cell: forest, ruin, closed gate */
extern int indoor;                     /* the level has a roof: no trees, wind or rain, except under the holes */
int wallKind(int i, int j);            /* indoors: 'W' stained glass, 'M' main door, 0 bare wall */
#define NEARPROPS 108                  /* 9 cells of 12 */
int propsNear(float x, float z, Prop **out);   /* solid props in the 9 surrounding cells */
int losFree(float x0, float z0, float x1, float z1);
void setMsg(const char *m);
void resetLevel(void);
const char *levelName(int l);
int loadLevels(void);          /* 0 = no valid map */
const char *levelWave(int l, int k);    /* monsters of horde k as map letters, NULL = no more */
extern int showGuide;                   /* H: a will-o'-the-wisp leads to the nearest monster, then to the exit */
int monArrow(float *ang);               /* monster or open exit; 0 if neither; ang: where to walk, 0 ahead, > 0 to the right */
int soulsLeft(void);                    /* living monsters plus the hordes still to come */
void spawnHorde(const char *w);         /* they rise around the player */
Mon *addMon(char c, float x, float z);  /* monster of map letter c; NULL = no room */
extern int saveArmed;                   /* slot waiting for the overwrite to be confirmed, -1 = none */
extern int horde;                       /* hordes already released in this level */
const LvP *levelParams(void);
float groundH(float x, float z);
float waterDepth(float x, float z);   /* world.c: water above the bed, 0 = dry */
extern float rayHX, rayHY, rayHZ;    /* impact point of the last rayHit */

/* physics.c — movement of player and monsters */
extern Body playerBody;                        /* player body; px, pz are its copy */
void physicsStep(Body **b, int n, float dt);
void bodyPush(Body *b, float jx, float jz);    /* impulse in N·s */
float bodyFloor(const Body *b, int *onProp);
float corpseTop(float x, float z, float y);   /* top of the corpse that can be stepped over from height y, -1e9 = none */
void bodyWorld(const Body *b, const float l[3], float out[3]);   /* body point -> world */
void bodyLimbs(Body *b, float arm, float fore, float shx, float shy, float face);   /* dies: the arms stay hanging */

/* legs.c — jointed legs that rest on the terrain */
typedef struct { float hx, hy, hz, ky, kz, ay, az; int bend; } LegGeo;   /* hip, knee, ankle; +1 bends forward */
typedef struct { float roll, hip, knee, foot, footRoll; } LegPose;       /* rad */
typedef struct { float x, y, z, gy, face, tx, tz; } LegFrame;   /* model origin, support height, direction, lean */
typedef struct { float step, cycle, lift; float amp[4], off[4]; } LegGait;   /* half step (m), distance per cycle (m), lift */
#define LEGROLL 0.15f            /* distance covered rolling from heel to toe */
float legsWalk(const LegFrame *f, const LegGeo *g, const LegGait *q, int n, float phase,
               float vx, float vz, float amt, LegPose *out);
void dirLocal(const LegFrame *f, const float w[3], float o[3]);   /* direction: world -> model */
void legsLoose(const LegGeo *g, int n, float dy, float dz, LegPose *out);
void legsReach(const LegGeo *g, int n, float dy, float dz, LegPose *out);   /* pounce: front legs forward, hind legs back */
void legsBlend(LegPose *a, const LegPose *b, int n, float k);
void legHip(const LegGeo *g, const LegPose *p, int d);      /* in order: hip, knee, ankle */
void legKnee(const LegGeo *g, const LegPose *p, int d);
void legAnkle(const LegGeo *g, const LegPose *p, int d);
extern const LegGait monGait[3];         /* ghoul, brute, dog */
float monFold(const Mon *m);             /* corpse: how far the knees have given way (m) */

/* png.c — minimal PNG decoder */
uint8_t *pngLoad(const char *path, int *w, int *h);

/* tex.c — textures from file with lazy loading + cache */
GLuint texGet(const char *name);
void texPreloadAll(void);
void texWarm(void);                          /* after the level is built */

/* model.c — 3D monster models (OBJ from Blender) */
typedef struct { char name[32]; int ntri; float *data; float *rgb; GLuint list; } MPart;  /* rgb: color per triangle (weapons and hero), r<0 = none */
void drawWraith(Mon *m);
float wraithVis(Mon *m);
void monSpan(Mon *m, float *lo, float *hi);   /* vertical extent for aiming, above and below m->y: winged ones follow the pose */
typedef struct { int nparts; MPart parts[96]; } Model;
Model *modelGet(int type);
void modelWarm(void);                  /* loads and builds every monster and weapon now */
void drawMonModel(Mon *m);
Model *weaponModel(int w);                       /* 0 axe, 1 pistol, 2 shotgun, 3 defender, 4 hero */
void modelPart(Model *md, const char *name);     /* draws a part by name */
void modelSplit(Model *md, const char *name, const char *low, float y);   /* triangles below y move to the low part */

/* font.c — y = top of the letters, s = size (6 and up: title font) */
void text(float x, float y, int s, const char *str);
float textW(int s, const char *str);                              /* width in pixels */
void textGhost(float xc, float y, int s, const char *str);        /* centered, with floating echoes */
void textC(float xc, float y, int s, const char *str);

/* input.c — keyboard, mouse and game controller behind one interface */
enum { IA_NONE, IA_FIRE, IA_RELOAD, IA_GUIDE, IA_WEAPON0, IA_WEAPON1, IA_WEAPON2, IA_WEAPON3, IA_NEXT, IA_PREV, IA_PAUSE,
       IA_CONFIRM,                                  /* A on the pad: restart when dead or at the end */
       IA_UP, IA_DOWN, IA_LEFT, IA_RIGHT, IA_OK, IA_BACK,      /* menus */
       IA_FULLSCREEN, IA_RESOLUTION };
typedef struct { float fwd, strafe; int sprint, jump; } PlayerInput;   /* fwd, strafe: -1..1 (+ forward, + right) */
void inputInit(void);
int inputPadConnected(void);
int inputAction(const SDL_Event *ev, int inMenu);        /* one event → one IA_ (or IA_NONE) */
void inputMove(PlayerInput *in);                         /* held keys and sticks, once per frame */
void inputLook(float dt, float *dyaw, float *dpitch);    /* right stick */
int singleAcquire(void);                                   /* 0: the game is already running (single.c) */
void singleRelease(void);                                  /* before relaunching ourselves */
int mouseAbsolute(void);                                 /* VM: no relative mouse motion, read cursor steps (mouse.c) */
void mouseLook(SDL_Window *win, float dt, float k, float *dyaw, float *dpitch);   /* VM: turn by the cursor distance from the centre */
void mouseAdd(float dx, float dy);                       /* VM: cursor steps in... */
void mouseTake(float dt, float *dx, float *dy);               /* ...and out, smoothed over a few frames */
void inputRumble(float strength, int ms);                /* 0..1; no pad: nothing */
/* touch.c — phones and tablets: floating stick, drag to look, round buttons */
void touchInit(void);
void touchSafeArea(SDL_Window *win);                     /* keep the buttons out of the notch */
int touchActive(void);                                   /* touch is how the player plays now */
void touchOff(void);                                     /* a key, mouse or pad took over */
int touchEvent(const SDL_Event *ev, int inMenu);
void touchMove(PlayerInput *in);
void touchLook(float k, float *dyaw, float *dpitch);
void touchReset(void);
void touchDraw(void);
#ifdef SDL_PLATFORM_ANDROID
int androidAssets(void);                       /* android.c: unpack the APK's assets and go there; 0 = failed */
#endif
#ifdef SDL_PLATFORM_IOS
int iosAssets(void);                           /* ios.c: work in the app's writable folder, the bundle's assets linked into it */
#endif
#ifdef QUEST
/* xr.c: the headset build */
int xrStart(void);                             /* after the GL context; 0 = no headset */
int xrPoll(void);                              /* 0 = quit */
int xrRunning(void);
int xrFrameStart(Eye out[2]);                  /* head pose into playerYaw/pitch; 1 = draw */
void xrSceneBegin(int *w, int *h);             /* bind the framebuffer the scene is drawn in */
int xrEyeBegin(int e);                         /* bind the headset image of one eye */
void xrEyeEnd(int e);
void xrPassthrough(int on);                     /* show the room behind this frame: the scene is not drawn, only the panel */
int xrPassthroughOn(void);                      /* the headset can, and the setting allows it */
int xrUiBegin(int sw, int sh, int *w, int *h);   /* the interface's own image: bind it, draw the 2D screen into it */
void xrUiEnd(void);
void xrUiDone(int drawn);                       /* this frame has an interface to show */
void xrUiPlace(int menu, float width, float height, float yOff, float gaze, float dt);
int xrUiHit(float *u, float *v);
int xrMultiview(void);                          /* both eyes are one array image drawn in one pass */
int xrMvBegin(void);                            /* acquire the image and bind it as the framebuffer */
void xrMvLayer(int e);                          /* bind one eye's layer of that image, for what is drawn over the scene */
void xrMvEnd(void);
void xrEyeSize(int *w, int *h);                 /* the size of an eye's image */
void xrFrameFinish(int drawn);
void xrInput(int inMenu);                      /* controllers: presses arrive as SDL_EVENT_USER */
void xrMove(PlayerInput *in);
void xrRumble(float strength, int ms);
int xrTwoHand(void);                           /* both hands on the weapon: steadier aim, harder hits */
int xrLeftSqueeze(void);                        /* the left grip is closed */
int xrAim(float *yaw, float *down);             /* where the right controller points; 0 = not tracked */
#endif
float inputStick(int axis);                              /* SDL axis → -1..1 with the dead zone */

/* audio.c — sound effects, music and ambience from the files of assets/audio */
void audioLoad(void);              /* loads assets/audio, before the device is opened */
void audioCB(void *u, Uint8 *stream, int len);
extern SDL_AudioStream *audioStream;
void sfxShot(void);
void sfxShotgun(void);
void sfxDryFire(void);
void sfxReload(int weapon); /* defender: one shell */
void sfxPump(void);
void sfxReloadStop(void);   /* silences the reload in progress */
void sfxSwitch(void);
void sfxAxe(void);
void sfxAxeHit(float x, float z);
void sfxHit(float x, float y, float z);            /* y: true height of the impact */
void sfxImpact(int stone, float x, float y, float z);
void sfxPain(void);
void sfxJump(void);
void sfxLand(float hard);
void sfxStep(void);
void sfxWade(float x, float z);
extern float streamVol, streamPan;   /* murmur: 0..1 and -1..1, from updateFx to the audio thread */
extern float windVol, rainVol, roomVol;   /* wind, rain, enclosed by stones: 0..1, from updateFx to the audio thread */
void sfxPickup(int type);
void sfxClick(void);
void sfxDoor(float x, float z);
void sfxThunder(float vol);
void sfxGroan(int type, float x, float z);
void sfxShriek(float x, float z);
void sfxMonStep(int type, float x, float z);
void sfxSwingMon(float x, float z);
void sfxThrow(float x, float z);
void sfxSkullHit(float x, float z);
void sfxDie(int type, float x, float z);
void sfxRise(float x, float z);
void sfxPortal(void);

/* game.c — combat and update */
Mon *nearestMon(float x, float z, float maxd);
void damageMon(Mon *m, int dmg);
extern int vrNoCopy;                                     /* nothing may copy out of the framebuffer (foveation, multiview): no water refraction or hurt blur */
extern int vrDirect;                                     /* headset: the scene is drawn straight into the swapchain image (foveation): no copies out of the framebuffer */
extern int vrReticle;                                   /* headset: the crosshair is drawn in the world, not on the HUD */
Mon *rayHit(float ox, float oz, float dx, float dz, float slope, float range, int *wall);   /* slope = tan(pitch) */
void fireWeapon(void);
void hurtPlayer(int dmg);
void updateDoors(float dt);
void updateMons(float dt);
void updateProjs(float dt);
void updatePickups(float dt);
void updatePlayer(float dt, const PlayerInput *in);
void updateMotion(float dt);           /* after updatePlayer and updateMons: moves them */

/* world.c — terrain, sky, objects, lights, particles, lightning */
void worldBuild(void);
/* church.c — the inside of a level with a roof */
void churchBuild(void);                /* walls, vaults and ribs: into the mesh being recorded */
void churchGlassBuild(void);           /* the lit panes, in a mesh of their own */
void churchGlass(float flash);
void churchBeams(float k);             /* moonlight through the windows and the holes (additive) */
int underHole(float x, float z, float grow);   /* open sky above */
void worldInitShaders(void);  /* compile the world, sky and water programs now, not at the first frame */
void drawSky(void);
void drawWorld(void);
void drawReflection(int w, int h);   /* before drawSky, with the camera already set */
void drawWater(void);         /* after monsters and body: it is transparent */
void drawFx(void);
typedef struct { char name[32], tex[32]; float kd[3], ke[3]; } ObjMat;
/* triangles already resolved: 11 floats per vertex (pos, normal, uv, color); per triangle
 * material and o/g group (-1 = none), gname[i] = name of group i */
typedef struct { float *v; int *mat, *grp; int ntri; ObjMat m[32]; int nm; char (*gname)[32]; int ng; } ObjMesh;
int objParse(const char *path, ObjMesh *o);   /* objmesh.c: 0 = file missing or empty; then objFree */
void objFree(ObjMesh *o);
GLuint objList(const char *name);   /* objmesh.c: assets/models/<name>.obj ("props/pine0") into a display list */
float *objTris9(const char *name, int *nverts);   /* objmesh.c: triangles only (pos, normal, color), also from a thread */

/* player.c — player body and 3D first-person weapon */
void drawPlayerBody(int mirror);   /* mirror = in the reflection: head, arms and weapon too */
void headSway(void);              /* the head follows the torso: roll and shift of the view */
void updateFx(float dt);
void fxBurst(int kind, float x, float y, float z, int n);
void footprint(float x, float z, float fx, float fz, int side, float size, int paw);   /* footprint in the snow: direction, foot (0/1), scale, paw */
enum { FX_ICHOR, FX_SOUL, FX_DIRT, FX_SPARK, FX_SPLASH, FX_BREATH };

/* render.c */
void drawMons(void);
void drawGhosts(void);
void drawPickups(void);
void drawViewModel(void);
void startHandBuild(void);    /* player.c: computes the hands in the background */
void drawWeaponPickup(int w, float x, float y, float z, float t);
void drawHUD(void);
void postBloom(int w, int h, float strength);
void postHurt(int w, int h);      /* blurred, narrowed sight when health is low; before the HUD */
void texFit(GLuint *t, int *tw, int *th, int w, int h);   /* post.c: RGB texture of the given size */
extern float moonSX, moonSY, moonVis;          /* world.c: moon on screen, for the rays */
int worldShaderBegin(int mode);                 /* world.c: world shader for other objects */
void worldShaderTexcoords(void);
void worldShaderUnlit(int mode);               /* 0 lit, 1 unlit, 2 additive */
void worldShaderEnd(void);
void worldShaderDetail(GLuint tex, float rep);   /* world.c: rust/grain on the weapons */
void worldShaderEnv(float k);                     /* world.c: reflections on polished parts */
   /* post.c: glow around lights */
void drawOverlay(int s, const char *l1, const char *l2, const char *l3);
void drawMenu(void);
void drawBrightness(void);                       /* before the HUD: scales the scene by cfg.brightness */
void drawFps(int fps);
/* row i of a menu: center at MENU_Y(i), virtual coordinates */
#define MENU_Y(i) (screenH / 2 - 110 + (i) * 38)

/* settings.c — video, audio and control choices (kept in settings.cfg) and the menu tree */
#define NWIN 9
#define NFS 10
#define NFPS 6
extern const int FPS_LIMITS[NFPS];                 /* 0 = no limit */
extern const int WINRES[NWIN][2], FSH[NFS];
typedef struct {
    int winRes, fsRes, fullscreen;                 /* indices into WINRES / FSH */
    int bloom, shaders, reflections, fog, blending; /* 0 / 1 */
    int backend;                                   /* renderer: 0 = platform default, 1 = opengl, 2 = gpu (needs a restart) */
    int msaa;                                      /* antialiasing: off, 2x, 4x, 8x (needs a restart) */
    int brightness;                                /* 5..20, tens of percent (10 = as designed) */
    int fov;                                       /* 12..20, vertical field of view / 5 degrees */
    int vsync, fpsLimit, showFps;                  /* 0/1, index into FPS_LIMITS, 0/1 */
    int master, effects, ambience;                 /* volumes 0..10 */
    int difficulty;                                /* 0 easy, 1 normal, 2 hard */
    int god;                                       /* 0 / 1: no harm, no reloading */
    int vrSmooth, vrComfort, vrMoveHand, vrFoveation, vrLeftHand, vrMultiview, vrPassthrough;                      /* headset: smooth turning 0 / 1, vignette strength 0..3 */
    int sensitivity, invertY;                      /* mouse: 1..20 (10 = normal), 0 / 1 */
} Settings;
extern Settings cfg;
/* menu rows: first the values (SET_*), then actions (ACT_*) and submenus (GO_*) */
#define NSLOTS 5            /* save slots */
enum { SET_DISPLAY, SET_RES, SET_MSAA, SET_BLOOM, SET_SHADERS, SET_REFLECT, SET_FOG, SET_BLEND,
       SET_BRIGHT, SET_FOV, SET_VSYNC, SET_LIMIT, SET_SHOWFPS, SET_MASTER, SET_EFFECTS, SET_AMBIENCE,
       SET_SENS, SET_INVERT, SET_VRTURN, SET_VRCOMFORT, SET_VRMOVE, SET_VRFOV, SET_VRLEFT, SET_VRMV, SET_VRPT, SET_WEATHER, SET_DIFFICULTY, SET_GOD, SET_BACKEND, SET_N,
       ACT_PLAY = SET_N, ACT_RESUME, ACT_RESTART, ACT_TITLE, ACT_QUIT, ACT_BACK, ACT_EXIT,
       ACT_SLOT, ACT_SLOT_LAST = ACT_SLOT + NSLOTS - 1,
       GO_SETTINGS, GO_VIDEO, GO_EFFECTS, GO_AUDIO, GO_CONTROLS, GO_GAME, GO_SAVE, GO_LOAD, ITEM_N };
enum { PG_TITLE, PG_PAUSE, PG_SETTINGS, PG_VIDEO, PG_EFFECTS, PG_AUDIO, PG_CONTROLS, PG_GAME, PG_SAVE, PG_LOAD, PG_CONFIRM, PG_N };
void menuReset(int page);             /* opens a root page: PG_TITLE or PG_PAUSE */
int menuPage(void);
int menuCount(void);
int menuItem(int row);                /* SET_*, ACT_* or GO_* */
int menuSel(void);
void menuSelect(int row);
void menuMove(int dir);
int menuBack(void);                   /* 0 = already at the root */
void menuQuit(void);                  /* opens the "quit the game?" page over the current one */
int menuActivate(void);               /* opens submenus; returns the ACT_* to perform, else -1 */
/* screen size in window points (w, h) and in pixels (pw, ph): bigger resolutions are not offered */
void settingsScreen(int w, int h, int pw, int ph);
void settingsLoad(const char *path);
void settingsSave(const char *path);
void settingsChange(int row, int dir);
const char *settingsLabel(int row);
void settingsValue(int row, char *out, size_t n);

/* save.c */
extern char settingsPath[];                           /* where settings.cfg is (userdata.c) */
void userDataInit(void);                                   /* settings and saves into the user data folder */
extern const char *saveDir;                  /* prefix of the save files */
int saveUsed(int slot);                      /* 0..NSLOTS-1 */
int saveGame(int slot, double playTime);     /* 0 = failed, the old save is kept */
int loadGame(int slot, double *playTime);    /* 0 = empty or damaged, the game is untouched */
const char *saveLabel(int slot);

#endif /* FOREST_H */