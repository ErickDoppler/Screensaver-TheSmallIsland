// The Small Island: a screen saver. Inside a ruined capital ship ten kilometres across, a lake, a small island with one tree, and under it a worm.
//
//   TheSmallIsland        full screen (so does /s, as Windows starts a screen saver; /c and /p, its settings and its little preview, do nothing)
//   TheSmallIsland --window 1920x1080 [--vr|--novr] [--camera 0..9] [--into seconds] [--fast] [--frames N --dump out.png] [--hidden] [--log file]
//
// F1 says what the keys are (kHelp). Left alone it is a film of ten minutes, and the worm sleeps. 1 is the rubber duck, third person: the worm wakes for it.
// 2 to 9 and 0 stand at one place each; W A S D, Space and Ctrl take the camera over from where it is. Enter gives it back to the film; half a minute with
// nothing touched, to the film as well. J: everything ten times as fast. V: in the headset. Only Esc ends it. It is one file, and writes none.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "core/log.hpp"
#include "gfx/gl.hpp"
#include "island.hpp"
#include "render/textpage.hpp"
#include "vr/vr.hpp"

using namespace mc;

namespace {

constexpr float kFast = 10.0f;   // J

// What F1 shows.
const char* const kHelp =
    "# THE SMALL ISLAND\n"
    "\n"
    "## CAMERAS\n"
    "1 - the rubber duck\n"
    "2 - high circle over the lake\n"
    "3 - along the inner shell\n"
    "4 - the works, in the headlights\n"
    "5 - round the island\n"
    "6 - the light columns\n"
    "7 - low over the lake\n"
    "8 - the storm outside\n"
    "9 - in by a great way\n"
    "0 - the sea from above\n"
    "Enter - back to the film (ten minutes)\n"
    "F - the time of day, two hours on (the app starts at noon)\n"
    "|||\n"
    "# \xC2\xA0\n"
    "\n"
    "## THE DUCK (1)\n"
    "W / S - swim / back\n"
    "A / D - steer\n"
    "Shift - four times as fast\n"
    "Mouse - look round it\n"
    "The worm wakes when it comes near the island,\n"
    "and sleeps a few minutes after.\n"
    "Untouched 30 s - it paddles by itself\n"
    "\n"
    "## FLYING\n"
    "W A S D - fly\n"
    "Space / Ctrl - up / down\n"
    "Mouse - look round\n"
    "Shift - five times faster\n"
    "Q / E - slower / faster\n"
    "\n"
    "## EVERYTHING\n"
    "Wheel - zoom\n"
    "J - ten times as fast, on and off\n"
    "V - headset on and off\n"
    "Print Screen - save the picture here, and copy it\n"
    "F1 - this page\n"
    "Esc - end\n"
    "|||\n"
    "# \xC2\xA0\n"
    "\n"
    "## IN THE HEADSET\n"
    "Left stick - fly where you look (the duck: swim)\n"
    "Right stick - turn, and up / down\n"
    "Grip - five times faster\n"
    "A / X - next / last camera\n"
    "B - back to the film\n"
    "Y - this page\n"
    "Left stick click - ten times as fast\n";
const char* const kNoHeadset =
    "# NO HEADSET\n"
    "\n"
    "Switch the headset on, connect it to this computer (Meta Quest Link, SteamVR) and press V again.\n";

GLuint makeProgram(const char* vert, const char* frag) {
    GLuint p = glCreateProgram();
    for (int k = 0; k < 2; ++k) {
        GLuint s = glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        const char* src = k ? frag : vert;
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048];
            glGetShaderInfoLog(s, sizeof log, nullptr, log);
            logMessage("island: page: %s", log);
            return 0;
        }
        glAttachShader(p, s);
    }
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok ? p : 0;
}
#ifdef _WIN32
// The picture to the clipboard, as Print Screen should have it: Windows itself can get only black from a full screen of this kind.
bool clip(int w, int h, const char* toFile) {
    const std::size_t row = static_cast<std::size_t>(w) * 4u, bytes = row * static_cast<std::size_t>(h);
    BITMAPINFOHEADER head{};
    head.biSize = sizeof head;
    head.biWidth = w;
    head.biHeight = h;   // (from the bottom up, as GL reads)
    head.biPlanes = 1;
    head.biBitCount = 32;
    head.biSizeImage = static_cast<DWORD>(bytes);
    HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, sizeof head + bytes);
    if (!block) return false;
    auto* p = static_cast<unsigned char*>(GlobalLock(block));
    std::memcpy(p, &head, sizeof head);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, p + sizeof head);
    if (toFile) {   // (development: a .bmp instead, so that nobody's clipboard is touched)
        BITMAPFILEHEADER file{0x4D42, static_cast<DWORD>(sizeof file + sizeof head + bytes), 0, 0, static_cast<DWORD>(sizeof file + sizeof head)};
        if (std::FILE* f = std::fopen(toFile, "wb")) {
            std::fwrite(&file, sizeof file, 1, f);
            std::fwrite(p, 1, sizeof head + bytes, f);
            std::fclose(f);
        }
        GlobalUnlock(block);
        GlobalFree(block);
        return true;
    }
    GlobalUnlock(block);
    bool ok = false;
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        ok = SetClipboardData(CF_DIB, block) != nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(block);
    return ok;
}
#endif

