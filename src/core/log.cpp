#include "core/log.hpp"

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

#include "core/profiler.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mc {
namespace {
std::FILE* g_file = nullptr;
bool g_chosen = false;   // --log named a file, or the session log has been tried
std::mutex g_lock;       // messages come from the workers too

// The session's log, LOGS/TheSmallIsland.log, started afresh each run - made
// with the first message, so a run that has nothing to say leaves no folder.
void openSessionLog() {
    g_chosen = true;
    g_file = prof::openIn(paths::kLogs, "TheSmallIsland.log", "w");
    if (g_file) {
        std::time_t t = std::time(nullptr);
        char when[64];
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        std::fprintf(g_file, "Mega Cities - The Jar " MC_VERSION ", %s\n", when);
    }
}
}  // namespace

void logSetFile(const char* path) {
    std::lock_guard<std::mutex> hold(g_lock);
    if (g_file) std::fclose(g_file);
    g_file = std::fopen(path, "a");
    g_chosen = true;
}

void logMessage(const char* fmt, ...) {
    char buf[1024];
    std::va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);

    std::lock_guard<std::mutex> hold(g_lock);
#ifdef _WIN32
    // The game runs on the GUI subsystem with no console, so the debugger's
    // output stream is the only place these would otherwise be seen.
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
#endif
    std::fprintf(stderr, "island: %s\n", buf);
    if (!g_chosen) openSessionLog();
    if (g_file) {
        std::fprintf(g_file, "%s\n", buf);
        std::fflush(g_file);
    }
}

void logFlush() {
    std::lock_guard<std::mutex> hold(g_lock);
    if (g_file) std::fflush(g_file);
    std::fflush(stderr);
}

}  // namespace mc
