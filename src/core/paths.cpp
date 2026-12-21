#include "core/paths.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace mc::paths {
namespace {

const char* const kNames[kFolderCount] = {"",           "DATA/",       "DATA/SOUND/", "DATA/PACK/", "DATA/VIDEOS/",
                                          "DATA/RADIO/", "DATA/MODS/", "SAVES/",      "LOGS/",       "SCREENSHOTS/",
                                          "DATA/BIN/StoryBuilder/", "DATA/BIN/StoryBuilder/AI/", "DATA/RADIO/MP3/", "DATA/CACHE/shaders/"};

bool endsWithNoCase(const std::string& s, const char* tail) {
    const std::size_t n = std::strlen(tail);
    if (s.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[s.size() - n + i])) !=
            std::tolower(static_cast<unsigned char>(tail[i]))) {
            return false;
        }
    }
    return true;
}

const std::string& root() {
    static const std::string r = [] {
        const char* base = SDL_GetBasePath();   // owned by SDL, with its separator
        std::string s = base ? base : "./";
        for (char& c : s) {
            if (c == 0x5C) c = '/';
        }
        if (!s.empty() && s.back() != '/') s += '/';
        // A helper in DATA/BIN keeps to the program's folder, three up.
        static const char tail[] = "DATA/BIN/StoryBuilder/";
        static const char studioTail[] = "DATA/BIN/Sample-Studio/";   // and so does the sample studio
        if (endsWithNoCase(s, tail)) s.resize(s.size() - (sizeof tail - 1));
        else if (endsWithNoCase(s, studioTail)) s.resize(s.size() - (sizeof studioTail - 1));
        return s;
    }();
    return r;
}

struct Lister {
    std::string base;      // the folder walked, with its separator
    std::string prefix;    // where in it this level is, relative
    const char* extension;
    bool recurse;
    std::vector<std::string>* out;
};

SDL_EnumerationResult SDLCALL onEntry(void* user, const char* dirname, const char* fname) {
    auto* l = static_cast<Lister*>(user);
    std::string full = std::string(dirname) + fname;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(full.c_str(), &info)) return SDL_ENUM_CONTINUE;
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        if (l->recurse) {
            Lister inner = *l;
            inner.prefix = l->prefix + fname + "/";
            SDL_EnumerateDirectory(full.c_str(), onEntry, &inner);
        }
    } else if (info.type == SDL_PATHTYPE_FILE) {
        std::string name = l->prefix + fname;
        if (!l->extension || !l->extension[0] || endsWithNoCase(name, l->extension)) l->out->push_back(name);
    }
    return SDL_ENUM_CONTINUE;
}

}  // namespace

const std::string& folder(Folder f) {
    static std::string table[kFolderCount];
    static bool filled = false;
    if (!filled) {
        for (int i = 0; i < kFolderCount; ++i) table[i] = root() + kNames[i];
        filled = true;
    }
    return table[(f >= 0 && f < kFolderCount) ? f : kRoot];
}

std::string file(Folder f, const char* name) { return folder(f) + name; }

bool ensure(Folder f) {
    const std::string& path = folder(f);
    SDL_PathInfo info;
    if (SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY) return true;
    return SDL_CreateDirectory(path.c_str());   // makes the parents too
}

std::vector<std::string> list(Folder f, const char* extension) {
    std::vector<std::string> out;
    Lister l{folder(f), "", extension, false, &out};
    SDL_EnumerateDirectory(folder(f).c_str(), onEntry, &l);
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> listTree(Folder f) {
    std::vector<std::string> out;
    Lister l{folder(f), "", nullptr, true, &out};
    SDL_EnumerateDirectory(folder(f).c_str(), onEntry, &l);
    std::sort(out.begin(), out.end());
    return out;
}

bool readFile(const std::string& path, std::vector<std::uint8_t>& out) {
    out.clear();
    SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
    if (!io) return false;
    const Sint64 size = SDL_GetIOSize(io);
    if (size < 0) {
        SDL_CloseIO(io);
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    const std::size_t got = size > 0 ? SDL_ReadIO(io, out.data(), out.size()) : 0;
    SDL_CloseIO(io);
    if (got != out.size()) {
        out.clear();
        return false;
    }
    return true;
}

bool writeFile(const std::string& path, const void* data, std::size_t size) {
    const std::string temp = path + ".tmp";
    SDL_IOStream* io = SDL_IOFromFile(temp.c_str(), "wb");
    if (!io) return false;
    const bool wrote = size == 0 || SDL_WriteIO(io, data, size) == size;
    const bool closed = SDL_CloseIO(io);
    if (!wrote || !closed) {
        SDL_RemovePath(temp.c_str());
        return false;
    }
    // Over the old one in one step where the system allows it; where it
    // will not rename onto an existing file, the old one goes first.
    if (!SDL_RenamePath(temp.c_str(), path.c_str())) {
        SDL_RemovePath(path.c_str());
        if (!SDL_RenamePath(temp.c_str(), path.c_str())) {
            SDL_RemovePath(temp.c_str());
            return false;
        }
    }
    return true;
}

std::int64_t modified(const std::string& path) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path.c_str(), &info) || info.type != SDL_PATHTYPE_FILE) return -1;
    return static_cast<std::int64_t>(info.modify_time / SDL_NS_PER_SECOND);
}

bool exists(const std::string& path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

bool remove(const std::string& path) { return SDL_RemovePath(path.c_str()); }

}  // namespace mc::paths