// The picture as a .png beside this program; where that folder takes no files (an installed screen saver's), in Pictures.
// (packed in its own thread: the picture goes on meanwhile)
std::thread savePicture(int w, int h) {
    std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    char when[64] = "";
    const std::time_t now = std::time(nullptr);
    std::strftime(when, sizeof when, "TheSmallIsland %Y-%m-%d %H-%M-%S", std::localtime(&now));
    return std::thread([w, h, px = std::move(px), name = std::string(when)] {
        for (const char* dir : {SDL_GetBasePath(), SDL_GetUserFolder(SDL_FOLDER_PICTURES)}) {
            if (!dir) continue;
            std::string path = std::string(dir) + name + ".png";
            for (int n = 2; SDL_GetPathInfo(path.c_str(), nullptr); ++n) path = std::string(dir) + name + " (" + std::to_string(n) + ").png";
            SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "wb");
            if (!f) continue;
            // (GL's rows run from the bottom up: packed from the last one back)
            const int packed = stbi_write_png_to_func([](void* to, void* data, int size) { SDL_WriteIO(static_cast<SDL_IOStream*>(to), data, static_cast<std::size_t>(size)); },
                                                      f, w, h, 3, px.data() + static_cast<std::size_t>(h - 1) * static_cast<std::size_t>(w) * 3, -w * 3);
            const bool ok = SDL_CloseIO(f) && packed;
            if (ok) {
                logMessage("island: picture saved as %s", path.c_str());
                return;
            }
            SDL_RemovePath(path.c_str());
        }
        logMessage("island: the picture could not be saved");
    });
}


