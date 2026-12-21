// The frame profiler (core/profiler.hpp).
#include "core/profiler.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mc::prof {

std::int64_t nowMicros() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

#if MC_PROFILER
namespace {

const char* const kSectionNames[kSectionCount] = {"frame",       "simulate",    "  traffic",   "wait-simulation",
                                                  "begin-frame", "  collect-traffic", "hud", "render",
                                                  "vsync-wait",  "swap",        "  elite",     "  events",
                                                  "  fires",     "  city-rest", "  gather-city", "  gather-feed", "  upload",
                                                  "input+menu", "pre-city", "city-update", "status-step", "stash-step", "terminal-step", "cockpit-audio", "  stash-draw", "rest-of-frame",
                                                  "  camera-update", "    cam-avoid", "    cam-settle", "    cam-rest", "    cam-pilot", "    cam-collide", "    cam-rig", "  begin-pre", "  upload-all", "  displays-cpu", "  merge-post",
                                                  "    physics-step", "  sync-movers", "    movers-traffic", "    movers-apart", "    movers-units", "    movers-lots", "    movers-gone", "    movers-contacts", "    gather-fixed", "    gather-chunks", "    gather-sky", "    gather-join", "    gather-merge"};
const char* const kCounterNames[kCounterCount] = {"vehicles-full", "vehicles-half",  "vehicles-far",
                                                  "vehicles-coming-in", "vehicles-dots", "far-lights",
                                                  "instances",     "draw-calls",     "chunks",
                                                  "gpu-ms",        "smoke-puffs",    "smoke-trails",
                                                  "holograms", "gpu-us masses", "gpu-us ground", "gpu-us sky+glass+holo", "gpu-us lights", "gpu-us cabin+rain+smoke", "gpu-us ghost+sunrays", "gpu-us cockpit", "gpu-us bloom", "gpu-us composite", "gpu-us hud", "gpu-us feed", "gpu-us displays"};

std::atomic<std::int64_t> gFrameSection[kSectionCount];
std::atomic<std::int64_t> gFrameCounter[kCounterCount];

struct Interval {
    std::int64_t start = 0;
    int frames = 0;
    std::int64_t sum[kSectionCount] = {};
    std::int64_t worst[kSectionCount] = {};
    std::int64_t counterSum[kCounterCount] = {};
    std::int64_t counterMax[kCounterCount] = {};
};
Interval gInterval;
std::FILE* gFile = nullptr;
bool gTriedOpen = false;

std::FILE* logFile() {
    if (gTriedOpen) return gFile;
    gTriedOpen = true;
    gFile = openIn(paths::kLogs, "TheSmallIsland-profile.log", "a");
    if (gFile) {
        std::time_t t = std::time(nullptr);
        char when[64];
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        std::fprintf(gFile, "\n==== Mega Cities profile, started %s ====\n", when);
        std::fprintf(gFile, "Every 2 s: per section the average and the worst frame (ms); per counter the "
                            "average and the most in a frame.\n");
        std::fflush(gFile);
    }
    return gFile;
}

}  // namespace

void add(Section s, std::int64_t micros) { gFrameSection[s].fetch_add(micros, std::memory_order_relaxed); }
void count(Counter c, std::int64_t n) { gFrameCounter[c].fetch_add(n, std::memory_order_relaxed); }
void setCount(Counter c, std::int64_t n) { gFrameCounter[c].store(n, std::memory_order_relaxed); }

void frameEnd() {
    std::int64_t now = nowMicros();
    if (gInterval.start == 0) gInterval.start = now;
    for (int s = 0; s < kSectionCount; ++s) {
        std::int64_t v = gFrameSection[s].exchange(0, std::memory_order_relaxed);
        gInterval.sum[s] += v;
        gInterval.worst[s] = std::max(gInterval.worst[s], v);
    }
    for (int c = 0; c < kCounterCount; ++c) {
        std::int64_t v = gFrameCounter[c].exchange(0, std::memory_order_relaxed);
        gInterval.counterSum[c] += v;
        gInterval.counterMax[c] = std::max(gInterval.counterMax[c], v);
    }
    ++gInterval.frames;
    if (now - gInterval.start < 2000000) return;

    if (std::FILE* f = logFile()) {
        const double frames = static_cast<double>(std::max(gInterval.frames, 1));
        const double seconds = static_cast<double>(now - gInterval.start) * 1e-6;
        std::fprintf(f, "-- %.1f s, %d frames, %.1f fps\n", seconds, gInterval.frames,
                     static_cast<double>(gInterval.frames) / std::max(seconds, 1e-3));
        for (int s = 0; s < kSectionCount; ++s) {
            std::fprintf(f, "   %-20s avg %7.2f ms   worst %7.2f ms\n", kSectionNames[s],
                         static_cast<double>(gInterval.sum[s]) / frames * 1e-3,
                         static_cast<double>(gInterval.worst[s]) * 1e-3);
        }
        for (int c = 0; c < kCounterCount; ++c) {
            double avg = static_cast<double>(gInterval.counterSum[c]) / frames;
            double most = static_cast<double>(gInterval.counterMax[c]);
            if (c == kGpuMicros) {
                avg *= 1e-3;
                most *= 1e-3;
            }
            std::fprintf(f, "   %-20s avg %9.1f     most %9.1f\n", kCounterNames[c], avg, most);
        }
        std::fflush(f);
    }
    gInterval = Interval{};
    gInterval.start = now;
}
#endif

}  // namespace mc::prof

namespace mc::prof {
#if MC_PROFILER
void note(const char* fmt, ...) {
    std::FILE* f = logFile();
    if (!f) return;
    std::va_list args;
    va_start(args, fmt);
    std::vfprintf(f, fmt, args);
    va_end(args);
    std::fputc('\n', f);
}
#endif

std::FILE* openIn(paths::Folder folder, const char* name, const char* mode) {
    if (std::strpbrk(mode, "wa") && !paths::ensure(folder)) return nullptr;
    const std::string path = paths::file(folder, name);
#ifdef _WIN32
    // The path is UTF-8 (the program's folder may be anywhere): wide for Windows.
    auto wide = [](const char* s) {
        std::wstring w(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0)), L'\0');
        if (!w.empty()) {
            MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), static_cast<int>(w.size()));
            w.pop_back();   // the terminator the count included
        }
        return w;
    };
    return _wfopen(wide(path.c_str()).c_str(), wide(mode).c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

}  // namespace mc::prof
