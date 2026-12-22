/* XR — the headset (Meta Quest) through OpenXR with OpenGL ES: session, one swapchain per eye,
 * head pose, the Touch controllers. The game renders each eye into its own framebuffer (main.c);
 * here that picture is handed to the compositor.
 * shortcut: no foveation or multiview: the scene goes through an intermediate framebuffer that the reflection
 * and bloom passes read, so those need it restructured and a headset to measure on. */
#ifdef QUEST
#include "forest.h"
#include "xrmath.h"
#include <jni.h>
#include <EGL/egl.h>
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#define FRAMEBUFFER_SRGB 0x8DB9               /* GL_FRAMEBUFFER_SRGB_EXT (EXT_sRGB_write_control) */
#define SNAP 30.0f                            /* degrees per flick of the right stick */

static XrInstance inst;
static XrSystemId sys;
static XrSession session;
static XrSpace space, viewSpace, aimSpace, aimLSpace, gripLSpace;
/* the interface (HUD, menus) is a layer of its own, a quad the compositor places: in the view while playing, fixed in the
 * room in the menus. It is not part of the eye images, so it does not lag behind head turns with them. */
static XrSwapchain uiChain;
static XrSwapchainImageOpenGLESKHR uiImg[8];
static uint32_t uiN, uiIdx;
static int uiW, uiH, uiMenu;
static float uiSizeW, uiSizeH, uiYOff;
static float menuYaw, menuPos[3];
static GLuint uiFbo;
static float headPos[3], hitU, hitV;
static int hitOk, uiDrawn;
static void uiRay(const XrPosef *aim);
static void uiLayerPose(XrPosef *p);
static XrActionSet set;
static XrPath hands[2];
static XrAction aPinchL, aGripL, aSqueezeL, aAim, aAimL, aMove, aTurn, aTrigger, aA, aB, aX, aY, aMenu, aSprint, aBuzz;
static struct {
    XrSwapchain chain;
    int w, h;
    uint32_t n;
    XrSwapchainImageOpenGLESKHR img[8];
} eyes[2];
static GLuint sceneFbo, sceneDepth, sceneTex, outFbo;
static int srgb, running, quitting;
static int hasPT, ptOk, ptWanted;          /* XR_FB_passthrough */
static XrPassthroughFB pt;
static XrPassthroughLayerFB ptl;
static int hasHands;                     /* XR_EXT_hand_interaction: aim, fire and walk with bare hands when no controller is held */
static int hasPlus, fovOn;               /* fovOn: XR_FB_foveation asked for and available */
static XrFoveationProfileFB fovProfile;
static PFN_xrCreateFoveationProfileFB createFov;
static PFN_xrUpdateSwapchainFB updateChain;
static void (*fbMsTex)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
static int msSamples, mvOn, mvSamples;
static GLuint mvFbo, mvLayerFbo;
static GLuint mvDepth;
static uint32_t mvIndex;
/* hasPlus: XR_META_touch_controller_plus, the Quest 3 controllers' own profile */
static PFN_xrRequestDisplayRefreshRateFB setRate;
static PFN_xrEnumerateDisplayRefreshRatesFB listRates;
static PFN_xrPerfSettingsSetPerformanceLevelEXT setPerf;
static XrFrameState frame;
static XrView views[2];
static float matrices[2][16], bodyYaw, headYaw, aimYaw, aimPitch;
static int aimOk, leftOk, twoHand;
static XrActionStateBoolean flag(XrAction a);
static float leftYaw;
static int located;

#define CHECK(call) do { XrResult r_ = (call); if (XR_FAILED(r_)) { SDL_Log("xr: %s = %d", #call, (int)r_); return 0; } } while (0)

static XrAction action(const char *name, XrActionType type) {
    XrActionCreateInfo ci = {XR_TYPE_ACTION_CREATE_INFO};
    SDL_strlcpy(ci.actionName, name, sizeof(ci.actionName));
    SDL_strlcpy(ci.localizedActionName, name, sizeof(ci.localizedActionName));
    ci.actionType = type;
    if (type == XR_ACTION_TYPE_VIBRATION_OUTPUT) { ci.countSubactionPaths = 2; ci.subactionPaths = hands; }
    XrAction a = XR_NULL_HANDLE;
    if (XR_FAILED(xrCreateAction(set, &ci, &a))) SDL_Log("xr: action %s", name);
    return a;
}
static XrPath path(const char *s) { XrPath p = XR_NULL_PATH; xrStringToPath(inst, s, &p); return p; }

