// OpenXR, without the loader library.
//
// The usual way to reach a headset is to link Khronos' loader and ship
// openxr_loader next to the program. This is one file with nothing beside
// it, so instead it does what the loader does: find the active runtime's
// manifest, load the library it names, negotiate the interface, and take
// xrGetInstanceProcAddr from that. Every other entry point comes from
// there.
//
// Windows reads the manifest path out of the registry. Linux follows the
// XDG search order that the loader uses. Both end in the same place.

#include "vr/vr.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/log.hpp"

// The OpenXR structs are filled field by field and their `next` chains
// stay null, which the aggregate-initialisation warning does not like.
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <unknwn.h>   // some Windows OpenXR extensions name IUnknown
#include <windows.h>
#define XR_USE_PLATFORM_WIN32
#else
#include <dlfcn.h>
#include <X11/Xlib.h>
#include <GL/glx.h>
#define XR_USE_PLATFORM_XLIB
#endif

#define XR_USE_GRAPHICS_API_OPENGL
#include "openxr/openxr.h"
#include "openxr/openxr_loader_negotiation.h"
#include "openxr/openxr_platform.h"

namespace mc::vr {
namespace {

constexpr int kMaxViews = 2;

#define MC_XR_FUNCS(X)                        \
    X(xrEnumerateInstanceExtensionProperties) \
    X(xrCreateInstance)                       \
    X(xrDestroyInstance)                      \
    X(xrGetInstanceProperties)                \
    X(xrGetSystem)                            \
    X(xrGetSystemProperties)                  \
    X(xrEnumerateViewConfigurationViews)      \
    X(xrEnumerateEnvironmentBlendModes)       \
    X(xrCreateSession)                        \
    X(xrDestroySession)                       \
    X(xrBeginSession)                         \
    X(xrEndSession)                           \
    X(xrPollEvent)                            \
    X(xrCreateReferenceSpace)                 \
    X(xrDestroySpace)                         \
    X(xrEnumerateSwapchainFormats)            \
    X(xrCreateSwapchain)                      \
    X(xrDestroySwapchain)                     \
    X(xrEnumerateSwapchainImages)             \
    X(xrAcquireSwapchainImage)                \
    X(xrWaitSwapchainImage)                   \
    X(xrReleaseSwapchainImage)                \
    X(xrWaitFrame)                            \
    X(xrBeginFrame)                           \
    X(xrEndFrame)                             \
    X(xrLocateViews)                          \
    X(xrLocateSpace)                          \
    X(xrCreateActionSet)                      \
    X(xrDestroyActionSet)                     \
    X(xrCreateAction)                         \
    X(xrStringToPath)                         \
    X(xrSuggestInteractionProfileBindings)    \
    X(xrAttachSessionActionSets)              \
    X(xrSyncActions)                          \
    X(xrGetActionStateFloat)                  \
    X(xrGetActionStateBoolean)                \
    X(xrGetActionStateVector2f)               \
    X(xrCreateActionSpace)

#define MC_XR_DECLARE(name) PFN_##name p##name = nullptr;
MC_XR_FUNCS(MC_XR_DECLARE)
#undef MC_XR_DECLARE
PFN_xrGetInstanceProcAddr pxrGetInstanceProcAddr = nullptr;
PFN_xrGetOpenGLGraphicsRequirementsKHR pxrGetOpenGLGraphicsRequirementsKHR = nullptr;

struct Hand {
    XrSpace aim = XR_NULL_HANDLE;
    XrSpace grip = XR_NULL_HANDLE;
};

struct State {
#ifdef _WIN32
    HMODULE library = nullptr;
#else
    void* library = nullptr;
#endif
    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace space = XR_NULL_HANDLE;
    XrSessionState sessionState = XR_SESSION_STATE_UNKNOWN;
    XrSwapchain chain[kMaxViews] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrSwapchainImageOpenGLKHR* images[kMaxViews] = {nullptr, nullptr};
    std::uint32_t imageCount[kMaxViews] = {0, 0};
    GLuint framebuffer[kMaxViews] = {0, 0};
    GLuint depth[kMaxViews] = {0, 0};
    XrViewConfigurationView config[kMaxViews] = {};
    XrView xrViews[kMaxViews] = {};
    XrCompositionLayerProjectionView projection[kMaxViews] = {};
    View views[kMaxViews] = {};
    std::uint32_t viewCount = 0;
    XrFrameState frame = {};
    XrEnvironmentBlendMode blend = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    bool sessionRunning = false;
    bool ended = false;
    bool render = false;
    bool frameBegun = false;