// A page of text over the picture, and the headset's picture in the window.
class Pages {
public:
    bool start() {
        program_ = makeProgram(
            "#version 330 core\nuniform mat4 uAt;\nuniform vec4 uPart;\nout vec2 vUV;\n"
            "void main() { vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1); vUV = uPart.xy + q * uPart.zw; gl_Position = uAt * vec4(q * 2.0 - 1.0, 0.0, 1.0); }\n",
            "#version 330 core\nuniform sampler2D uPage;\nuniform int uKind;\nuniform float uShow;\nin vec2 vUV;\nout vec4 oColour;\n"
            "void main() {\n"
            "    vec4 t = texture(uPage, vUV);\n"
            "    if (uKind == 1) { oColour = vec4(t.rgb, 1.0); return; }\n"
            "    if (uKind == 2) { oColour = vec4(mix(t.rgb * 12.92, 1.055 * pow(max(t.rgb, vec3(1e-5)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, t.rgb)), 1.0); return; }\n"
            "    vec3 ink = vec3(0.86, 0.92, 0.98) * t.r + vec3(0.25, 0.92, 0.95) * t.g;\n"
            "    float a = max(t.r, t.g);\n"
            "    oColour = vec4(mix(vec3(0.008, 0.016, 0.030), ink / max(a, 0.01), a), mix(0.80, 1.0, a) * uShow);\n"
            "}\n");
        glGenVertexArrays(1, &none_);
        return program_ != 0;
    }
    // Text as a texture, its body `px` pixels high.
    void set(const char* text, int width, int px) {
        if (text == text_ && width == width_) return;
        text_ = text;
        width_ = width;
        render::TextPage page;
        if (!render::layoutPage(text, width, px, page)) {   // (no system fonts to set it in: to the console)
            for (const std::string& l : render::plainLines(text)) std::fprintf(stderr, "%s\n", l.c_str());
            w_ = h_ = 0;
            return;
        }
        // With a margin all round.
        const int m = px * 2;
        w_ = page.width + 2 * m;
        h_ = page.height + 2 * m;
        std::vector<unsigned char> all(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_) * 2u, 0);
        for (int y = 0; y < page.height; ++y)
            std::memcpy(&all[(static_cast<std::size_t>(h_ - 1 - m - y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(m)) * 2u],
                        &page.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(page.width) * 2u], static_cast<std::size_t>(page.width) * 2u);
        if (!texture_) glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, w_, h_, 0, GL_RG, GL_UNSIGNED_BYTE, all.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    // In the middle of the window, a pixel of it on a pixel.
    void flat(int w, int h, float show) {
        Mat4 m;
        m.m[0] = static_cast<float>(w_) / static_cast<float>(w);
        m.m[5] = static_cast<float>(h_) / static_cast<float>(h);
        m.m[12] = (w - w_) % 2 ? 1.0f / static_cast<float>(w) : 0.0f;   // (on whole pixels)
        m.m[13] = (h - h_) % 2 ? 1.0f / static_cast<float>(h) : 0.0f;
        quad(texture_, m, {0.0f, 0.0f, 1.0f, 1.0f}, 0, show);
    }
    // Standing in a room, `wide` metres across.
    void standing(const Mat4& view, Vec3 at, Vec3 right, float wide, float show) {
        const float x = 0.5f * wide, y = x * static_cast<float>(h_) / static_cast<float>(std::max(w_, 1));
        const Vec3 n = cross(right, Vec3{0.0f, 1.0f, 0.0f});
        Mat4 m;
        m.m[0] = right.x * x; m.m[1] = 0.0f; m.m[2] = right.z * x;
        m.m[5] = y;
        m.m[8] = n.x; m.m[9] = n.y; m.m[10] = n.z;
        m.m[12] = at.x; m.m[13] = at.y; m.m[14] = at.z;
        quad(texture_, view * m, {0.0f, 0.0f, 1.0f, 1.0f}, 0, show);
    }
    // An eye's picture filling the window, what does not fit of it left out.
    void mirror(GLuint texture, int tw, int th, int w, int h, bool linear) {
        const float a = static_cast<float>(w) * static_cast<float>(th) / (static_cast<float>(h) * static_cast<float>(tw));   // the window's shape in the picture's
        const float x = a < 1.0f ? a : 1.0f, y = a < 1.0f ? 1.0f : 1.0f / a;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        quad(texture, Mat4{}, {0.5f - 0.5f * x, 0.5f - 0.5f * y, x, y}, linear ? 2 : 1, 1.0f);
    }

private:
    void quad(GLuint texture, const Mat4& at, Vec4 part, int kind, float show) {
        if (!texture) return;
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        if (kind == 0) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        glUseProgram(program_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glUniform1i(glGetUniformLocation(program_, "uPage"), 0);
        glUniform1i(glGetUniformLocation(program_, "uKind"), kind);
        glUniform1f(glGetUniformLocation(program_, "uShow"), show);
        glUniform4f(glGetUniformLocation(program_, "uPart"), part.x, part.y, part.z, part.w);
        glUniformMatrix4fv(glGetUniformLocation(program_, "uAt"), 1, GL_FALSE, at.m);
        glBindVertexArray(none_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
    }
    GLuint program_ = 0, none_ = 0, texture_ = 0;
    const char* text_ = nullptr;
    int width_ = 0, w_ = 0, h_ = 0;
};

// The room the headset's wearer is in: it goes where the camera goes, but it is never tilted, and it turns only at a cut or by the stick.
struct Room {
    float yaw = 0.0f;
    Vec3 front() const { return {std::sin(yaw), 0.0f, std::cos(yaw)}; }
    Vec3 out(Vec3 v) const {   // a direction of the room's in the world
        const Vec3 f = front();
        return cross(f, Vec3{0.0f, 1.0f, 0.0f}) * v.x + Vec3{0.0f, v.y, 0.0f} - f * v.z;
    }
    void face(float cameraYaw) { yaw = std::atan2(std::sin(cameraYaw), -std::cos(cameraYaw)); }
};


}  // namespace

#ifdef _WIN32
// On a laptop with two graphics cards: the fast one.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv) {
    int width = 0, height = 0, frames = 0, held = -1;
    double into = 0.0;
    bool hidden = false, headset = false, noHeadset = false, asSaver = false, help = false, drive = false;
    float startHour = 12.0f;
    int presses = 0;
    float duckX = 0.0f, duckZ = 0.0f;
    bool duckPut = false;
    const char* dump = nullptr;
    const char* grab = nullptr;   // (development: where Print Screen writes instead of the clipboard)
    bool wanted_picture = false;
    float flyTo[5] = {0, 0, 0, 0, 0};
    bool flying = false, waking = false;
    const char* simWorm = nullptr;
    float showcase = -1.0f;
    bool studio = false;
    int restScene = -1;   // (development) 0: the worm at rest alone, 1: with a slab at the water's level
    const char* dumpWorm = nullptr;
    int stirred = 0;   // (development: pixels the mouse is made to move in each of the first 30 frames)
    const char* log = nullptr;
    float rate = 1.0f;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        auto next = [&]() { return i + 1 < argc ? argv[++i] : ""; };
        if ((a[0] == '/' || a[0] == '-') && (a[1] == 'c' || a[1] == 'C' || a[1] == 'p' || a[1] == 'P') && (a[2] == 0 || a[2] == ':')) return 0;
        if ((a[0] == '/' || a[0] == '-') && (a[1] == 's' || a[1] == 'S') && a[2] == 0) asSaver = true;   // (Windows started it as the screen saver)
        else if (!std::strcmp(a, "--window")) std::sscanf(next(), "%dx%d", &width, &height);
        else if (!std::strcmp(a, "--camera")) held = std::clamp(std::atoi(next()), 0, 9);
        else if (!std::strcmp(a, "--into")) into = std::atof(next());
        else if (!std::strcmp(a, "--frames")) frames = std::atoi(next());
        else if (!std::strcmp(a, "--dump")) dump = next();
        else if (!std::strcmp(a, "--log")) log = next();
        else if (!std::strcmp(a, "--grab")) grab = next();
        else if (!std::strcmp(a, "--stir")) stirred = std::atoi(next());
        else if (!std::strcmp(a, "--hidden")) hidden = true;
        else if (!std::strcmp(a, "--vr")) headset = true;
        else if (!std::strcmp(a, "--novr")) noHeadset = true;   // (no looking for a headset)
        else if (!std::strcmp(a, "--duckat")) duckPut = std::sscanf(next(), "%f,%f", &duckX, &duckZ) == 2;
        else if (!std::strcmp(a, "--fly")) flying = std::sscanf(next(), "%f,%f,%f,%f,%f", flyTo, flyTo + 1, flyTo + 2, flyTo + 3, flyTo + 4) == 5;   // (development: x,y,z,yaw,pitch by hand)
        else if (!std::strcmp(a, "--wake")) waking = true;   // (development)
        else if (!std::strcmp(a, "--presses")) presses = std::atoi(next());   // (development) F pressed this many times at the start
        else if (!std::strcmp(a, "--hour")) startHour = static_cast<float>(std::atof(next()));   // (development) the sky's clock at the start (it is noon otherwise)
        else if (!std::strcmp(a, "--simworm") && i + 1 < argc) simWorm = argv[++i];   // (development) the attack with no picture; its path to this file; MC_SIMSECS, MC_SIMLURE=x,z
        else if (!std::strcmp(a, "--dumpworm") && i + 1 < argc) dumpWorm = argv[++i];
        else if (!std::strcmp(a, "--restscene") && i + 1 < argc) restScene = std::atoi(argv[++i]);
        else if (!std::strcmp(a, "--studio")) studio = true;   // (development) only the worm, on a plane
        else if (!std::strcmp(a, "--showcase") && i + 1 < argc) showcase = static_cast<float>(std::atof(argv[++i]));   // (development) the worm still in the air, jaws open this far
        else if (!std::strcmp(a, "--drive")) drive = true;   // (development: the duck swims by itself to the island)
        else if (!std::strcmp(a, "--help-page")) help = true;
        else if (!std::strcmp(a, "--fast")) rate = kFast;
    }
    // One file, and it leaves none behind: no log unless one is asked for.