static int makeActions(void) {
    XrActionSetCreateInfo sci = {XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy(sci.actionSetName, "game"); strcpy(sci.localizedActionSetName, "Game");
    CHECK(xrCreateActionSet(inst, &sci, &set));
    hands[0] = path("/user/hand/left"); hands[1] = path("/user/hand/right");
    aMove = action("move", XR_ACTION_TYPE_VECTOR2F_INPUT);
    aTurn = action("turn", XR_ACTION_TYPE_VECTOR2F_INPUT);
    aTrigger = action("fire", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aA = action("jump", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aB = action("reload", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aX = action("weapon", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aY = action("guide", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aMenu = action("menu", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aSprint = action("sprint", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aBuzz = action("rumble", XR_ACTION_TYPE_VIBRATION_OUTPUT);
    aAim = action("aim", XR_ACTION_TYPE_POSE_INPUT);
    aAimL = action("aim_left", XR_ACTION_TYPE_POSE_INPUT);
    aGripL = action("grip_left", XR_ACTION_TYPE_POSE_INPUT);
    aSqueezeL = action("squeeze_left", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aPinchL = action("walk_hand", XR_ACTION_TYPE_BOOLEAN_INPUT);
    XrActionSuggestedBinding b[] = {
        {aMove, path("/user/hand/left/input/thumbstick")},
        {aTurn, path("/user/hand/right/input/thumbstick")},
        {aTrigger, path("/user/hand/right/input/trigger/value")},
        {aA, path("/user/hand/right/input/a/click")},
        {aB, path("/user/hand/right/input/b/click")},
        {aX, path("/user/hand/left/input/x/click")},
        {aY, path("/user/hand/left/input/y/click")},
        {aMenu, path("/user/hand/left/input/menu/click")},
        {aSprint, path("/user/hand/left/input/thumbstick/click")},
        {aAim, path("/user/hand/right/input/aim/pose")},
        {aAimL, path("/user/hand/left/input/aim/pose")},
        {aGripL, path("/user/hand/left/input/grip/pose")},
        {aSqueezeL, path("/user/hand/left/input/squeeze/value")},
        {aBuzz, path("/user/hand/left/output/haptic")},
        {aBuzz, path("/user/hand/right/output/haptic")},
    };
    XrInteractionProfileSuggestedBinding sb = {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    sb.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
    sb.suggestedBindings = b; sb.countSuggestedBindings = SDL_arraysize(b);
    CHECK(xrSuggestInteractionProfileBindings(inst, &sb));
    if (hasPlus) {                               /* same buttons on the Quest 3 controllers; not fatal if the runtime refuses */
        sb.interactionProfile = path("/interaction_profiles/meta/touch_controller_plus");
        if (XR_FAILED(xrSuggestInteractionProfileBindings(inst, &sb))) SDL_Log("xr: touch_controller_plus bindings refused");
    }
    if (hasHands) {                              /* bare hands: the right index pinch fires, the left pinch walks, a left grasp closes the hand */
        XrActionSuggestedBinding hb[] = {
            {aAim, path("/user/hand/right/input/aim/pose")},
            {aAimL, path("/user/hand/left/input/aim/pose")},
            {aGripL, path("/user/hand/left/input/grip/pose")},
            {aTrigger, path("/user/hand/right/input/aim_activate_ext/value")},
            {aPinchL, path("/user/hand/left/input/pinch_ext/value")},
            {aSqueezeL, path("/user/hand/left/input/grasp_ext/value")},
        };
        XrInteractionProfileSuggestedBinding hs = {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        hs.interactionProfile = path("/interaction_profiles/ext/hand_interaction_ext");
        hs.suggestedBindings = hb; hs.countSuggestedBindings = SDL_arraysize(hb);
        if (XR_FAILED(xrSuggestInteractionProfileBindings(inst, &hs))) SDL_Log("xr: hand interaction bindings refused");
    }
    XrSessionActionSetsAttachInfo at = {XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    at.countActionSets = 1; at.actionSets = &set;
    CHECK(xrAttachSessionActionSets(session, &at));
    XrActionSpaceCreateInfo asi = {XR_TYPE_ACTION_SPACE_CREATE_INFO};
    asi.action = aAim; asi.poseInActionSpace.orientation.w = 1;
    CHECK(xrCreateActionSpace(session, &asi, &aimSpace));
    asi.action = aAimL;
    CHECK(xrCreateActionSpace(session, &asi, &aimLSpace));
    asi.action = aGripL;
    CHECK(xrCreateActionSpace(session, &asi, &gripLSpace));
    return 1;
}

/* the array image as a framebuffer for two views: a throwaway test that the driver takes it, with the depth array */
typedef void (*PFN_mv)(GLenum, GLenum, GLuint, GLint, GLint, GLsizei);
typedef void (*PFN_mvms)(GLenum, GLenum, GLuint, GLint, GLsizei, GLint, GLsizei);
static PFN_mv fbMv;
static PFN_mvms fbMvMs;
static int mvCheck(void) {
    fbMv = (PFN_mv)SDL_GL_GetProcAddress("glFramebufferTextureMultiviewOVR");
    fbMvMs = (PFN_mvms)SDL_GL_GetProcAddress("glFramebufferTextureMultisampleMultiviewOVR");
    if (!fbMv) return 0;
    glGenTextures(1, &mvDepth);
    glBindTexture(GL_TEXTURE_2D_ARRAY, mvDepth);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_DEPTH_COMPONENT24, eyes[0].w, eyes[0].h, 2);
    int samples = cfg.msaa ? 1 << cfg.msaa : 0;
    GLint maxS = 0;
    if (fbMvMs && SDL_GL_ExtensionSupported("GL_OVR_multiview_multisampled_render_to_texture")) glGetIntegerv(0x8D57 /* GL_MAX_SAMPLES_EXT */, &maxS);
    if (samples > maxS) samples = maxS;
    mvSamples = samples > 1 ? samples : 0;
    GLuint f = 0;
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    if (mvSamples) {
        fbMvMs(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, eyes[0].img[0].image, 0, mvSamples, 0, 2);
        fbMvMs(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, mvDepth, 0, mvSamples, 0, 2);
    } else {
        fbMv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, eyes[0].img[0].image, 0, 0, 2);
        fbMv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, mvDepth, 0, 0, 2);
    }
    int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &f);
    if (!ok) { glDeleteTextures(1, &mvDepth); mvDepth = 0; }
    SDL_Log("xr: multiview %s, %dx%d, %dx MSAA", ok ? "on" : "refused", eyes[0].w, eyes[0].h, mvSamples > 1 ? mvSamples : 1);
    return ok;
}

static int makeSwapchains(void) {
    XrViewConfigurationView vc[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    uint32_t n = 0;
    CHECK(xrEnumerateViewConfigurationViews(inst, sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, vc));
    uint32_t nf = 0;
    CHECK(xrEnumerateSwapchainFormats(session, 0, &nf, NULL));       /* the Quest lists more than 64 */
    int64_t *formats = malloc(sizeof(int64_t) * (nf ? nf : 1));
    if (!formats) return 0;
    if (XR_FAILED(xrEnumerateSwapchainFormats(session, nf, &nf, formats))) { free(formats); SDL_Log("xr: swapchain formats"); return 0; }
    /* the game writes gamma-encoded colors: an sRGB image with the encoding switched off keeps them as they are */
    int64_t fmt = GL_RGBA8;
    if (SDL_GL_ExtensionSupported("GL_EXT_sRGB_write_control"))
        for (uint32_t i = 0; i < nf; i++) if (formats[i] == GL_SRGB8_ALPHA8) { fmt = GL_SRGB8_ALPHA8; srgb = 1; }
    free(formats);
    mvOn = 0;
    if (cfg.vrMultiview && gfxMultiviewOk() && SDL_GL_ExtensionSupported("GL_OVR_multiview2") &&
        vc[0].recommendedImageRectWidth == vc[1].recommendedImageRectWidth && vc[0].recommendedImageRectHeight == vc[1].recommendedImageRectHeight) {
        eyes[0].w = eyes[1].w = (int)vc[0].recommendedImageRectWidth; eyes[0].h = eyes[1].h = (int)vc[0].recommendedImageRectHeight;
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        XrSwapchainCreateInfoFoveationFB fi = {XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB};
        fi.flags = XR_SWAPCHAIN_CREATE_FOVEATION_SCALED_BIN_BIT_FB;
        if (fovOn) ci.next = &fi;
        ci.format = fmt; ci.sampleCount = 1; ci.faceCount = 1; ci.arraySize = 2; ci.mipCount = 1;
        ci.width = (uint32_t)eyes[0].w; ci.height = (uint32_t)eyes[0].h;
        uint32_t cnt = 0;
        if (XR_SUCCEEDED(xrCreateSwapchain(session, &ci, &eyes[0].chain)) &&
            XR_SUCCEEDED(xrEnumerateSwapchainImages(eyes[0].chain, 0, &cnt, NULL)) && cnt <= 8) {
            eyes[0].n = cnt;
            for (uint32_t i = 0; i < cnt; i++) eyes[0].img[i] = (XrSwapchainImageOpenGLESKHR){XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR};
            if (XR_SUCCEEDED(xrEnumerateSwapchainImages(eyes[0].chain, cnt, &cnt, (XrSwapchainImageBaseHeader *)eyes[0].img))) mvOn = mvCheck();
            if (!mvOn) { xrDestroySwapchain(eyes[0].chain); eyes[0].chain = XR_NULL_HANDLE; SDL_Log("xr: multiview refused, two images instead"); }
        }
        if (mvOn) { eyes[1] = eyes[0]; eyes[1].chain = XR_NULL_HANDLE; vrNoCopy = 1; }
    }
    for (int e = 0; e < 2 && !mvOn; e++) {
        eyes[e].w = (int)vc[e].recommendedImageRectWidth; eyes[e].h = (int)vc[e].recommendedImageRectHeight;
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        XrSwapchainCreateInfoFoveationFB fi = {XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB};
        fi.flags = XR_SWAPCHAIN_CREATE_FOVEATION_SCALED_BIN_BIT_FB;
        if (fovOn) ci.next = &fi;
        ci.format = fmt; ci.sampleCount = 1; ci.faceCount = 1; ci.arraySize = 1; ci.mipCount = 1;
        ci.width = (uint32_t)eyes[e].w; ci.height = (uint32_t)eyes[e].h;
        CHECK(xrCreateSwapchain(session, &ci, &eyes[e].chain));
        CHECK(xrEnumerateSwapchainImages(eyes[e].chain, 0, &eyes[e].n, NULL));
        if (eyes[e].n > 8) return 0;
        for (uint32_t i = 0; i < eyes[e].n; i++) eyes[e].img[i] = (XrSwapchainImageOpenGLESKHR){XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR};
        CHECK(xrEnumerateSwapchainImages(eyes[e].chain, eyes[e].n, &eyes[e].n, (XrSwapchainImageBaseHeader *)eyes[e].img));
    }
    if (fovOn && mvOn) {
        XrFoveationLevelProfileCreateInfoFB lp = {XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB};
        lp.level = (XrFoveationLevelFB)(cfg.vrFoveation > 3 ? 3 : cfg.vrFoveation);
        lp.dynamic = XR_FOVEATION_DYNAMIC_DISABLED_FB;
        XrFoveationProfileCreateInfoFB pci = {XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB, &lp};
        XrSwapchainStateFoveationFB st = {XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB};
        if (XR_FAILED(createFov(session, &pci, &fovProfile))) SDL_Log("xr: foveation profile refused");
        else { st.profile = fovProfile; if (XR_FAILED(updateChain(eyes[0].chain, (const XrSwapchainStateBaseHeaderFB *)&st))) SDL_Log("xr: foveation not applied"); }
    } else if (fovOn) {
        XrFoveationLevelProfileCreateInfoFB lp = {XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB};
        lp.level = (XrFoveationLevelFB)(cfg.vrFoveation > 3 ? 3 : cfg.vrFoveation);   /* 1 low .. 3 high */
        lp.dynamic = XR_FOVEATION_DYNAMIC_DISABLED_FB;
        XrFoveationProfileCreateInfoFB pci = {XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB, &lp};
        XrSwapchainStateFoveationFB st = {XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB};
        if (XR_FAILED(createFov(session, &pci, &fovProfile))) SDL_Log("xr: foveation profile refused");
        else {
            st.profile = fovProfile;
            for (int e = 0; e < 2; e++)
                if (XR_FAILED(updateChain(eyes[e].chain, (const XrSwapchainStateBaseHeaderFB *)&st))) SDL_Log("xr: foveation not applied to eye %d", e);
        }
    }
    /* the scene is drawn here (RGBA8: the reflection and bloom passes copy from it), then put on the swapchain */
    int w = eyes[0].w, h = eyes[0].h;
    glGenFramebuffers(1, &sceneFbo); glGenFramebuffers(1, &outFbo);
    glGenTextures(1, &sceneTex);
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenRenderbuffers(1, &sceneDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, sceneDepth);
    /* MSAA the way tiled mobile GPUs do it: GL_EXT_multisampled_render_to_texture keeps the samples on the chip and
     * resolves into the texture, so the copies the reflection and bloom passes make from it still work */
    typedef void (*PFN_rbms)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
    typedef void (*PFN_fbms)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
    PFN_rbms rbMs = (PFN_rbms)SDL_GL_GetProcAddress("glRenderbufferStorageMultisampleEXT");
    PFN_fbms fbMs = (PFN_fbms)SDL_GL_GetProcAddress("glFramebufferTexture2DMultisampleEXT");
    GLint maxS = 0;
    int samples = cfg.msaa ? 1 << cfg.msaa : 0;
    if (SDL_GL_ExtensionSupported("GL_EXT_multisampled_render_to_texture") && rbMs && fbMs) glGetIntegerv(0x8D57 /* GL_MAX_SAMPLES_EXT */, &maxS);
    if (samples > maxS) samples = maxS;
    if (samples > 1) rbMs(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
    else glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo);
    fbMsTex = fbMs; msSamples = samples > 1 ? samples : 0;
    if (samples > 1) fbMs(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex, 0, samples);
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex, 0);
    SDL_Log("xr: scene %dx%d, %dx MSAA", w, h, samples > 1 ? samples : 1);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneDepth);
    int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return ok;
}

int xrStart(void) {
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    jobject local = SDL_GetAndroidActivity();
    JavaVM *vm = NULL;
    if (!env || !local || (*env)->GetJavaVM(env, &vm)) return 0;
    jobject activity = (*env)->NewGlobalRef(env, local);
    (*env)->DeleteLocalRef(env, local);

    PFN_xrInitializeLoaderKHR initLoader = NULL;
    CHECK(xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", (PFN_xrVoidFunction *)&initLoader));
    XrLoaderInitInfoAndroidKHR li = {XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
    li.applicationVM = vm; li.applicationContext = activity;
    CHECK(initLoader((const XrLoaderInitInfoBaseHeaderKHR *)&li));

    /* optional Quest extensions: asked for only when the runtime has them */
    uint32_t nx = 0;
    xrEnumerateInstanceExtensionProperties(NULL, 0, &nx, NULL);
    XrExtensionProperties xp[128];
    if (nx > 128) nx = 128;
    for (uint32_t i = 0; i < nx; i++) xp[i] = (XrExtensionProperties){XR_TYPE_EXTENSION_PROPERTIES};
    xrEnumerateInstanceExtensionProperties(NULL, nx, &nx, xp);
    int hasRate = 0, hasPerf = 0, nFov = 0;
    for (uint32_t i = 0; i < nx; i++) {
        hasRate |= !strcmp(xp[i].extensionName, XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
        hasPerf |= !strcmp(xp[i].extensionName, XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
        hasPlus |= !strcmp(xp[i].extensionName, XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME);
        hasHands |= !strcmp(xp[i].extensionName, XR_EXT_HAND_INTERACTION_EXTENSION_NAME);
        hasPT |= !strcmp(xp[i].extensionName, XR_FB_PASSTHROUGH_EXTENSION_NAME);
        nFov += !strcmp(xp[i].extensionName, XR_FB_FOVEATION_EXTENSION_NAME) + !strcmp(xp[i].extensionName, XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME) +
                !strcmp(xp[i].extensionName, XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME) +
                !strcmp(xp[i].extensionName, XR_FB_SWAPCHAIN_UPDATE_STATE_OPENGL_ES_EXTENSION_NAME);
    }
    const char *ext[11] = {XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME, XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME};
    uint32_t next = 2;
    if (hasRate) ext[next++] = XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME;
    if (hasPerf) ext[next++] = XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME;
    if (hasPlus) ext[next++] = XR_META_TOUCH_CONTROLLER_PLUS_EXTENSION_NAME;
    if (hasHands) ext[next++] = XR_EXT_HAND_INTERACTION_EXTENSION_NAME;
    if (hasPT && cfg.vrPassthrough) ext[next++] = XR_FB_PASSTHROUGH_EXTENSION_NAME; else hasPT = 0;
    /* foveation draws straight into the swapchain image, where the water's refraction, the bloom, the reflections and
     * the hurt blur cannot copy from the framebuffer: so only with those off (see vrDirect) */
    if (cfg.vrFoveation && nFov != 4) SDL_Log("xr: the headset has no foveation");
    else if (cfg.vrFoveation) {
        fovOn = 1;
        ext[next++] = XR_FB_FOVEATION_EXTENSION_NAME;
        ext[next++] = XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME;
        ext[next++] = XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME;
        ext[next++] = XR_FB_SWAPCHAIN_UPDATE_STATE_OPENGL_ES_EXTENSION_NAME;
    }
    vrDirect = vrNoCopy = 1;                     /* each eye is drawn straight into its swapchain image: no copy of the frame (foveation or not) */
    XrInstanceCreateInfoAndroidKHR ai = {XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    ai.applicationVM = vm; ai.applicationActivity = activity;
    XrInstanceCreateInfo ci = {XR_TYPE_INSTANCE_CREATE_INFO};
    ci.next = &ai;
    strcpy(ci.applicationInfo.applicationName, "Dark Forest");
    ci.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    ci.enabledExtensionCount = next; ci.enabledExtensionNames = ext;
    CHECK(xrCreateInstance(&ci, &inst));

    if (hasRate) {
        xrGetInstanceProcAddr(inst, "xrRequestDisplayRefreshRateFB", (PFN_xrVoidFunction *)&setRate);
        xrGetInstanceProcAddr(inst, "xrEnumerateDisplayRefreshRatesFB", (PFN_xrVoidFunction *)&listRates);
    }
    if (fovOn) {
        xrGetInstanceProcAddr(inst, "xrCreateFoveationProfileFB", (PFN_xrVoidFunction *)&createFov);
        xrGetInstanceProcAddr(inst, "xrUpdateSwapchainFB", (PFN_xrVoidFunction *)&updateChain);
        if (!createFov || !updateChain) fovOn = 0;      /* still drawn directly: harmless without foveation */
    }
    if (hasPerf) xrGetInstanceProcAddr(inst, "xrPerfSettingsSetPerformanceLevelEXT", (PFN_xrVoidFunction *)&setPerf);

    XrSystemGetInfo gi = {XR_TYPE_SYSTEM_GET_INFO};
    gi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    CHECK(xrGetSystem(inst, &gi, &sys));
    PFN_xrGetOpenGLESGraphicsRequirementsKHR reqs = NULL;
    CHECK(xrGetInstanceProcAddr(inst, "xrGetOpenGLESGraphicsRequirementsKHR", (PFN_xrVoidFunction *)&reqs));
    XrGraphicsRequirementsOpenGLESKHR gr = {XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
    CHECK(reqs(inst, sys, &gr));                 /* mandatory before the session */

    XrGraphicsBindingOpenGLESAndroidKHR gb = {XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
    gb.display = SDL_EGL_GetCurrentDisplay();
    gb.config = SDL_EGL_GetCurrentConfig();
    gb.context = eglGetCurrentContext();
    XrSessionCreateInfo si = {XR_TYPE_SESSION_CREATE_INFO};
    si.next = &gb; si.systemId = sys;
    CHECK(xrCreateSession(inst, &si, &session));
    XrReferenceSpaceCreateInfo sp = {XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    sp.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;       /* origin at the head when the app starts */
    sp.poseInReferenceSpace.orientation.w = 1;
    CHECK(xrCreateReferenceSpace(session, &sp, &space));
    sp.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    CHECK(xrCreateReferenceSpace(session, &sp, &viewSpace));
    if (!makeActions() || !makeSwapchains()) return 0;
    SDL_GL_SetSwapInterval(0);                   /* xrWaitFrame paces the game, the window is never shown */
    return 1;
}

/* 72 Hz (the Quest 3 default: a missed 90 Hz frame stutters worse than a steady 72),
 * and the CPU and GPU clocks the headset keeps up under load */
/* the room, behind the menus */
static void ptInit(void) {
    PFN_xrCreatePassthroughFB create = NULL;
    PFN_xrCreatePassthroughLayerFB createLayer = NULL;
    PFN_xrPassthroughStartFB start = NULL;
    xrGetInstanceProcAddr(inst, "xrCreatePassthroughFB", (PFN_xrVoidFunction *)&create);
    xrGetInstanceProcAddr(inst, "xrCreatePassthroughLayerFB", (PFN_xrVoidFunction *)&createLayer);
    xrGetInstanceProcAddr(inst, "xrPassthroughStartFB", (PFN_xrVoidFunction *)&start);
    if (!create || !createLayer || !start) return;
    XrPassthroughCreateInfoFB ci = {XR_TYPE_PASSTHROUGH_CREATE_INFO_FB};
    if (XR_FAILED(create(session, &ci, &pt))) { SDL_Log("xr: passthrough refused"); return; }
    XrPassthroughLayerCreateInfoFB li = {XR_TYPE_PASSTHROUGH_LAYER_CREATE_INFO_FB};
    li.passthrough = pt; li.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB; li.purpose = XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
    if (XR_FAILED(createLayer(session, &li, &ptl)) || XR_FAILED(start(pt))) { SDL_Log("xr: passthrough layer refused"); return; }
    ptOk = 1;
}
void xrPassthrough(int on) { ptWanted = on && ptOk; }
int xrPassthroughOn(void) { return ptOk; }

static void tune(void) {
    if (hasPT) ptInit();
    if (setRate && listRates) {
        float rates[8];
        uint32_t n = 0;
        if (XR_SUCCEEDED(listRates(session, 8, &n, rates))) {
            float best = 0;
            for (uint32_t i = 0; i < n; i++) if (rates[i] <= 72 && rates[i] > best) best = rates[i];
            if (best > 0) setRate(session, best);
        }
    }
    if (setPerf) {
        setPerf(session, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
        setPerf(session, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
    }
}

/* session state; 0 = the runtime wants the app gone */
int xrPoll(void) {
    XrEventDataBuffer ev = {XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(inst, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            XrSessionState s = ((XrEventDataSessionStateChanged *)&ev)->state;
            if (s == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi = {XR_TYPE_SESSION_BEGIN_INFO};
                bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                running = XR_SUCCEEDED(xrBeginSession(session, &bi));
                if (running) tune();
            } else if (s == XR_SESSION_STATE_STOPPING) {
                xrEndSession(session);
                running = 0;
            } else if (s == XR_SESSION_STATE_EXITING || s == XR_SESSION_STATE_LOSS_PENDING) quitting = 1;
        }
        ev = (XrEventDataBuffer){XR_TYPE_EVENT_DATA_BUFFER};
    }
    return !quitting;
}
int xrRunning(void) { return running; }

/* column-major world(stage)->eye: the inverse of the eye's pose */
static void viewMatrix(const XrPosef *p, float *m) {
    float x = p->orientation.x, y = p->orientation.y, z = p->orientation.z, w = p->orientation.w;
    float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y),      /* rows of R */
                  2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
                  2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
    XrVector3f t = p->position;
    for (int c = 0; c < 3; c++) {
        for (int k = 0; k < 3; k++) m[c * 4 + k] = r[c * 3 + k];                          /* R transposed */
        m[c * 4 + 3] = 0;
    }
    for (int k = 0; k < 3; k++) m[12 + k] = -(r[k] * t.x + r[3 + k] * t.y + r[6 + k] * t.z);
    m[15] = 1;
}

/* where the right controller points, in game angles (world yaw, pitch down positive); 0 = not tracked */
int xrAim(float *yaw, float *down) {
    return 0;                                    /* the weapon is held as on desktop: it shoots where you look */
    if (!aimOk) return 0;
    *yaw = bodyYaw + aimYaw; *down = aimPitch;
    return 1;
}

/* wait for the headset and read where the head is. The game's playerYaw and pitch follow it,
 * so movement, aim and culling go where you look. 1 = draw this frame. */
int xrFrameStart(Eye out[2]) {
    XrFrameWaitInfo wi = {XR_TYPE_FRAME_WAIT_INFO};
    frame = (XrFrameState){XR_TYPE_FRAME_STATE};
    located = 0;
    if (XR_FAILED(xrWaitFrame(session, &wi, &frame))) return 0;
    XrFrameBeginInfo bi = {XR_TYPE_FRAME_BEGIN_INFO};
    xrBeginFrame(session, &bi);
    if (!frame.shouldRender) return 0;
    XrViewLocateInfo li = {XR_TYPE_VIEW_LOCATE_INFO};
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = frame.predictedDisplayTime;
    li.space = space;
    XrViewState vs = {XR_TYPE_VIEW_STATE};
    views[0] = views[1] = (XrView){XR_TYPE_VIEW};
    uint32_t n = 0;
    if (XR_FAILED(xrLocateViews(session, &li, &vs, 2, &n, views)) || n != 2 ||
        !(vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) return 0;

    XrQuaternionf q = views[0].pose.orientation;                     /* forward = q * (0,0,-1) */
    float hp;
    bodyYaw = playerYaw - headYaw;               /* whatever the game did to the yaw turns the body */
    qYawPitch(q.x, q.y, q.z, q.w, &headYaw, &hp);
    playerYaw = bodyYaw + headYaw;
    pitch = hp;

    XrVector3f a = views[0].pose.position, b = views[1].pose.position;
    float half = 0.5f * sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    for (int e = 0; e < 2; e++) {
        viewMatrix(&views[e].pose, matrices[e]);
        out[e] = (Eye){tanf(views[e].fov.angleLeft), tanf(views[e].fov.angleRight),
                       tanf(views[e].fov.angleDown), tanf(views[e].fov.angleUp),
                       e ? half : -half, matrices[e], bodyYaw, NULL};
    }
    leftOk = 0;
    XrSpaceLocation ll = {XR_TYPE_SPACE_LOCATION};
    if (cfg.vrMoveHand && aimLSpace && XR_SUCCEEDED(xrLocateSpace(aimLSpace, space, frame.predictedDisplayTime, &ll)) &&
        (ll.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) {
        XrQuaternionf g = ll.pose.orientation;
        float lp;
        qYawPitch(g.x, g.y, g.z, g.w, &leftYaw, &lp);
        leftOk = 1;
    }
    XrSpaceLocation gl = {XR_TYPE_SPACE_LOCATION};
    if (cfg.vrLeftHand && gripLSpace && XR_SUCCEEDED(xrLocateSpace(gripLSpace, space, frame.predictedDisplayTime, &gl)) &&
        (gl.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) && (gl.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
        XrQuaternionf g = gl.pose.orientation;
        float gm[16], gp3[3] = {gl.pose.position.x, gl.pose.position.y, gl.pose.position.z};
        poseMatrix(g.x, g.y, g.z, g.w, gp3, gm);
        (void)gm;                                       /* the arms are the game's, as on desktop: the controllers do not place them */
    }
    for (int k = 0; k < 3; k++) headPos[k] = 0.5f * ((&views[0].pose.position.x)[k] + (&views[1].pose.position.x)[k]);
    aimOk = 0; hitOk = 0;
    XrSpaceLocation loc = {XR_TYPE_SPACE_LOCATION};
    if (aimSpace && XR_SUCCEEDED(xrLocateSpace(aimSpace, space, frame.predictedDisplayTime, &loc)) &&
        (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) && (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
        XrQuaternionf h = loc.pose.orientation;
        qYawPitch(h.x, h.y, h.z, h.w, &aimYaw, &aimPitch);
        uiRay(&loc.pose);
        float pm[16], pos[3] = {loc.pose.position.x, loc.pose.position.y, loc.pose.position.z};
        poseMatrix(h.x, h.y, h.z, h.w, pos, pm);
        (void)pm;
        aimOk = 1;
        /* both hands on the weapon: left grip squeezed and close to the right hand. The shot then goes along the line
         * from the left hand to the right one, which is steadier than one wrist. */
        twoHand = 0;
        XrSpaceLocation g2 = {XR_TYPE_SPACE_LOCATION};
        if (gripLSpace && flag(aSqueezeL).currentState && XR_SUCCEEDED(xrLocateSpace(gripLSpace, space, frame.predictedDisplayTime, &g2)) &&
            (g2.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
            float dx = loc.pose.position.x - g2.pose.position.x, dy = loc.pose.position.y - g2.pose.position.y, dz = loc.pose.position.z - g2.pose.position.z;
            float hz = hypotf(dx, dz);
            if (hz > 0.05f && sqrtf(dx * dx + dy * dy + dz * dz) < 0.55f) {
                aimYaw = atan2f(-dx, -dz); aimPitch = -atan2f(dy, hz); twoHand = 1;
            }
        }
    }
    located = 1;
    return 1;
}

void xrSceneBegin(int *w, int *h) {
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo);
    *w = eyes[0].w; *h = eyes[0].h;
}

/* bind the image of eye e as the target; 0 = not available */
int xrEyeBegin(int e) {
    uint32_t i = 0;
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(xrAcquireSwapchainImage(eyes[e].chain, &ai, &i))) return 0;
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(eyes[e].chain, &wi))) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
    if (vrDirect && msSamples && fbMsTex) fbMsTex(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, eyes[e].img[i].image, 0, msSamples);
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, eyes[e].img[i].image, 0);
    if (vrDirect) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneDepth);   /* the scene is drawn here */
    if (srgb) glDisable(FRAMEBUFFER_SRGB);
    return 1;
}
/* the interface image: w x h pixels, created the first time */
int xrUiBegin(int sw, int sh, int *w, int *h) {
    if (!uiChain) {
        uiW = 1536; uiH = uiW * sh / sw;
        if (uiH > 1536) { uiH = 1536; uiW = uiH * sw / sh; }
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        ci.format = srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8; ci.sampleCount = 1; ci.faceCount = 1; ci.arraySize = 1; ci.mipCount = 1;
        ci.width = (uint32_t)uiW; ci.height = (uint32_t)uiH;
        if (XR_FAILED(xrCreateSwapchain(session, &ci, &uiChain))) { SDL_Log("xr: interface swapchain refused"); uiChain = XR_NULL_HANDLE; return 0; }
        xrEnumerateSwapchainImages(uiChain, 0, &uiN, NULL);
        if (uiN > 8) uiN = 8;
        for (uint32_t i = 0; i < uiN; i++) uiImg[i] = (XrSwapchainImageOpenGLESKHR){XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR};
        xrEnumerateSwapchainImages(uiChain, uiN, &uiN, (XrSwapchainImageBaseHeader *)uiImg);
        glGenFramebuffers(1, &uiFbo);
    }
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(xrAcquireSwapchainImage(uiChain, &ai, &uiIdx))) return 0;
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(uiChain, &wi))) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER, uiFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, uiImg[uiIdx].image, 0);
    if (srgb) glDisable(FRAMEBUFFER_SRGB);
    *w = uiW; *h = uiH;
    return 1;
}
void xrUiDone(int drawn) { uiDrawn = drawn; }
void xrUiEnd(void) {
    if (srgb) glEnable(FRAMEBUFFER_SRGB);
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(uiChain, &ri);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* where the interface hangs: menu 0 = in the view (the HUD), 1 = fixed in the room in front of where you looked (the menus).
 * width and height in meters, yOff the height of the quad's center in the view. gaze = the head's yaw, dt for the glide. */
void xrUiPlace(int menu, float width, float height, float yOff, float gaze, float dt) {
    static int wasMenu;
    uiSizeW = width; uiSizeH = height; uiYOff = yOff;
    if (menu && !wasMenu) { menuYaw = gaze; for (int k = 0; k < 3; k++) menuPos[k] = headPos[k]; }
    else if (menu) {                             /* it stays where it is, and comes round when you turn well away from it */
        static int coming;
        float d = gaze - menuYaw;
        d -= 6.2831853f * floorf(d / 6.2831853f + 0.5f);
        if (fabsf(d) > 0.7f) coming = 1;
        if (coming) {
            menuYaw += d * fminf(1, dt * 4);
            for (int k = 0; k < 3; k++) menuPos[k] = headPos[k];
            if (fabsf(d) < 0.03f) coming = 0;
        }
    }
    wasMenu = menu; uiMenu = menu;
}
/* where the right controller's ray meets the menu: u, v in 0..1 from the top left; 0 = it misses (or the HUD is shown) */
int xrUiHit(float *u, float *v) { *u = hitU; *v = hitV; return hitOk; }
static void uiLayerPose(XrPosef *p) {
    if (!uiMenu) {
        p->orientation = (XrQuaternionf){0, 0, 0, 1};
        p->position = (XrVector3f){0, uiYOff, -1.5f};
        return;
    }
    float s = sinf(menuYaw / 2), c = cosf(menuYaw / 2);
    p->orientation = (XrQuaternionf){0, s, 0, c};
    p->position = (XrVector3f){menuPos[0] - sinf(menuYaw) * 1.5f, menuPos[1] + uiYOff, menuPos[2] - cosf(menuYaw) * 1.5f};
}
/* the menu quad faces +z in its own frame: a ray with origin o and direction d, both in the room, meets it where? */
static void uiRay(const XrPosef *aim) {
    hitOk = 0;
    if (!uiMenu) return;
    XrPosef q;
    uiLayerPose(&q);
    float qx = q.orientation.x, qy = q.orientation.y, qz = q.orientation.z, qw = q.orientation.w;
    float nx = 2 * (qx * qz + qw * qy), ny = 2 * (qy * qz - qw * qx), nz = 1 - 2 * (qx * qx + qy * qy);       /* the quad's normal */
    float rx = 1 - 2 * (qy * qy + qz * qz), ry = 2 * (qx * qy + qw * qz), rz = 2 * (qx * qz - qw * qy);        /* its right */
    float ux = 2 * (qx * qy - qw * qz), uy = 1 - 2 * (qx * qx + qz * qz), uz = 2 * (qy * qz + qw * qx);        /* its up */
    float ax = aim->orientation.x, ay = aim->orientation.y, az = aim->orientation.z, aw = aim->orientation.w;
    float dx = -2 * (ax * az + aw * ay), dy = -2 * (ay * az - aw * ax), dz = -(1 - 2 * (ax * ax + ay * ay));    /* the ray: -z of the aim pose */
    float den = dx * nx + dy * ny + dz * nz;
    if (fabsf(den) < 1e-4f) return;
    float ox = aim->position.x - q.position.x, oy = aim->position.y - q.position.y, oz = aim->position.z - q.position.z;
    float t = -(ox * nx + oy * ny + oz * nz) / den;
    if (t <= 0) return;
    float hx = ox + t * dx, hy = oy + t * dy, hz = oz + t * dz;
    float lu = hx * rx + hy * ry + hz * rz, lv = hx * ux + hy * uy + hz * uz;
    if (fabsf(lu) > uiSizeW / 2 || fabsf(lv) > uiSizeH / 2) return;
    hitU = lu / uiSizeW + 0.5f; hitV = 0.5f - lv / uiSizeH; hitOk = 1;
}

int xrMultiview(void) { return mvOn; }
int xrMvBegin(void) {                           /* the two eyes are the two layers of one image, drawn in one pass */
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(xrAcquireSwapchainImage(eyes[0].chain, &ai, &mvIndex))) return 0;
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(eyes[0].chain, &wi))) return 0;
    if (!mvFbo) glGenFramebuffers(1, &mvFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, mvFbo);
    GLuint img = eyes[0].img[mvIndex].image;
    if (mvSamples) {
        fbMvMs(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, img, 0, mvSamples, 0, 2);
        fbMvMs(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, mvDepth, 0, mvSamples, 0, 2);
    } else {
        fbMv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, img, 0, 0, 2);
        fbMv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, mvDepth, 0, 0, 2);
    }
    if (srgb) glDisable(FRAMEBUFFER_SRGB);
    return 1;
}
void xrMvLayer(int e) {                         /* one eye's layer alone, for what is drawn over the scene */
    if (!mvLayerFbo) glGenFramebuffers(1, &mvLayerFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, mvLayerFbo);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, eyes[0].img[mvIndex].image, 0, e);
}
void xrMvEnd(void) {
    if (srgb) glEnable(FRAMEBUFFER_SRGB);
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(eyes[0].chain, &ri);
}
void xrEyeSize(int *w, int *h) { *w = eyes[0].w; *h = eyes[0].h; }
void xrEyeEnd(int e) {
    if (srgb) glEnable(FRAMEBUFFER_SRGB);
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(eyes[e].chain, &ri);
}

/* every xrFrameStart needs its end; drawn = both eyes were released */
void xrFrameFinish(int drawn) {
    XrCompositionLayerProjectionView pv[2];
    XrCompositionLayerProjection layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    XrCompositionLayerPassthroughFB room = {XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB};
    XrCompositionLayerQuad ui = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    const XrCompositionLayerBaseHeader *layers[3] = {(const XrCompositionLayerBaseHeader *)&room, (const XrCompositionLayerBaseHeader *)&layer, (const XrCompositionLayerBaseHeader *)&ui};
    for (int e = 0; e < 2; e++) {
        pv[e] = (XrCompositionLayerProjectionView){XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        pv[e].pose = views[e].pose; pv[e].fov = views[e].fov;
        pv[e].subImage.swapchain = eyes[mvOn ? 0 : e].chain;
        pv[e].subImage.imageArrayIndex = mvOn ? e : 0;
        pv[e].subImage.imageRect.extent.width = eyes[e].w;
        pv[e].subImage.imageRect.extent.height = eyes[e].h;
    }
    layer.space = space; layer.viewCount = 2; layer.views = pv;
    XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
    ei.displayTime = frame.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    int roomOn = ptWanted && ptOk;
    room.layerHandle = ptl; room.flags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    if (roomOn) layer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;       /* the scene's alpha 0 lets the room through */
    int uiOn = uiChain && uiDrawn;
    ui.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;       /* premultiplied: the interface is drawn over transparent black */
    ui.space = uiMenu ? space : viewSpace;
    ui.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    ui.subImage.swapchain = uiChain;
    ui.subImage.imageRect.extent.width = uiW; ui.subImage.imageRect.extent.height = uiH;
    uiLayerPose(&ui.pose);
    ui.size.width = uiSizeW; ui.size.height = uiSizeH;
    const XrCompositionLayerBaseHeader *list[3];
    int nl = 0;
    if (drawn && located) { if (roomOn) list[nl++] = layers[0]; list[nl++] = layers[1]; if (uiOn) list[nl++] = layers[2]; }
    ei.layerCount = nl; ei.layers = list;
    xrEndFrame(session, &ei);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* ---- controllers ---- */
int xrLeftSqueeze(void);
static XrActionStateBoolean flag(XrAction a) {
    XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO, NULL, a, XR_NULL_PATH};
    XrActionStateBoolean s = {XR_TYPE_ACTION_STATE_BOOLEAN};
    xrGetActionStateBoolean(session, &gi, &s);
    return s;
}
static int pressed(XrAction a) { XrActionStateBoolean s = flag(a); return s.currentState && s.changedSinceLastSync; }
static XrVector2f stick(XrAction a) {
    XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO, NULL, a, XR_NULL_PATH};
    XrActionStateVector2f s = {XR_TYPE_ACTION_STATE_VECTOR2F};
    xrGetActionStateVector2f(session, &gi, &s);
    return s.isActive ? s.currentState : (XrVector2f){0, 0};
}
/* one press becomes a user event carrying the IA_ code: the game's event loop does the rest */
static void post(int ia) {
    SDL_Event ev = {0};
    ev.type = SDL_EVENT_USER;
    ev.user.code = ia;
    SDL_PushEvent(&ev);
}

static PlayerInput held;
void xrInput(int inMenu) {
    XrActiveActionSet as = {set, XR_NULL_PATH};
    XrActionsSyncInfo si = {XR_TYPE_ACTIONS_SYNC_INFO};
    si.countActiveActionSets = 1; si.activeActionSets = &as;
    held = (PlayerInput){0};
    if (!running || xrSyncActions(session, &si) != XR_SUCCESS) return;     /* not focused: no input */
    XrVector2f m = stick(aMove), t = stick(aTurn);
    held.fwd = fabsf(m.y) > 0.2f ? m.y : 0;
    held.strafe = fabsf(m.x) > 0.2f ? m.x : 0;
    held.sprint = flag(aSprint).currentState;
    if (flag(aPinchL).currentState) held.fwd = 1;         /* bare hands have no stick: the left pinch walks ahead */
    held.jump = flag(aA).currentState;

    static int turned, navX, navY;
    int tx = t.x > 0.7f ? 1 : t.x < -0.7f ? -1 : turned && fabsf(t.x) > 0.4f ? turned : 0;
    if (cfg.vrSmooth) {                          /* continuous: 120 degrees per second at full deflection */
        static Uint64 last;
        Uint64 now = SDL_GetTicks();
        float dt = last ? fminf(0.05f, (now - last) / 1000.0f) : 0;
        last = now;
        if (fabsf(t.x) > 0.2f && !inMenu && !heldDog()) playerYaw -= t.x * 120.0f * dt * 3.14159f / 180;
    } else if (tx && !turned && !inMenu && !heldDog()) playerYaw -= tx * SNAP * 3.14159f / 180;
    turned = tx;
    int nx = m.x > 0.7f ? 1 : m.x < -0.7f ? -1 : 0, ny = m.y > 0.7f ? 1 : m.y < -0.7f ? -1 : 0;
    if (inMenu) {
        if (ny && ny != navY) post(ny > 0 ? IA_UP : IA_DOWN);
        if (nx && nx != navX) post(nx > 0 ? IA_RIGHT : IA_LEFT);
    }
    navX = nx; navY = ny;

    if (pressed(aTrigger)) post(inMenu ? IA_OK : IA_FIRE);
    if (pressed(aA)) post(inMenu ? IA_OK : IA_CONFIRM);
    if (pressed(aB)) post(inMenu ? IA_BACK : IA_RELOAD);
    if (pressed(aX) && !inMenu) post(IA_NEXT);
    if (pressed(aY) && !inMenu) post(IA_GUIDE);
    if (pressed(aMenu)) post(inMenu ? IA_BACK : IA_PAUSE);
}
void xrMove(PlayerInput *in) {
    if (leftOk) {                                /* the stick moves you where the left controller points, not where you look */
        moveRelative(leftYaw - headYaw, &held.fwd, &held.strafe);
    }
    in->fwd = fmaxf(-1, fminf(1, in->fwd + held.fwd));
    in->strafe = fmaxf(-1, fminf(1, in->strafe + held.strafe));
    in->sprint |= held.sprint;
    in->jump |= held.jump;
}
void xrRumble(float strength, int ms) {
    if (!running || strength <= 0) return;
    XrHapticVibration v = {XR_TYPE_HAPTIC_VIBRATION};
    v.amplitude = fminf(1, strength);
    v.duration = (XrDuration)ms * 1000000;
    v.frequency = XR_FREQUENCY_UNSPECIFIED;
    for (int i = 0; i < 2; i++) {
        XrHapticActionInfo hi = {XR_TYPE_HAPTIC_ACTION_INFO, NULL, aBuzz, hands[i]};
        xrApplyHapticFeedback(session, &hi, (const XrHapticBaseHeader *)&v);
    }
}
int xrTwoHand(void) { return 0; }                 /* the arms are not the controllers' (xrAim) */
int xrLeftSqueeze(void) { return flag(aSqueezeL).currentState; }
#endif