    XrActionSet actions = XR_NULL_HANDLE;
    XrAction aAim = XR_NULL_HANDLE, aGrip = XR_NULL_HANDLE, aSqueeze = XR_NULL_HANDLE;
    XrAction aTrigger = XR_NULL_HANDLE, aStick = XR_NULL_HANDLE, aStickClick = XR_NULL_HANDLE;
    XrAction aLower = XR_NULL_HANDLE, aUpper = XR_NULL_HANDLE;
    Hand hand[kHands];
    XrPath handPath[kHands] = {XR_NULL_PATH, XR_NULL_PATH};
    Input in;
    bool prevLower[kHands] = {false, false};
    bool prevUpper[kHands] = {false, false};
    bool prevClick[kHands] = {false, false};
    float renderScale = 1.0f;
    std::int64_t format = 0;   // the swapchains' colour format
    // The recentring: the play space's point and level heading that count as the seat's (recenter). Pending: take it from the
    // next tracked head; kept pending until the session has had focus, so a headset picked up after the start is measured worn.
    bool recentrePending = true;
    Vec3 origin{0.0f, 0.0f, 0.0f};
    float originCos = 1.0f, originSin = 0.0f;
};

State g;

// A direction, and a point, of the play space as the recentred seat has them: turned about the vertical so that the heading taken
// then is straight ahead (-z), and measured from where the head was.
Vec3 seatDirection(Vec3 v) {
    return {v.x * g.originCos + v.z * g.originSin, v.y, -v.x * g.originSin + v.z * g.originCos};
}
Vec3 seatPoint(Vec3 p) { return seatDirection(p - g.origin); }
Basis seatBasis(const Basis& b) {
    Basis r;
    r.x = seatDirection(b.x);
    r.y = seatDirection(b.y);
    r.z = seatDirection(b.z);
    return r;
}

bool ok(XrResult r, const char* what) {
    if (XR_SUCCEEDED(r)) return true;
    logMessage("vr: %s failed (%d)", what, static_cast<int>(r));
    return false;
}

// ------------------------------------------------- finding the runtime --

// The manifest is a small JSON file whose "library_path" names the
// runtime's shared library, relative to the manifest if it is not
// absolute. Reading that one key is the whole of what is needed here, so
// there is no JSON parser.
bool libraryPathFromManifest(const char* manifestPath, std::string& out) {
    std::FILE* f = std::fopen(manifestPath, "rb");
    if (!f) return false;
    char buf[8192];
    std::size_t n = std::fread(buf, 1, sizeof buf - 1, f);
    std::fclose(f);
    buf[n] = '\0';

    const char* key = std::strstr(buf, "\"library_path\"");
    if (!key) return false;
    const char* quote = std::strchr(key + 14, '"');
    if (!quote) return false;
    const char* start = quote + 1;
    const char* end = std::strchr(start, '"');
    if (!end || end <= start) return false;

    std::string lib;
    for (const char* p = start; p < end; ++p) {
        // The JSON escapes its separators on Windows.
        if (*p == '\\' && p + 1 < end && p[1] == '\\') ++p;
        lib.push_back(*p);
    }
    bool absolute = (!lib.empty() && (lib[0] == '/' || lib[0] == '\\')) ||
                    (lib.size() > 1 && lib[1] == ':');
    if (absolute) {
        out = lib;
        return true;
    }
    std::string dir = manifestPath;
    std::size_t slash = dir.find_last_of("/\\");
    dir = (slash == std::string::npos) ? std::string() : dir.substr(0, slash + 1);
    out = dir + lib;
    return true;
}

#ifdef _WIN32

bool fileExists(const char* path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

bool activeRuntimeManifest(std::string& out) {
    // (as the loader does: the variable overrides the registry's runtime)
    if (const char* override_ = std::getenv("XR_RUNTIME_JSON")) {
        if (fileExists(override_)) {
            out = override_;
            return true;
        }
    }
    static const char* const kKeys[] = {"SOFTWARE\\Khronos\\OpenXR\\1",
                                        "SOFTWARE\\Khronos\\OpenXR\\2"};
    for (const char* key : kKeys) {
        HKEY handle;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ | KEY_WOW64_64KEY, &handle) !=
            ERROR_SUCCESS) {
            continue;
        }
        char value[1024] = {0};
        DWORD type = 0, size = sizeof value - 1;
        LONG r = RegQueryValueExA(handle, "ActiveRuntime", nullptr, &type,
                                  reinterpret_cast<BYTE*>(value), &size);
        RegCloseKey(handle);
        if (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
            out = value;
            return true;
        }
    }
    return false;
}

void* loadLibraryFile(const char* path) {
    return reinterpret_cast<void*>(LoadLibraryA(path));
}
void* librarySymbol(void* lib, const char* name) {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib), name));
}
void unloadLibrary(void* lib) {
    if (lib) FreeLibrary(static_cast<HMODULE>(lib));
}

#else

bool fileExists(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

// The same search order the Khronos loader uses on Linux.
bool activeRuntimeManifest(std::string& out) {
    if (const char* override = std::getenv("XR_RUNTIME_JSON")) {
        if (fileExists(override)) {
            out = override;
            return true;
        }
    }
    std::string candidates[8];
    int count = 0;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        candidates[count++] = std::string(xdg) + "/openxr/1/active_runtime.json";
    } else if (const char* home = std::getenv("HOME")) {
        candidates[count++] = std::string(home) + "/.config/openxr/1/active_runtime.json";
    }
    candidates[count++] = "/etc/xdg/openxr/1/active_runtime.json";
    candidates[count++] = "/usr/local/share/openxr/1/active_runtime.json";
    candidates[count++] = "/usr/share/openxr/1/active_runtime.json";
    candidates[count++] = "/usr/local/etc/openxr/1/active_runtime.json";
    for (int i = 0; i < count; ++i) {
        if (fileExists(candidates[i].c_str())) {
            out = candidates[i];
            return true;
        }
    }
    return false;
}

void* loadLibraryFile(const char* path) { return dlopen(path, RTLD_NOW | RTLD_LOCAL); }
void* librarySymbol(void* lib, const char* name) { return dlsym(lib, name); }
void unloadLibrary(void* lib) {
    if (lib) dlclose(lib);
}

#endif

bool loadRuntime() {
    if (g.library) return true;
    std::string manifest;
    if (!activeRuntimeManifest(manifest)) {
        logMessage("vr: no OpenXR runtime is registered on this machine");
        return false;
    }
    std::string libPath;
    if (!libraryPathFromManifest(manifest.c_str(), libPath)) {
        logMessage("vr: cannot read the runtime manifest %s", manifest.c_str());
        return false;
    }
    void* lib = loadLibraryFile(libPath.c_str());
    if (!lib) {
        logMessage("vr: cannot load the runtime %s", libPath.c_str());
        return false;
    }
#ifdef _WIN32
    g.library = static_cast<HMODULE>(lib);
#else
    g.library = lib;
#endif

    // A runtime does not simply export xrGetInstanceProcAddr: the loader
    // is expected to negotiate for it, agreeing an interface version
    // first. That handshake is the rest of what the loader would do.
    auto negotiate = reinterpret_cast<PFN_xrNegotiateLoaderRuntimeInterface>(
        librarySymbol(lib, "xrNegotiateLoaderRuntimeInterface"));
    if (negotiate) {
        XrNegotiateLoaderInfo info{};
        info.structType = XR_LOADER_INTERFACE_STRUCT_LOADER_INFO;
        info.structVersion = XR_LOADER_INFO_STRUCT_VERSION;
        info.structSize = sizeof info;
        info.minInterfaceVersion = 1;
        info.maxInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
        info.minApiVersion = XR_MAKE_VERSION(1, 0, 0);
        info.maxApiVersion = XR_MAKE_VERSION(1, 1, 255);
        XrNegotiateRuntimeRequest request{};
        request.structType = XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST;
        request.structVersion = XR_RUNTIME_INFO_STRUCT_VERSION;
        request.structSize = sizeof request;
        XrResult r = negotiate(&info, &request);
        if (XR_SUCCEEDED(r) && request.getInstanceProcAddr) {
            pxrGetInstanceProcAddr = request.getInstanceProcAddr;
            logMessage("vr: runtime interface %u, API %u.%u",
                       static_cast<unsigned>(request.runtimeInterfaceVersion),
                       static_cast<unsigned>(XR_VERSION_MAJOR(request.runtimeApiVersion)),
                       static_cast<unsigned>(XR_VERSION_MINOR(request.runtimeApiVersion)));
        } else {
            logMessage("vr: the runtime refused the handshake (%d)", static_cast<int>(r));
        }
    }
    if (!pxrGetInstanceProcAddr) {
        // Some runtimes export it anyway.
        pxrGetInstanceProcAddr = reinterpret_cast<PFN_xrGetInstanceProcAddr>(
            librarySymbol(lib, "xrGetInstanceProcAddr"));
    }
    if (!pxrGetInstanceProcAddr) {
        logMessage("vr: the runtime gives no entry point");
        unloadLibrary(lib);
        g.library = nullptr;
        return false;
    }
    logMessage("vr: runtime %s", libPath.c_str());
    return true;
}