#ifdef _WIN32
    logSetFile(log ? log : "NUL");
#else
    logSetFile(log ? log : "/dev/null");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    const bool full = width <= 0;
    SDL_Window* win = SDL_CreateWindow("The Small Island", full ? 1920 : width, full ? 1080 : height,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | (full ? SDL_WINDOW_FULLSCREEN : 0) | (hidden ? SDL_WINDOW_HIDDEN : 0));
    SDL_GLContext ctx = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!ctx || gl::loadFunctions()) {
        if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Small Island", "This computer's graphics driver has no OpenGL 3.3. A newer driver may have it.", win);
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    if (full) SDL_HideCursor();
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    SDL_GL_SwapWindow(win);

    island::World world;
    Pages pages;
    if (!pages.start() || !world.start()) {
        if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Small Island", "This computer's graphics driver refused to draw the world. A newer driver may do it.", win);
        return 1;
    }
    if (duckPut) world.putDuck(duckX, duckZ, std::atan2(-duckX, duckZ));   // (facing the middle)
    world.setHour(startHour);
    for (int i = 0; i < presses; ++i) world.nextTwoHours();
    if (waking) world.wake();
    if (simWorm) {
        float lx = 60.0f, lz = 40.0f;
        if (const char* e = std::getenv("MC_SIMLURE")) std::sscanf(e, "%f,%f", &lx, &lz);
        world.simulateWorm(simWorm, std::getenv("MC_SIMSECS") ? static_cast<float>(std::atof(std::getenv("MC_SIMSECS"))) : 600.0f, lx, lz);
        return 0;
    }
    if (showcase >= 0.0f) world.showcase(showcase);
    if (studio && showcase >= 0.0f) world.studio();
    if (restScene >= 0) world.restScene(restScene);
    if (dumpWorm) world.dumpWorm(dumpWorm);
    if (std::getenv("MC_WORKS")) world.worksCost();   // (development)
    if (flying) world.fly({flyTo[0], flyTo[1], flyTo[2]}, flyTo[3], flyTo[4]);
    else if (held >= 0) world.choose(held);
    else if (into > 0.0) world.jumpTo(into);
    if (held >= 0 && into > 0.0) {   // (development: the camera a while on)
        island::Input none;
        for (double t = 0.0; t < into; t += 1.0 / 30.0) world.advance(1.0f / 30.0f, none, 1.0f);
    }

    struct Hand {
        bool key[7] = {};   // W S A D up down, Shift
        static int which(SDL_Scancode k) {
            switch (k) {
                case SDL_SCANCODE_W: return 0;
                case SDL_SCANCODE_S: return 1;
                case SDL_SCANCODE_A: return 2;
                case SDL_SCANCODE_D: return 3;
                case SDL_SCANCODE_SPACE: return 4;
                case SDL_SCANCODE_LCTRL:
                case SDL_SCANCODE_RCTRL: return 5;
                case SDL_SCANCODE_LSHIFT:
                case SDL_SCANCODE_RSHIFT: return 6;
                default: return -1;
            }
        }
    } hand;
    Room room;
    auto faceCamera = [&] {
        const Vec3 f = world.cameraBasis().forward();
        room.yaw = std::atan2(f.x, f.z);
    };
    faceCamera();

    bool running = true, blanked = false;
    std::int64_t shownWas = 0;
    int frame = 0, slow = 0, pace = -1;
    std::vector<float> times;   // (development) every frame's length
    float page = 0.0f, note = 0.0f;
    Vec3 boardAt{0.0f, 0.0f, 0.0f}, boardRight{1.0f, 0.0f, 0.0f};   // the page in the headset's room
    bool board = false;
    const char* words = kHelp;
    const char* placeWas = world.place();
    auto setPace = [&](int interval) {
        if (std::getenv("MC_NOVSYNC")) interval = 0;   // (development: what a frame really costs)
        if (pace != interval) SDL_GL_SetSwapInterval(interval), pace = interval;
    };
    float stir = 0.0f;   // how much the mouse has moved of late
    float zoom = 1.0f;   // by the mouse wheel; a new camera starts without it
    auto toHeadset = [&](bool on) {
        if (on && !vr::running()) {
            if (vr::init("The Small Island")) faceCamera(), board = false;
            else note = 7.0f;
        } else if (!on && vr::running()) vr::shutdown();
    };
    if (headset) toHeadset(true);
    // A headset is looked for by itself: at the start, and again every little while until one is there (V puts it away, and then it is not looked for).
    // Not when Windows started it as the screen saver: nobody asked for the headset then (V still takes it up).
    const bool lookFor = !asSaver && !headset && !noHeadset && !hidden && !dump && frames <= 0 && !grab;
    bool putAway = false;
    Uint64 lastLook = SDL_GetTicksNS();
    if (lookFor && vr::init("The Small Island")) faceCamera(), board = false;
    SDL_RaiseWindow(win);   // (the keys and the mouse are its own from the start)
    SDL_SetWindowRelativeMouseMode(win, true);
    std::thread saving;
    Uint64 was = SDL_GetTicksNS();
    const Uint64 began = was;
    float mouseX = 0.0f, mouseY = 0.0f;
    while (running) {
        // The headset's frame comes first: it waits for the headset, and says where the head will be.
        if (vr::running() && vr::ended()) vr::shutdown();
        if (lookFor && !putAway && !vr::running() && SDL_GetTicksNS() - lastLook > 15000000000ull) {
            lastLook = SDL_GetTicksNS();
            if (vr::init("The Small Island")) faceCamera(), board = false;
        }
        const bool worn = vr::running() && vr::beginFrame(), stereo = worn && vr::shouldRender();
        SDL_Event e;
        stir *= 0.9f;
        mouseX = mouseY = 0.0f;
        bool touched = false;
        if (stirred && frame >= 40 && frame < 70) {
            SDL_Event m{};
            m.type = SDL_EVENT_MOUSE_MOTION;
            m.motion.xrel = static_cast<float>(stirred);
            SDL_PushEvent(&m);
        }
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_EVENT_QUIT: running = false; break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: std::fill(std::begin(hand.key), std::end(hand.key), false); break;
                case SDL_EVENT_MOUSE_MOTION:
                    if (stereo) break;
                    if (world.mode() != island::Mode::Film) mouseX += e.motion.xrel / zoom, mouseY += e.motion.yrel / zoom, touched = true;
                    else if (frame > 20) {   // from a chosen camera, or the film: a real movement, not a table's trembling
                        stir += std::abs(e.motion.xrel) + std::abs(e.motion.yrel);
                        if (stir < (world.held() ? 8.0f : 24.0f)) break;
                        world.seize();
                        mouseX += e.motion.xrel / zoom, mouseY += e.motion.yrel / zoom, touched = true;
                    }
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    if (world.mode() == island::Mode::Duck) world.dolly(e.wheel.y);   // (behind the duck, the wheel moves the camera, not the lens)
                    else zoom = std::clamp(zoom * std::exp(0.18f * e.wheel.y), 0.7f, 12.0f);
                    break;
                case SDL_EVENT_KEY_UP:
                    if (e.key.scancode == SDL_SCANCODE_PRINTSCREEN) wanted_picture = true;   // (on release: after Windows has put its own there)
                    if (const int k = Hand::which(e.key.scancode); k >= 0) hand.key[k] = false;
                    break;
                case SDL_EVENT_KEY_DOWN: {
                    if (e.key.repeat) break;
                    const SDL_Scancode c = e.key.scancode;
                    const int key = static_cast<int>(c);
                    if (c == SDL_SCANCODE_ESCAPE) {
                        if (help) help = false;   // (the panel first: Escape closes what is open, and only then the program)
                        else if (note > 0.0f) note = 0.0f;   // (then the message about the headset, then the program)
                        else running = false;
                    }
                    else if (c == SDL_SCANCODE_F1) help = !help, note = 0.0f;
                    else if (c == SDL_SCANCODE_Q) world.slower(), touched = true;
                    else if (c == SDL_SCANCODE_E) world.faster(), touched = true;
                    else if (c == SDL_SCANCODE_F) world.nextTwoHours(), touched = true;
                    else if (c == SDL_SCANCODE_J) rate = rate > 1.0f ? 1.0f : kFast;
                    else if (c == SDL_SCANCODE_V) {
                        if (note > 0.0f) note = 0.0f;
                        else toHeadset(!vr::running()), putAway = !vr::running();
                    }
                    else if ((c >= SDL_SCANCODE_1 && c <= SDL_SCANCODE_0) || (c >= SDL_SCANCODE_KP_1 && c <= SDL_SCANCODE_KP_0)) {
                        const int k = (key - static_cast<int>(c >= SDL_SCANCODE_KP_1 ? SDL_SCANCODE_KP_1 : SDL_SCANCODE_1) + 1) % 10;
                        world.choose(k), zoom = 1.0f, stir = 0.0f, faceCamera();
                    }
                    else if (c == SDL_SCANCODE_RETURN || c == SDL_SCANCODE_KP_ENTER) world.toFilm(), zoom = 1.0f;
                    else if (const int k = Hand::which(c); k >= 0) {
                        hand.key[k] = true;
                        if (k != 6) {
                            touched = true;
                            if (world.mode() == island::Mode::Film) world.seize();
                        }
                    }
                    break;
                }
                default: break;
            }
        }
        const Uint64 now = SDL_GetTicksNS();
        const float real = static_cast<float>(static_cast<double>(now - was) * 1e-9);
        float dt = dump ? 1.0f / 60.0f : std::min(real, 0.1f);
        if (stereo && !dump) {
            // In the headset the world is stepped by the time between the frames' display times, not by the clock of the loop: the loop's own time
            // wanders by a millisecond or two a frame, and the eyes see that as the worm and the turning going forward, back and forward again.
            const std::int64_t shown = vr::displayTimeNs();
            if (shownWas > 0 && shown > shownWas) dt = std::min(static_cast<float>(static_cast<double>(shown - shownWas) * 1e-9), 0.1f);
            else dt = 1.0f / vr::displayRate();
            shownWas = shown;
        } else shownWas = 0;
        was = now;
        if (frame > 2 && real > (stereo ? 1.5f / vr::displayRate() : 0.0185f)) ++slow;
        if (frame > 2) times.push_back(real);

        // The hands, the headset's controllers among them.
        island::Input in;
        in.lookX = mouseX, in.lookY = mouseY;
        in.fast = hand.key[6];
        in.move = {static_cast<float>(hand.key[3] - hand.key[2]), static_cast<float>(hand.key[4] - hand.key[5]), static_cast<float>(hand.key[0] - hand.key[1])};
        const Basis cb = world.cameraBasis();
        in.gaze = cb.forward();
        float quick = 1.0f;
        if (stereo) {
            const vr::Input& pad = vr::input();
            in.gaze = room.out(vr::view(0)->basis.z * -1.0f);
            auto dead = [](float v) { return std::abs(v) < 0.18f ? 0.0f : v; };
            const Vec3 push{dead(pad.stickX[0]), std::abs(pad.stickY[1]) > std::abs(pad.stickX[1]) ? dead(pad.stickY[1]) : 0.0f, dead(pad.stickY[0])};
            in.move = in.move + push;
            if (std::max(pad.squeeze[0], pad.squeeze[1]) > 0.5f) in.fast = true;
            if (length(push) > 0.0f) {
                touched = true;
                if (world.mode() == island::Mode::Film) world.seize();
            }
            if (std::abs(pad.stickX[1]) > 0.18f && std::abs(pad.stickX[1]) >= std::abs(pad.stickY[1])) {   // (the right stick turns the room smoothly, about 100 degrees a second at the end)
                const float s = (std::abs(pad.stickX[1]) - 0.18f) / 0.82f;
                room.yaw -= (pad.stickX[1] > 0.0f ? 1.0f : -1.0f) * s * 1.75f * dt;
                touched = true;
            }
            const int now_ = world.camera() < 0 ? -1 : world.camera();
            if (pad.lowerEdge[1]) world.choose(now_ < 0 ? 1 : (now_ + 1) % 10), faceCamera();
            if (pad.lowerEdge[0]) world.choose(now_ < 0 ? 0 : (now_ + 9) % 10), faceCamera();
            if (pad.upperEdge[1]) world.toFilm();
            if (pad.upperEdge[0]) help = !help, note = 0.0f;
            if (pad.stickClickEdge[0]) rate = rate > 1.0f ? 1.0f : kFast;
        }
        if (drive) {   // (development) the duck swims to the island by itself, and on past it
            island::Input d;
            const Vec3 to = Vec3{0.0f, 0.0f, 0.0f} - world.duckAt();
            const float want = std::atan2(to.x, -to.z), turn = std::remainder(want - world.duckHeading(), kTau);
            d.move = {std::clamp(turn * 2.0f, -1.0f, 1.0f), 0.0f, 1.0f};
            d.touched = true;
            d.fast = std::getenv("MC_BOOST") != nullptr;
            in = d;
            if (world.camera() != 1) world.choose(1);
            static bool pulled = false;
            if (!pulled) {
                pulled = true;
                if (const char* back = std::getenv("MC_DOLLY")) world.dolly(-static_cast<float>(std::atof(back)));
            }
            touched = true;
        }
        in.touched = touched || in.touched;
        world.advance(dt * (frame > 0 ? 1.0f : 0.0f) * rate, in, quick);
        if (world.idle()) {}   // (the world takes itself back to the film)
        const char* placeNow = world.place();
        if (placeNow != placeWas) {   // a cut: the headset's room turns to the new camera
            placeWas = placeNow;
            faceCamera();
        }
        if (world.mode() == island::Mode::Duck && stereo) room.yaw = world.duckHeading();

        note = std::max(note - dt, 0.0f);
        page += std::clamp((help || note > 0.0f ? 1.0f : 0.0f) - page, -dt * 4.0f, dt * 4.0f);
        if (help || note > 0.0f) words = help ? kHelp : kNoHeadset;
        int w = width, h = height;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        const float fade = world.lit();
        if (stereo) {
            setPace(0);
            if (page <= 0.0f) board = false;
            else {
                if (!board) {   // it hangs where the wearer looked when it was called
                    const vr::View& v = *vr::view(0);
                    Vec3 f{-v.basis.z.x, 0.0f, -v.basis.z.z};
                    f = length(f) > 0.05f ? normalize(f) : Vec3{0.0f, 0.0f, -1.0f};
                    boardAt = v.position + f * 1.7f;
                    boardRight = cross(f, Vec3{0.0f, 1.0f, 0.0f});
                    board = true;
                }
                pages.set(words, words == kHelp ? 1500 : 900, 26);
            }
            bool linear = false;
            for (int i = 0; i < vr::viewCount(); ++i) {
                const vr::View& v = *vr::view(i);
                island::Eye eye;
                eye.basis.x = room.out(v.basis.x);
                eye.basis.y = room.out(v.basis.y);
                eye.basis.z = room.out(v.basis.z);
                eye.anchor = world.cameraAt(), eye.head = room.out(v.position), eye.split = true;
                eye.at = eye.anchor + eye.head;
                eye.left = v.tanLeft, eye.right = v.tanRight, eye.down = v.tanDown, eye.up = v.tanUp;
                GLint format = 0;
                glBindTexture(GL_TEXTURE_2D, v.texture);
                glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
                linear = format == GL_SRGB8_ALPHA8 || format == GL_SRGB8;
                world.draw(eye, v.width, v.height, v.framebuffer, fade);
                if (page > 0.0f) {   // in the room itself: the world's numbers are too big for something so near
                    glBindFramebuffer(GL_FRAMEBUFFER, v.framebuffer);
                    const Mat4 look = mat4Frustum(v.tanLeft, v.tanRight, v.tanDown, v.tanUp, 0.05f, 50.0f) * mat4View(v.basis, v.position);
                    pages.standing(look, boardAt, boardRight, words == kHelp ? 1.9f : 1.1f, smoothstep(0.0f, 1.0f, page));
                }
            }
            // Nothing is mirrored onto the screen while the headset is worn: the picture is for the eyes, and a window swapped beside it costs a frame
            // of the headset's time (and tears). The window is blanked once, and left alone.
            (void)linear;
            if (!blanked) {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glViewport(0, 0, w, h);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                SDL_GL_SwapWindow(win);
                blanked = true;
            }
        } else if (worn) {
            // (the headset is worn but wants no picture this frame: the window is still left alone)
            setPace(0);
        } else {
            setPace(1);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            world.draw(world.eye(static_cast<float>(w) / static_cast<float>(std::max(h, 1)), zoom), w, h, 0, fade);
            if (page > 0.0f) {
                const int px = std::max(std::min(h / 45, w / 80), 11);
                pages.set(words, words == kHelp ? px * 66 : px * 36, px);
                pages.flat(w, h, smoothstep(0.0f, 1.0f, page));
            }
        }
        ++frame;
        const bool last = frames > 0 && frame >= frames;
        if (last && dump) {
            std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
            stbi_flip_vertically_on_write(1);
            stbi_write_png(dump, w, h, 3, px.data(), w * 3);
        }
