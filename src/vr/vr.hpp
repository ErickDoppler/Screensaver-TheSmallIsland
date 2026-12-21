// The headset, through OpenXR.
//
// No loader library is linked or shipped. The active runtime is found the
// way the loader finds it - the registry on Windows, active_runtime.json
// under XDG on Linux - its own library is loaded, and every entry point
// comes from that. The screensaver stays a single file with nothing beside
// it, and a machine with no runtime simply reports no headset.
//
// What is given up is the loader's API layers (validation, a runtime's own
// overlays). Nothing a screensaver needs.
//
// The world is drawn once per eye into the runtime's own images.
#pragma once

#include "core/mathx.hpp"
#include "gfx/gl.hpp"

namespace mc::vr {

inline constexpr int kHands = 2;   // 0 left, 1 right

// One eye, for this frame.
struct View {
    // The runtime's frustum, as the tangents of its four half-angles. An
    // eye looks off to one side of its own screen, so these are not
    // symmetric and a plain perspective matrix will not do.
    float tanLeft = -1.0f, tanRight = 1.0f, tanDown = -1.0f, tanUp = 1.0f;
    Basis basis;      // where this eye looks, in the play space
    Vec3 position;    // where this eye is, metres from the play-space origin
    int width = 0, height = 0;          // the swapchain image's own size
    int renderWidth = 0, renderHeight = 0;  // how much of it to draw into
    GLuint texture = 0;                 // the runtime's image for this frame
    GLuint framebuffer = 0;             // ours, with that image attached
};

// What the controllers are doing. The edge flags are true on the frame a
// button goes down, so a caller need not remember the last one.
struct Input {
    bool active[kHands] = {false, false};
    Basis aimBasis[kHands];
    Vec3 aimPosition[kHands];
    Basis gripBasis[kHands];
    Vec3 gripPosition[kHands];
    float squeeze[kHands] = {0.0f, 0.0f};
    float trigger[kHands] = {0.0f, 0.0f};
    float stickX[kHands] = {0.0f, 0.0f};
    float stickY[kHands] = {0.0f, 0.0f};
    bool stickClick[kHands] = {false, false};
    bool stickClickEdge[kHands] = {false, false};
    bool lower[kHands] = {false, false};       // A on the right, X on the left
    bool lowerEdge[kHands] = {false, false};
    bool upper[kHands] = {false, false};       // B on the right, Y on the left
    bool upperEdge[kHands] = {false, false};
};

// Is there a runtime with a headset on this machine? Cheap, and safe to
// call before a GL context exists.
bool present();

// Starts a session on the current GL context. False if it could not, with
// the reason in the log.
// `name` is what the headset shows as running.
bool init(const char* name = "Mega Cities - The Jar");
void shutdown();
bool ended();     // the runtime is done with us (quit from the headset, or it went away): shut down
bool running();   // a session is up and drawing

// The size drawn, 0.5 to 1.5 of the resolution the runtime recommends per eye, applied to the next frame's views.
void setRenderScale(float scale);
// The headset's refresh rate, as the runtime last gave it.
float displayRate();
// When this frame will be on the headset's screens, in nanoseconds (the runtime's own clock): what the world should be as of, and what the poses are for.
std::int64_t displayTimeNs();

// Waits for the runtime's cadence and takes this frame's poses. False when
// the runtime says not to draw - the headset is off, the session is idle.
// The caller should keep simulating either way.
bool beginFrame();
bool shouldRender();
int viewCount();
const View* view(int index);   // valid between begin and end
void endFrame();
// (development) The milliseconds spent inside the runtime's calls since the last call: the wait for its frame, the locating of the views, the wait for the
// swapchain images, the ending of the frame; and its predicted frame period.
void timings(float out[5]);

const Input& input();

// Makes where the head is now, and the way it faces (level), the seat's own: every pose given out afterwards - the views' and the
// controllers' - is measured from there, with straight ahead the vehicle's nose. Done by itself when the session is first worn and
// whenever the runtime moves its own origin; applied at the next frame with a tracked head.
void recenter();

}  // namespace mc::vr
