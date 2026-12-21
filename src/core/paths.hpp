// Where the program keeps what it reads and writes, beside its executable.
//
//   <root>/                the folder the program is in
//     DATA/SOUND/          music and foley
//     DATA/PACK/           *.pak: texture packs, configs, story files
//     DATA/VIDEOS/
//     DATA/RADIO/          the player's own mp3s, a radio channel of their own
//     DATA/MODS/           loose files that override anything in a pack
//     SAVES/               the saves, and the user's config
//     DATA/RADIO/MP3/      the player's own music; DATA/RADIO/<station>/ a station's
//     SCREENSHOTS/         Print Screen
//     DATA/BIN/StoryBuilder/  the story builder, and what it needs: llama.cpp's
//                          server, sherpa-onnx (llama/, sherpa/), their models (AI/)
//     LOGS/
//
// None of it has to exist: a folder that is not there is a folder with
// nothing in it, and it runs from the executable alone - silent and
// with its own procedural textures. Only SAVES and LOGS are made, and only
// when something is written to them.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mc::paths {

enum Folder {
    kRoot = 0,
    kData,
    kSound,
    kPack,
    kVideos,
    kRadio,
    kMods,
    kSaves,
    kLogs,
    kScreenshots,   // SCREENSHOTS: Print Screen
    kBin,           // DATA/BIN/StoryBuilder: the story builder and its helper programs (llama-server, the speech)
    kAi,            // DATA/BIN/StoryBuilder/AI: their models
    kRadioMp3,      // DATA/RADIO/MP3: the player's own music
    kShaderCache,   // DATA/CACHE/shaders: the drivers' compiled shaders, kept between launches (gfx/shader)
    kFolderCount
};

// The folder, with a trailing separator.
const std::string& folder(Folder f);
// A file in a folder.
std::string file(Folder f, const char* name);
// Makes the folder (and its parents) if it is not there. False when it
// could not be made.
bool ensure(Folder f);

// The files directly in a folder whose names end in `extension` (".pak",
// case ignored; empty for all), sorted by name. Nothing when the folder is
// not there.
std::vector<std::string> list(Folder f, const char* extension);
// Every file under a folder, recursively, as paths relative to it with '/'
// separators, sorted.
std::vector<std::string> listTree(Folder f);

// The whole of a file, or false.
bool readFile(const std::string& path, std::vector<std::uint8_t>& out);
// Written whole or not at all: to a temporary beside it, then renamed over
// it, so a crash in the middle never leaves half a save.
bool writeFile(const std::string& path, const void* data, std::size_t size);
// When the file was last written, seconds since 1970; -1 when it is not there.
std::int64_t modified(const std::string& path);
bool exists(const std::string& path);
bool remove(const std::string& path);

}  // namespace mc::paths
