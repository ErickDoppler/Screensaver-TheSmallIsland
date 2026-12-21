#pragma once

// A frame profiler that writes to a log in LOGS
// (MegaCities-profile.log): every two seconds, the average and worst time
// each section of the frame took, and the counts that explain them - how
// many vehicles at each level of detail, how many instances, how many draw
// calls, what the GPU took.
//
// Sections are timed with a scope (prof::Scope); they may run on any
// thread (the simulation runs on a worker), so the totals are atomic.
//
// Built in only with MC_PROFILER (CMake -DMC_PROFILER=ON). Without it every
// call below is an empty inline function and compiles to nothing; only
// nowMicros and openIn, which the rest of the program uses for itself,
// remain.

#ifndef MC_PROFILER
#define MC_PROFILER 0
#endif

#include <cstdint>
#include <cstdio>

#include "core/paths.hpp"

namespace mc::prof {

enum Section {
    kFrame = 0,        // the whole frame, swap to swap
    kSimulate,         // the world's step (on a worker when there are enough)
    kTraffic,          // the traffic's update inside it
    kWaitSimulation,   // the main thread waiting for that worker
    kBeginFrame,       // culling, gathering the instances, uploading them
    kCollectTraffic,   // the traffic's share of the gathering
    kHud,              // building the HUD
    kRender,           // drawing the desktop view
    kVsyncWait,        // waiting for the last frame's fence
    kSwap,             // the swap
    kElite,            // inside simulate: the elite district's life
    kEvents,           // inside simulate: the incidents and their units
    kFires,            // inside simulate: the fire simulation
    kCityRest,         // inside simulate: the rest of the city's tick
    kGatherCity,       // inside begin-frame: gathering the city's instances (City::collectVisible)
    kGatherFeed,       // inside begin-frame: the camera screen's own gather and upload
    kUploadMasses,     // inside begin-frame: splitting the holograms and glass and uploading the instances
    kInputMenu,        // the events, the narrator and the menu
    kPreCity,          // the camera, the autopilot, the pads: everything before the city's own update
    kCityUpdate,       // City::update on the main thread (chunks, budget)
    kStatusStep,       // the radiation, updateStatus
    kStashStep,        // stashplay::step: the stashes, the quests, the markets, the agents
    kTerminalStep,     // terminalplay::update
    kCockpitAudio,     // cockpitaudio::update
    kStashDraw,        // inside begin-frame: stashplay::draw (the stashes, quests, agents drawn)
    kRestOfFrame,      // after begin-frame to the swap, not otherwise timed
    kCameraUpdate,     // inside pre-city: Camera::update (the flight, the collisions, the supports)
    kCameraAvoid,      // inside it: the autopilot's avoidance
    kCameraSettle,     // inside it: settling on supports
    kCameraRest,       // inside it: the rest
    kCamPilot,         // inside it: the hand or the autopilot
    kCamCollide,       // inside it: resolveCollisions
    kCamRig,           // inside it: updateRig
    kBeginPre,         // inside begin-frame: Renderer::beginFrame before the camera screen
    kUploadAll,        // inside begin-frame: uploadInstances (the main view's masses to the GPU)
    kDisplaysCpu,      // inside begin-frame: renderDisplays (the cockpit screens, issued)
    kMergePost,        // inside begin-frame: the smoke, the soot, the extra masses after the gather
    kPhysicsStep,      // inside camera-update: the rigid-body world's step (physics::World::step)
    kSyncMovers,       // inside simulate: City::syncMovers (the vehicles' bodies, their controllers' targets)
    kMoversTraffic,    // inside it: the traffic's bodies (with their perception)
    kMoversApart,      // inside it: the vehicles among themselves (time to closest approach)
    kMoversUnits,      // inside it: the incidents' units and the elite craft
    kMoversLots,       // inside it: the lots' parked vehicles
    kMoversGone,       // inside it: the bodies of what went out of reach, removed
    kMoversContacts,   // inside it: what met this frame
    kGatherFixed,      // inside gather-city: the wall, the landmarks, the districts (the always resident)
    kGatherChunks,     // inside gather-city: the streamed chunks (copying their masses)
    kGatherSky,        // inside gather-city: the skyline cells
    kGatherJoin,       // inside gather-city: waiting for the moving parts' jobs
    kGatherMerge,      // inside gather-city: merging the moving parts into the set
    kSectionCount
};

enum Counter {
    kVehiclesFull = 0,   // built in full
    kVehiclesMid,        // half mesh
    kVehiclesFar,        // quarter mesh
    kVehiclesComing,     // coming in from their light
    kVehiclesDots,       // lights alone
    kFarLights,          // the far swarm's lights drawn
    kInstances,          // mass instances drawn
    kDrawCalls,
    kChunks,
    kGpuMicros,          // the GPU's time for the frame, microseconds
    kSmokePuffs,         // smoke, flame and haze puffs drawn
    kSmokeTrails,        // smoke trails held
    kHolograms,          // holograms drawn as light (Renderer::drawHolograms)
    kGpuWorldMasses,     // the GPU's microseconds in the pass: the masses
    kGpuWorldGround,     // the ground, the wall, the streets
    kGpuWorldSky,        // the sky, the glass, the holograms
    kGpuLights,          // coolant, embers, light sprites
    kGpuCabinRain,       // the own cabin, rain, smoke
    kGpuGhostSun,        // ghosting and the sun's rays
    kGpuCockpit,         // the near world and the cockpit
    kGpuBloom,           // the bloom
    kGpuComposite,       // the composite (tone, post)
    kGpuHud,             // the HUD
    kGpuFeed,            // the camera screen's own picture of the city (renderFeed)
    kGpuDisplays,        // the cockpit's other screens (renderDisplays)
    kCounterCount
};

// Microseconds since an arbitrary start.
std::int64_t nowMicros();

// A file in one of the game's folders (core/paths), opened with `mode`;
// null if it cannot be. Opened for writing, the folder is made if it is
// not there.
std::FILE* openIn(paths::Folder folder, const char* name, const char* mode);

#if MC_PROFILER
void add(Section s, std::int64_t micros);
void count(Counter c, std::int64_t n);
void setCount(Counter c, std::int64_t n);   // a value for the frame rather than a tally
// A line of its own in the log, now (printf-style): the landing
// diagnostics, and anything else worth a timestamp.
void note(const char* fmt, ...);

// Ends a frame: once every two seconds, writes the averages out.
void frameEnd();

struct Scope {
    Section section;
    std::int64_t start;
    explicit Scope(Section s) : section(s), start(nowMicros()) {}
    ~Scope() { add(section, nowMicros() - start); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
#else
inline void add(Section, std::int64_t) {}
inline void count(Counter, std::int64_t) {}
inline void setCount(Counter, std::int64_t) {}
inline void note(const char*, ...) {}
inline void frameEnd() {}
struct Scope {
    explicit Scope(Section) {}
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
#endif

}  // namespace mc::prof