#ifdef _WIN32
        if (wanted_picture || (grab && last)) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (!clip(w, h, grab)) logMessage("island: the clipboard would not take the picture");
        }
#endif
        if (wanted_picture) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (saving.joinable()) saving.join();
            saving = savePicture(w, h);
            wanted_picture = false;
        }
        if (worn) vr::endFrame();
        if (!worn) blanked = false, SDL_GL_SwapWindow(win);
        if (last) running = false;
    }
    if (frames > 0) {
        logMessage("island: %d frames, %.1f a second, %d late", frame, static_cast<double>(frame) * 1e9 / static_cast<double>(std::max<Uint64>(SDL_GetTicksNS() - began, 1)), slow);
        world.log();
        if (!times.empty()) {
            std::sort(times.begin(), times.end());
            auto at = [&](double q) { return static_cast<double>(times[std::min(times.size() - 1, static_cast<std::size_t>(q * static_cast<double>(times.size())))]) * 1000.0; };
            logMessage("island: frame ms median %.2f, 95%% %.2f, 99%% %.2f, worst %.2f", at(0.5), at(0.95), at(0.99), static_cast<double>(times.back()) * 1000.0);
        }
    }
    if (saving.joinable()) saving.join();
    if (vr::running()) vr::shutdown();
    world.stop();
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