bool loadFunctions(XrInstance instance) {
#define MC_XR_LOAD(name)                                                                       \
    if (XR_FAILED(pxrGetInstanceProcAddr(instance, #name,                                      \
                                         reinterpret_cast<PFN_xrVoidFunction*>(&p##name))) ||  \
        !p##name) {                                                                            \
        logMessage("vr: the runtime is missing %s", #name);                                    \
        return false;                                                                          \
    }
    MC_XR_FUNCS(MC_XR_LOAD)
#undef MC_XR_LOAD
    pxrGetInstanceProcAddr(instance, "xrGetOpenGLGraphicsRequirementsKHR",
                           reinterpret_cast<PFN_xrVoidFunction*>(&pxrGetOpenGLGraphicsRequirementsKHR));
    return true;
}

Basis basisOf(XrQuaternionf q) {
    Quat quat{q.x, q.y, q.z, q.w};
    return basisFromQuat(quat);
}

XrPath pathOf(const char* text) {
    XrPath p = XR_NULL_PATH;
    pxrStringToPath(g.instance, text, &p);
    return p;
}

XrAction makeAction(XrActionType type, const char* name, const char* label) {
    XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
    info.actionType = type;
    std::snprintf(info.actionName, sizeof info.actionName, "%s", name);
    std::snprintf(info.localizedActionName, sizeof info.localizedActionName, "%s", label);
    info.countSubactionPaths = kHands;
    info.subactionPaths = g.handPath;
    XrAction action = XR_NULL_HANDLE;
    ok(pxrCreateAction(g.actions, &info, &action), "xrCreateAction");
    return action;
}

void suggest(const char* profile, const XrActionSuggestedBinding* bindings, int count) {
    XrInteractionProfileSuggestedBinding s{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    s.interactionProfile = pathOf(profile);
    s.countSuggestedBindings = static_cast<std::uint32_t>(count);
    s.suggestedBindings = bindings;
    XrResult r = pxrSuggestInteractionProfileBindings(g.instance, &s);
    if (XR_FAILED(r)) {
        logMessage("vr: %s bindings refused (%d)", profile, static_cast<int>(r));
    }
}

bool setupInput() {
    g.handPath[0] = pathOf("/user/hand/left");
    g.handPath[1] = pathOf("/user/hand/right");

    XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::snprintf(si.actionSetName, sizeof si.actionSetName, "smallisland");
    std::snprintf(si.localizedActionSetName, sizeof si.localizedActionSetName, "Mega Cities");
    if (!ok(pxrCreateActionSet(g.instance, &si, &g.actions), "xrCreateActionSet")) return false;

    g.aAim = makeAction(XR_ACTION_TYPE_POSE_INPUT, "aim", "Pointer");
    g.aGrip = makeAction(XR_ACTION_TYPE_POSE_INPUT, "grip", "Hand");
    g.aSqueeze = makeAction(XR_ACTION_TYPE_FLOAT_INPUT, "squeeze", "Grip");
    g.aTrigger = makeAction(XR_ACTION_TYPE_FLOAT_INPUT, "trigger", "Trigger");
    g.aStick = makeAction(XR_ACTION_TYPE_VECTOR2F_INPUT, "stick", "Stick");
    g.aStickClick = makeAction(XR_ACTION_TYPE_BOOLEAN_INPUT, "stickclick", "Stick click");
    g.aLower = makeAction(XR_ACTION_TYPE_BOOLEAN_INPUT, "lower", "A / X");
    g.aUpper = makeAction(XR_ACTION_TYPE_BOOLEAN_INPUT, "upper", "B / Y");

    // Oculus Touch: A and B on the right, X and Y on the left, so "lower"
    // and "upper" mean the same finger on either hand.
    {
        const XrActionSuggestedBinding b[] = {
            {g.aAim, pathOf("/user/hand/left/input/aim/pose")},
            {g.aAim, pathOf("/user/hand/right/input/aim/pose")},
            {g.aGrip, pathOf("/user/hand/left/input/grip/pose")},
            {g.aGrip, pathOf("/user/hand/right/input/grip/pose")},
            {g.aSqueeze, pathOf("/user/hand/left/input/squeeze/value")},
            {g.aSqueeze, pathOf("/user/hand/right/input/squeeze/value")},
            {g.aTrigger, pathOf("/user/hand/left/input/trigger/value")},
            {g.aTrigger, pathOf("/user/hand/right/input/trigger/value")},
            {g.aStick, pathOf("/user/hand/left/input/thumbstick")},
            {g.aStick, pathOf("/user/hand/right/input/thumbstick")},
            {g.aStickClick, pathOf("/user/hand/left/input/thumbstick/click")},
            {g.aStickClick, pathOf("/user/hand/right/input/thumbstick/click")},
            {g.aLower, pathOf("/user/hand/left/input/x/click")},
            {g.aLower, pathOf("/user/hand/right/input/a/click")},
            {g.aUpper, pathOf("/user/hand/left/input/y/click")},
            {g.aUpper, pathOf("/user/hand/right/input/b/click")},
        };
        suggest("/interaction_profiles/oculus/touch_controller", b,
                static_cast<int>(sizeof b / sizeof *b));
    }
    // Valve Index: A and B on either side, and a force-sensing grip.
    {
        const XrActionSuggestedBinding b[] = {
            {g.aAim, pathOf("/user/hand/left/input/aim/pose")},
            {g.aAim, pathOf("/user/hand/right/input/aim/pose")},
            {g.aGrip, pathOf("/user/hand/left/input/grip/pose")},
            {g.aGrip, pathOf("/user/hand/right/input/grip/pose")},
            {g.aSqueeze, pathOf("/user/hand/left/input/squeeze/value")},
            {g.aSqueeze, pathOf("/user/hand/right/input/squeeze/value")},
            {g.aTrigger, pathOf("/user/hand/left/input/trigger/value")},
            {g.aTrigger, pathOf("/user/hand/right/input/trigger/value")},
            {g.aStick, pathOf("/user/hand/left/input/thumbstick")},
            {g.aStick, pathOf("/user/hand/right/input/thumbstick")},
            {g.aStickClick, pathOf("/user/hand/left/input/thumbstick/click")},
            {g.aStickClick, pathOf("/user/hand/right/input/thumbstick/click")},
            {g.aLower, pathOf("/user/hand/left/input/a/click")},
            {g.aLower, pathOf("/user/hand/right/input/a/click")},
            {g.aUpper, pathOf("/user/hand/left/input/b/click")},
            {g.aUpper, pathOf("/user/hand/right/input/b/click")},
        };
        suggest("/interaction_profiles/valve/index_controller", b,
                static_cast<int>(sizeof b / sizeof *b));
    }
    // HTC Vive wands: no sticks or face buttons, so the trackpad and the
    // menu button stand in.
    {
        const XrActionSuggestedBinding b[] = {
            {g.aAim, pathOf("/user/hand/left/input/aim/pose")},
            {g.aAim, pathOf("/user/hand/right/input/aim/pose")},
            {g.aGrip, pathOf("/user/hand/left/input/grip/pose")},
            {g.aGrip, pathOf("/user/hand/right/input/grip/pose")},
            {g.aSqueeze, pathOf("/user/hand/left/input/squeeze/click")},
            {g.aSqueeze, pathOf("/user/hand/right/input/squeeze/click")},
            {g.aTrigger, pathOf("/user/hand/left/input/trigger/value")},
            {g.aTrigger, pathOf("/user/hand/right/input/trigger/value")},
            {g.aStick, pathOf("/user/hand/left/input/trackpad")},
            {g.aStick, pathOf("/user/hand/right/input/trackpad")},
            {g.aStickClick, pathOf("/user/hand/left/input/trackpad/click")},
            {g.aStickClick, pathOf("/user/hand/right/input/trackpad/click")},
            {g.aUpper, pathOf("/user/hand/left/input/menu/click")},
            {g.aUpper, pathOf("/user/hand/right/input/menu/click")},
        };
        suggest("/interaction_profiles/htc/vive_controller", b,
                static_cast<int>(sizeof b / sizeof *b));
    }
    // Anything else the runtime knows how to map.
    {
        const XrActionSuggestedBinding b[] = {
            {g.aAim, pathOf("/user/hand/left/input/aim/pose")},
            {g.aAim, pathOf("/user/hand/right/input/aim/pose")},
            {g.aGrip, pathOf("/user/hand/left/input/grip/pose")},
            {g.aGrip, pathOf("/user/hand/right/input/grip/pose")},
            {g.aTrigger, pathOf("/user/hand/left/input/select/click")},
            {g.aTrigger, pathOf("/user/hand/right/input/select/click")},
            {g.aUpper, pathOf("/user/hand/left/input/menu/click")},
            {g.aUpper, pathOf("/user/hand/right/input/menu/click")},
        };
        suggest("/interaction_profiles/khr/simple_controller", b,
                static_cast<int>(sizeof b / sizeof *b));
    }

    for (int h = 0; h < kHands; ++h) {
        XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        info.poseInActionSpace.orientation.w = 1.0f;
        info.subactionPath = g.handPath[h];
        info.action = g.aAim;
        pxrCreateActionSpace(g.session, &info, &g.hand[h].aim);
        info.action = g.aGrip;
        pxrCreateActionSpace(g.session, &info, &g.hand[h].grip);
    }
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &g.actions;
    return ok(pxrAttachSessionActionSets(g.session, &attach), "xrAttachSessionActionSets");
}

void pollEvents() {
    for (;;) {
        XrEventDataBuffer e{XR_TYPE_EVENT_DATA_BUFFER};
        if (pxrPollEvent(g.instance, &e) != XR_SUCCESS) break;
        if (e.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            const auto* s = reinterpret_cast<const XrEventDataSessionStateChanged*>(&e);
            g.sessionState = s->state;
            if (s->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                if (ok(pxrBeginSession(g.session, &begin), "xrBeginSession")) {
                    g.sessionRunning = true;
                }
            } else if (s->state == XR_SESSION_STATE_STOPPING) {
                pxrEndSession(g.session);
                g.sessionRunning = false;
            } else if (s->state == XR_SESSION_STATE_EXITING || s->state == XR_SESSION_STATE_LOSS_PENDING) {
                g.sessionRunning = false;
                g.ended = true;
            }
            logMessage("vr: session state %d", static_cast<int>(s->state));
        } else if (e.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            g.recentrePending = true;   // the runtime's own recentre: its origin moves, so ours is taken again
        } else if (e.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
            g.sessionRunning = false;
            g.ended = true;
        }
    }
}

// Where the controllers are, from the recentred seat.
void readInputPoses() {
    if (!g.actions) return;
    for (int h = 0; h < kHands; ++h) {
        XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
        if (g.hand[h].aim &&
            XR_SUCCEEDED(pxrLocateSpace(g.hand[h].aim, g.space, g.frame.predictedDisplayTime,
                                        &loc)) &&
            (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) {
            g.in.aimBasis[h] = seatBasis(basisOf(loc.pose.orientation));
            g.in.aimPosition[h] = seatPoint({loc.pose.position.x, loc.pose.position.y, loc.pose.position.z});
            g.in.active[h] = true;
        } else {
            g.in.active[h] = false;
        }
        loc = XrSpaceLocation{XR_TYPE_SPACE_LOCATION};
        if (g.hand[h].grip &&
            XR_SUCCEEDED(pxrLocateSpace(g.hand[h].grip, g.space, g.frame.predictedDisplayTime,
                                        &loc)) &&
            (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) {
            g.in.gripBasis[h] = seatBasis(basisOf(loc.pose.orientation));
            g.in.gripPosition[h] = seatPoint({loc.pose.position.x, loc.pose.position.y, loc.pose.position.z});
        }
    }
}

void readInput() {
    if (!g.actions) return;
    XrActiveActionSet active{g.actions, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    if (XR_FAILED(pxrSyncActions(g.session, &sync))) return;

    for (int h = 0; h < kHands; ++h) {
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.subactionPath = g.handPath[h];

        XrActionStateFloat f{XR_TYPE_ACTION_STATE_FLOAT};
        get.action = g.aSqueeze;
        g.in.squeeze[h] =
            (XR_SUCCEEDED(pxrGetActionStateFloat(g.session, &get, &f)) && f.isActive)
                ? f.currentState : 0.0f;
        f = XrActionStateFloat{XR_TYPE_ACTION_STATE_FLOAT};
        get.action = g.aTrigger;
        g.in.trigger[h] =
            (XR_SUCCEEDED(pxrGetActionStateFloat(g.session, &get, &f)) && f.isActive)
                ? f.currentState : 0.0f;

        XrActionStateVector2f v{XR_TYPE_ACTION_STATE_VECTOR2F};
        get.action = g.aStick;
        if (XR_SUCCEEDED(pxrGetActionStateVector2f(g.session, &get, &v)) && v.isActive) {
            g.in.stickX[h] = v.currentState.x;
            g.in.stickY[h] = v.currentState.y;
        } else {
            g.in.stickX[h] = g.in.stickY[h] = 0.0f;
        }

        auto readBool = [&](XrAction action) {
            XrActionStateBoolean b{XR_TYPE_ACTION_STATE_BOOLEAN};
            get.action = action;
            return XR_SUCCEEDED(pxrGetActionStateBoolean(g.session, &get, &b)) && b.isActive &&
                   b.currentState;
        };
        g.in.stickClick[h] = readBool(g.aStickClick);
        g.in.lower[h] = readBool(g.aLower);
        g.in.upper[h] = readBool(g.aUpper);

        g.in.lowerEdge[h] = g.in.lower[h] && !g.prevLower[h];
        g.in.upperEdge[h] = g.in.upper[h] && !g.prevUpper[h];
        g.in.stickClickEdge[h] = g.in.stickClick[h] && !g.prevClick[h];
        g.prevLower[h] = g.in.lower[h];
        g.prevUpper[h] = g.in.upper[h];
        g.prevClick[h] = g.in.stickClick[h];
    }
    readInputPoses();
}

// The size an eye is drawn at: the runtime's recommendation times the render scale, within what the runtime allows.
void drawSize(std::uint32_t i, float scale, int& w, int& h) {
    const XrViewConfigurationView& c = g.config[i];
    w = static_cast<int>(static_cast<float>(c.recommendedImageRectWidth) * scale + 0.5f);
    h = static_cast<int>(static_cast<float>(c.recommendedImageRectHeight) * scale + 0.5f);
    const int maxW = static_cast<int>(c.maxImageRectWidth >= c.recommendedImageRectWidth ? c.maxImageRectWidth : c.recommendedImageRectWidth * 3 / 2);
    const int maxH = static_cast<int>(c.maxImageRectHeight >= c.recommendedImageRectHeight ? c.maxImageRectHeight : c.recommendedImageRectHeight * 3 / 2);
    w = w < 1 ? 1 : (w > maxW ? maxW : w);
    h = h < 1 ? 1 : (h > maxH ? maxH : h);
}

void destroyChain(std::uint32_t i) {
    if (g.chain[i]) pxrDestroySwapchain(g.chain[i]);
    g.chain[i] = XR_NULL_HANDLE;
    delete[] g.images[i];
    g.images[i] = nullptr;
    if (g.depth[i]) glDeleteRenderbuffers(1, &g.depth[i]);
    g.depth[i] = 0;
}

// An eye's swapchain, exactly as large as what is drawn into it, and the depth buffer to go with it. Always drawn and submitted
// whole: a part of a larger image is addressed from its top by some runtimes and from its bottom by others, and the picture then
// lies off to one side of the view.
bool makeChain(std::uint32_t i, int w, int h) {
    XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    sc.format = g.format;
    sc.sampleCount = 1;
    sc.width = static_cast<std::uint32_t>(w);
    sc.height = static_cast<std::uint32_t>(h);
    sc.faceCount = 1;
    sc.arraySize = 1;
    sc.mipCount = 1;
    if (!ok(pxrCreateSwapchain(g.session, &sc, &g.chain[i]), "xrCreateSwapchain")) return false;
    std::uint32_t imageCount = 0;
    pxrEnumerateSwapchainImages(g.chain[i], 0, &imageCount, nullptr);
    g.images[i] = new XrSwapchainImageOpenGLKHR[imageCount];
    for (std::uint32_t j = 0; j < imageCount; ++j) {
        g.images[i][j] = XrSwapchainImageOpenGLKHR{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR};
    }
    pxrEnumerateSwapchainImages(g.chain[i], imageCount, &imageCount, reinterpret_cast<XrSwapchainImageBaseHeader*>(g.images[i]));
    g.imageCount[i] = imageCount;
    g.views[i].width = g.views[i].renderWidth = w;
    g.views[i].height = g.views[i].renderHeight = h;
    // A depth buffer of our own: the runtime only hands over colour.
    glGenRenderbuffers(1, &g.depth[i]);
    glBindRenderbuffer(GL_RENDERBUFFER, g.depth[i]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    return true;
}

}  // namespace

// ------------------------------------------------------------- presence --

bool present() {
    std::string manifest;
    if (!activeRuntimeManifest(manifest)) return false;
    std::string lib;
    if (!libraryPathFromManifest(manifest.c_str(), lib)) return false;
    return fileExists(lib.c_str());
}

// ------------------------------------------------------------- start-up --

bool init(const char* name) {
    g = State{};
    g.renderScale = 1.0f;
    if (!loadRuntime()) return false;

    const char* extensions[] = {XR_KHR_OPENGL_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo create{XR_TYPE_INSTANCE_CREATE_INFO};
    std::snprintf(create.applicationInfo.applicationName,
                  sizeof create.applicationInfo.applicationName, "%s", name);
    create.applicationInfo.applicationVersion = 1;
    std::snprintf(create.applicationInfo.engineName, sizeof create.applicationInfo.engineName,
                  "TheSmallIsland");
    create.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    create.enabledExtensionCount = 1;
    create.enabledExtensionNames = extensions;

    // Creating the instance is the one call that comes straight off the
    // runtime, before there is an instance to look functions up against.
    PFN_xrCreateInstance createInstance = nullptr;
    if (XR_FAILED(pxrGetInstanceProcAddr(XR_NULL_HANDLE, "xrCreateInstance",
                                         reinterpret_cast<PFN_xrVoidFunction*>(&createInstance))) ||
        !createInstance) {
        logMessage("vr: the runtime will not give xrCreateInstance");
        return false;
    }
    if (XR_FAILED(createInstance(&create, &g.instance))) {
        logMessage("vr: xrCreateInstance failed");
        return false;
    }
    if (!loadFunctions(g.instance)) {
        shutdown();
        return false;
    }

    XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(pxrGetInstanceProperties(g.instance, &props))) {
        logMessage("vr: %s %u.%u.%u", props.runtimeName,
                   static_cast<unsigned>(XR_VERSION_MAJOR(props.runtimeVersion)),
                   static_cast<unsigned>(XR_VERSION_MINOR(props.runtimeVersion)),
                   static_cast<unsigned>(XR_VERSION_PATCH(props.runtimeVersion)));
    }

    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (XR_FAILED(pxrGetSystem(g.instance, &systemInfo, &g.system))) {
        logMessage("vr: no headset");
        shutdown();
        return false;
    }
    XrSystemProperties sysProps{XR_TYPE_SYSTEM_PROPERTIES};
    if (XR_SUCCEEDED(pxrGetSystemProperties(g.instance, g.system, &sysProps))) {
        logMessage("vr: headset %s", sysProps.systemName);
    }

    // The runtime insists on being asked what GL it needs before a session.
    if (pxrGetOpenGLGraphicsRequirementsKHR) {
        XrGraphicsRequirementsOpenGLKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
        pxrGetOpenGLGraphicsRequirementsKHR(g.instance, g.system, &req);
    }

    std::uint32_t count = 0;
    pxrEnumerateViewConfigurationViews(g.instance, g.system,
                                       XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count,
                                       nullptr);
    if (count > kMaxViews) count = kMaxViews;
    for (std::uint32_t i = 0; i < count; ++i) {
        g.config[i].type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
    }
    pxrEnumerateViewConfigurationViews(g.instance, g.system,
                                       XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, count, &count,
                                       g.config);
    g.viewCount = count;
    if (!count) {
        logMessage("vr: no stereo views");
        shutdown();
        return false;
    }

    // ---- the graphics binding ------------------------------------------
#ifdef _WIN32
    XrGraphicsBindingOpenGLWin32KHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    binding.hDC = wglGetCurrentDC();
    binding.hGLRC = wglGetCurrentContext();
    if (!binding.hDC || !binding.hGLRC) {
        logMessage("vr: no current GL context");
        shutdown();
        return false;
    }
#else
    // GLX is reached through libGL rather than linked, so a build on a
    // machine without the development headers for it still works and a
    // Wayland-only session simply reports no headset.
    void* glLib = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!glLib) glLib = dlopen("libGL.so", RTLD_NOW | RTLD_LOCAL);
    if (!glLib) {
        logMessage("vr: libGL is not available, so there is no GLX binding to offer");
        shutdown();
        return false;
    }
    using PFNGetCurrentDisplay = Display* (*)();
    using PFNGetCurrentDrawable = GLXDrawable (*)();
    using PFNGetCurrentContext = GLXContext (*)();
    using PFNQueryDrawable = void (*)(Display*, GLXDrawable, int, unsigned int*);
    using PFNChooseFBConfig = GLXFBConfig* (*)(Display*, int, const int*, int*);
    using PFNGetFBConfigAttrib = int (*)(Display*, GLXFBConfig, int, int*);
    auto getDisplay = reinterpret_cast<PFNGetCurrentDisplay>(dlsym(glLib, "glXGetCurrentDisplay"));
    auto getDrawable =
        reinterpret_cast<PFNGetCurrentDrawable>(dlsym(glLib, "glXGetCurrentDrawable"));
    auto getContext = reinterpret_cast<PFNGetCurrentContext>(dlsym(glLib, "glXGetCurrentContext"));
    auto queryDrawable = reinterpret_cast<PFNQueryDrawable>(dlsym(glLib, "glXQueryDrawable"));
    auto chooseFBConfig = reinterpret_cast<PFNChooseFBConfig>(dlsym(glLib, "glXChooseFBConfig"));
    auto getFBAttrib = reinterpret_cast<PFNGetFBConfigAttrib>(dlsym(glLib, "glXGetFBConfigAttrib"));
    if (!getDisplay || !getDrawable || !getContext) {
        logMessage("vr: the GLX entry points are missing");
        dlclose(glLib);
        shutdown();
        return false;
    }
    XrGraphicsBindingOpenGLXlibKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR};
    binding.xDisplay = getDisplay();
    binding.glxDrawable = getDrawable();
    binding.glxContext = getContext();
    if (!binding.xDisplay || !binding.glxDrawable || !binding.glxContext) {
        logMessage("vr: no current GLX context (a Wayland session has none)");
        dlclose(glLib);
        shutdown();
        return false;
    }
    // The runtime also wants the framebuffer configuration the drawable
    // was made with. Both of these are best-effort: a runtime that does
    // not need them ignores them, and one that does will say so.
    binding.visualid = 0;
    binding.glxFBConfig = nullptr;
    if (queryDrawable && chooseFBConfig && getFBAttrib) {
        unsigned int fbConfigId = 0;
        queryDrawable(binding.xDisplay, binding.glxDrawable, GLX_FBCONFIG_ID, &fbConfigId);
        if (fbConfigId != 0) {
            const int attribs[] = {GLX_FBCONFIG_ID, static_cast<int>(fbConfigId), None};
            int found = 0;
            GLXFBConfig* configs =
                chooseFBConfig(binding.xDisplay, DefaultScreen(binding.xDisplay), attribs, &found);
            if (configs && found > 0) {
                binding.glxFBConfig = configs[0];
                int visual = 0;
                if (getFBAttrib(binding.xDisplay, configs[0], GLX_VISUAL_ID, &visual) == 0) {
                    binding.visualid = static_cast<std::uint32_t>(visual);
                }
                XFree(configs);
            }
        }
    }
    dlclose(glLib);   // the symbols stay valid: SDL holds its own reference
#endif

    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.next = &binding;
    sessionInfo.systemId = g.system;
    if (XR_FAILED(pxrCreateSession(g.instance, &sessionInfo, &g.session))) {
        logMessage("vr: xrCreateSession failed");
        shutdown();
        return false;
    }

    // A seated flight wants a space whose origin is where the player's
    // head is, not where the floor is: the viewer is in a cockpit seat,
    // not standing. LOCAL is that; STAGE is the fallback.
    XrReferenceSpaceCreateInfo refSpace{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    refSpace.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    refSpace.poseInReferenceSpace.orientation.w = 1.0f;
    if (XR_FAILED(pxrCreateReferenceSpace(g.session, &refSpace, &g.space))) {
        refSpace.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
        if (!ok(pxrCreateReferenceSpace(g.session, &refSpace, &g.space),
                "xrCreateReferenceSpace")) {
            shutdown();
            return false;
        }
    }

    // The colour format, from the runtime's own list in its order of
    // preference. sRGB first: the composite pass writes encoded colour.
    std::uint32_t formatCount = 0;
    pxrEnumerateSwapchainFormats(g.session, 0, &formatCount, nullptr);
    std::vector<std::int64_t> formats(formatCount ? formatCount : 1, 0);
    pxrEnumerateSwapchainFormats(g.session, formatCount, &formatCount, formats.data());
    std::int64_t want = 0;
    for (std::uint32_t i = 0; i < formatCount && !want; ++i) {
        if (formats[i] == 0x8C43) want = formats[i];   // GL_SRGB8_ALPHA8
    }
    for (std::uint32_t i = 0; i < formatCount && !want; ++i) {
        if (formats[i] == 0x8058) want = formats[i];   // GL_RGBA8
    }
    if (!want && formatCount) want = formats[0];

    g.format = want;
    for (std::uint32_t i = 0; i < g.viewCount; ++i) {
        int w = 0, h = 0;
        drawSize(i, g.renderScale, w, h);
        if (!makeChain(i, w, h)) {
            shutdown();
            return false;
        }
        glGenFramebuffers(1, &g.framebuffer[i]);   // (one an eye: this frame's image is attached to it)
    }
    logMessage("vr: %u views, %dx%d each", g.viewCount, g.views[0].width, g.views[0].height);

    std::uint32_t blendCount = 0;
    pxrEnumerateEnvironmentBlendModes(g.instance, g.system,
                                      XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &blendCount,
                                      nullptr);
    if (blendCount) {
        std::vector<XrEnvironmentBlendMode> modes(blendCount);
        pxrEnumerateEnvironmentBlendModes(g.instance, g.system,
                                          XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, blendCount,
                                          &blendCount, modes.data());
        g.blend = modes[0];
    }
    if (!setupInput()) logMessage("vr: no controller input");
    for (int i = 0; i < kMaxViews; ++i) g.xrViews[i].type = XR_TYPE_VIEW;
    return true;
}

void shutdown() {
    for (std::uint32_t i = 0; i < g.viewCount; ++i) {
        destroyChain(i);
        if (g.framebuffer[i]) glDeleteFramebuffers(1, &g.framebuffer[i]);
    }
    for (int h = 0; h < kHands; ++h) {
        if (g.hand[h].aim) pxrDestroySpace(g.hand[h].aim);
        if (g.hand[h].grip) pxrDestroySpace(g.hand[h].grip);
    }
    if (g.actions) pxrDestroyActionSet(g.actions);
    if (g.space) pxrDestroySpace(g.space);
    if (g.session) pxrDestroySession(g.session);
    if (g.instance) pxrDestroyInstance(g.instance);
    void* lib = g.library;
    g = State{};
    unloadLibrary(lib);
}

bool running() { return g.session != XR_NULL_HANDLE; }
bool ended() { return g.ended; }
int viewCount() { return static_cast<int>(g.viewCount); }
const View* view(int index) {
    return (index >= 0 && static_cast<std::uint32_t>(index) < g.viewCount) ? &g.views[index]
                                                                           : nullptr;
}
bool shouldRender() { return g.render; }
void setRenderScale(float scale) { g.renderScale = clampf(scale, 0.5f, 1.5f); }
float displayRate() {
    const double ns = static_cast<double>(g.frame.predictedDisplayPeriod);
    return ns > 1.0e6 ? static_cast<float>(1.0e9 / ns) : 72.0f;
}
std::int64_t displayTimeNs() { return static_cast<std::int64_t>(g.frame.predictedDisplayTime); }
const Input& input() { return g.in; }

// --------------------------------------------------------------- a frame --

void recenter() { g.recentrePending = true; }

namespace {
double gTWait = 0.0, gTLocate = 0.0, gTImage = 0.0, gTEnd = 0.0;
double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

void timings(float out[5]) {
    out[0] = static_cast<float>(gTWait);
    out[1] = static_cast<float>(gTLocate);
    out[2] = static_cast<float>(gTImage);
    out[3] = static_cast<float>(gTEnd);
    out[4] = static_cast<float>(static_cast<double>(g.frame.predictedDisplayPeriod) * 1.0e-6);
    gTWait = gTLocate = gTImage = gTEnd = 0.0;
}

bool beginFrame() {
    if (!g.session) return false;
    if (g.frameBegun) endFrame();   // (a frame begun and not ended - a loading screen inside one - is closed first)
    pollEvents();
    g.render = false;
    if (!g.sessionRunning) return false;

    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    g.frame.type = XR_TYPE_FRAME_STATE;
    const double tw0 = nowMs();
    if (XR_FAILED(pxrWaitFrame(g.session, &wait, &g.frame))) return false;
    gTWait += nowMs() - tw0;
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    if (XR_FAILED(pxrBeginFrame(g.session, &begin))) return false;
    g.frameBegun = true;
    readInput();
    if (!g.frame.shouldRender) return true;   // keep simulating, draw nothing

    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
    locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locate.displayTime = g.frame.predictedDisplayTime;
    locate.space = g.space;
    XrViewState viewState{XR_TYPE_VIEW_STATE};
    std::uint32_t located = 0;
    const double tl0 = nowMs();
    if (XR_FAILED(pxrLocateViews(g.session, &locate, &viewState, g.viewCount, &located,
                                 g.xrViews))) {
        return true;
    }
    gTLocate += nowMs() - tl0;
    if (!(viewState.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) return true;

    if (g.recentrePending && located > 0 && (viewState.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT)) {
        // The head: between the eyes, facing as the first eye does, level.
        Vec3 head{0.0f, 0.0f, 0.0f};
        for (std::uint32_t i = 0; i < located && i < g.viewCount; ++i)
            head = head + Vec3{g.xrViews[i].pose.position.x, g.xrViews[i].pose.position.y, g.xrViews[i].pose.position.z};
        head = head * (1.0f / static_cast<float>(located < g.viewCount ? located : g.viewCount));
        const Basis eye = basisOf(g.xrViews[0].pose.orientation);
        Vec3 fwd{-eye.z.x, 0.0f, -eye.z.z};
        if (length(fwd) < 0.2f) fwd = {eye.y.x * (eye.z.y > 0.0f ? 1.0f : -1.0f), 0.0f, eye.y.z * (eye.z.y > 0.0f ? 1.0f : -1.0f)};   // (looking straight up or down)
        if (length(fwd) > 1.0e-3f) {
            fwd = normalize(fwd);
            g.origin = head;
            g.originCos = -fwd.z;
            g.originSin = fwd.x;
            if (g.sessionState == XR_SESSION_STATE_FOCUSED) {
                g.recentrePending = false;
                logMessage("vr: recentred at %.2f %.2f %.2f, heading %.0f deg", static_cast<double>(head.x), static_cast<double>(head.y),
                           static_cast<double>(head.z), static_cast<double>(std::atan2(fwd.x, -fwd.z) * 57.29578f));
            }
        }
        // The controllers were read before the new seat was known: read again.
        readInputPoses();
    }

    for (std::uint32_t i = 0; i < located && i < g.viewCount; ++i) {
        // A new render scale: the eye's images made anew at that size.
        int wantW = 0, wantH = 0;
        drawSize(i, g.renderScale, wantW, wantH);
        if (!g.chain[i] || wantW != g.views[i].width || wantH != g.views[i].height) {
            destroyChain(i);
            if (!makeChain(i, wantW, wantH)) return true;
            logMessage("vr: eye %u drawn at %dx%d", i, wantW, wantH);
        }
        XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        std::uint32_t index = 0;
        if (XR_FAILED(pxrAcquireSwapchainImage(g.chain[i], &acquire, &index))) return true;
        XrSwapchainImageWaitInfo waitImage{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        waitImage.timeout = XR_INFINITE_DURATION;
        const double ti0 = nowMs();
        if (XR_FAILED(pxrWaitSwapchainImage(g.chain[i], &waitImage))) return true;
        gTImage += nowMs() - ti0;

        View& v = g.views[i];
        v.texture = g.images[i][index].image;
        v.basis = seatBasis(basisOf(g.xrViews[i].pose.orientation));
        v.position = seatPoint({g.xrViews[i].pose.position.x, g.xrViews[i].pose.position.y, g.xrViews[i].pose.position.z});
        v.tanLeft = std::tan(g.xrViews[i].fov.angleLeft);
        v.tanRight = std::tan(g.xrViews[i].fov.angleRight);
        v.tanDown = std::tan(g.xrViews[i].fov.angleDown);
        v.tanUp = std::tan(g.xrViews[i].fov.angleUp);
        // Attach this frame's image to our own framebuffer, with its depth buffer.
        glBindFramebuffer(GL_FRAMEBUFFER, g.framebuffer[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, v.texture, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, g.depth[i]);
        v.framebuffer = g.framebuffer[i];

        g.projection[i] = XrCompositionLayerProjectionView{
            XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        g.projection[i].pose = g.xrViews[i].pose;
        g.projection[i].fov = g.xrViews[i].fov;
        g.projection[i].subImage.swapchain = g.chain[i];
        g.projection[i].subImage.imageRect.extent.width = v.renderWidth;
        g.projection[i].subImage.imageRect.extent.height = v.renderHeight;
        // The whole image: where its origin lies does not matter.
        g.projection[i].subImage.imageRect.offset.x = 0;
        g.projection[i].subImage.imageRect.offset.y = 0;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g.render = true;
    return true;
}

void endFrame() {
    if (!g.session || !g.frameBegun) return;
    if (g.render) {
        // The eyes' drawing is sent to the GPU before the images are handed back: otherwise it can wait in the driver until its buffer fills.
        static const bool noFlush = std::getenv("MC_NO_VR_FLUSH") != nullptr;   // (development)
        if (!noFlush) glFlush();
        for (std::uint32_t i = 0; i < g.viewCount; ++i) {
            XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            pxrReleaseSwapchainImage(g.chain[i], &release);
        }
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = g.space;
    layer.viewCount = g.viewCount;
    layer.views = g.projection;
    const XrCompositionLayerBaseHeader* layers[1] = {
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer)};
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = g.frame.predictedDisplayTime;
    end.environmentBlendMode = g.blend;
    end.layerCount = g.render ? 1 : 0;
    end.layers = g.render ? layers : nullptr;
    const double te0 = nowMs();
    pxrEndFrame(g.session, &end);
    gTEnd += nowMs() - te0;
    g.frameBegun = false;
    g.render = false;
}

}  // namespace mc::vr
