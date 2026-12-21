// CAPITAL SHIP - THE DROWNED WORLD, as a scene of its own:  ModelView --model capital
//
//   W A S D fly, Space / Ctrl up and down, Shift fast, Q / E slower and faster, wheel zoom, drag to look (M: the mouse looks by itself)
//   1..9 places, T the trap now, L headlights, R all as it was (forgets the damage), H help in the console, F12 a picture, Esc out
//
// For looking without a hand on it: --view N | --pos x,y,z --yaw d --pitch d, --frames N, --dump out.png, --clock seconds, --trigger seconds (the trap,
// that long ago), --selftest (no window: the ways in can be flown, nothing is flown through, the trap springs where it should).
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <map>
#include <deque>
#include <string>
#include <vector>

#include "stb_image_write.h"

#include "capital.hpp"
#include "island.hpp"
#include "core/log.hpp"
#include "gfx/gl.hpp"
#include "gfx/mesh.hpp"
#include "shaders_gen.hpp"
#include "world/worm.hpp"

using namespace mc;
namespace worm = mc::world::worm;
using capital::Box;
using capital::Chunk;
using capital::Ship;

#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_DEPTH_COMPONENT32F
#define GL_DEPTH_COMPONENT32F 0x8CAC
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif

namespace {

#include "capital_shaders.inc"

// ---- the programs -------------------------------------------------------------------------------------------------------------------------------

GLuint compile(GLenum type, const std::string& src, const char* name) {
    GLuint s = glCreateShader(type);
    const char* p = src.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "capital: %s: %s\n", name, log);
        return 0;
    }
    return s;
}
GLuint program(const std::string& vert, const std::string& frag, const char* name) {
    const GLuint v = compile(GL_VERTEX_SHADER, vert, name), f = compile(GL_FRAGMENT_SHADER, frag, name);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::fprintf(stderr, "capital: %s: %s\n", name, log);
        return 0;
    }
    return p;
}

void attribute(GLuint slot, GLint n, GLenum type, bool norm, GLsizei stride, std::size_t off, GLuint divisor = 0) {
    glEnableVertexAttribArray(slot);
    glVertexAttribPointer(slot, n, type, norm ? GL_TRUE : GL_FALSE, stride, reinterpret_cast<const void*>(off));
    glVertexAttribDivisor(slot, divisor);
}

// ---- the island ---------------------------------------------------------------------------------------------------------------------------------

struct Leaf {
    Vec3 p, n;
    Vec2 uv;
    float kind, sway;
};

struct Island {
    std::vector<Leaf> v;
    Rng rng{hashCombine(0x49534Cu, tag("TREE"))};

    void tri(const Leaf& a, const Leaf& b, const Leaf& c) { v.insert(v.end(), {a, b, c}); }
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n, float kind, float swayLow, float swayHigh) {
        const Leaf A{a, n, {0, 0}, kind, swayLow}, B{b, n, {1, 0}, kind, swayLow}, C{c, n, {1, 1}, kind, swayHigh}, D{d, n, {0, 1}, kind, swayHigh};
        tri(A, B, C);
        tri(A, C, D);
    }
    static float edgeAt(float a) { return 62.0f * (1.0f + 0.20f * std::sin(3.0f * a + 1.0f) + 0.11f * std::sin(5.0f * a + 4.0f) + 0.06f * std::sin(11.0f * a)); }
    // The skull under it, as it really is: the top of its plates round the island, in the island's own frame (level, its foot a metre under the top of the head where it sits).
    // The ground inside the island's rim lies on a smooth curve (a parabola of the skull's curvature across); the skirt outside it lies ON these plates, so that the island is
    // part of the head, and it goes out only as far as the head's top goes - and no further: not over its edge, not down into the mouth.
    static constexpr int kGrid = 241;
    static constexpr float kCell = 0.5f, kHalf = 60.0f;
    std::vector<float> top;
    std::vector<unsigned char> have;
    bool fitted = false;
    float curve = 0.0028f;   // how fast the skull's top falls away across, per metre of the distance from the middle, squared
    // x across, z along (island units, 0.4 m each), the smooth ground the island's inside lies on, in island units
    float skullAt(float x, float z) const {
        (void)z;
        return 2.5f - 0.4f * curve * x * x;   // (the skull's top across, where the island sits: a parabola of the curvature measured on the mesh)
    }
    // The skull's own top at a place (island units): and whether the head's top is there at all.
    float fitAt(float x, float z, bool* ok = nullptr) const {
        const float gx = (x * 0.4f + kHalf) / kCell, gz = (z * 0.4f + kHalf) / kCell;
        if (gx < 0.0f || gz < 0.0f || gx > kGrid - 1.001f || gz > kGrid - 1.001f) {
            if (ok) *ok = false;
            return 0.0f;
        }
        const int i = static_cast<int>(gx), j = static_cast<int>(gz);
        const float fx = gx - static_cast<float>(i), fz = gz - static_cast<float>(j);
        const bool on = have[static_cast<std::size_t>(j * kGrid + i)] && have[static_cast<std::size_t>(j * kGrid + i + 1)] && have[static_cast<std::size_t>((j + 1) * kGrid + i)] && have[static_cast<std::size_t>((j + 1) * kGrid + i + 1)];
        if (ok) *ok = on;
        if (!on) return -60.0f;   // (no plate there: far below; the empty cells hold nothing usable)
        auto at = [&](int a, int b) { return top[static_cast<std::size_t>(b * kGrid + a)]; };
        return ((at(i, j) * (1.0f - fx) + at(i + 1, j) * fx) * (1.0f - fz) + (at(i, j + 1) * (1.0f - fx) + at(i + 1, j + 1) * fx) * fz) / 0.4f;
    }
    // From the worm's own mesh: the skull's plates in the island's frame. `zc` and `level` (model units) are where the island sits and how high the top of the skull stands
    // there, `phi` how steeply it falls towards the nose (the island's frame is turned that far from the head's), `scale` metres a model unit.
    void fit(const worm::Build& b, float scale, float zc, float level, float phi) {
        top.assign(static_cast<std::size_t>(kGrid * kGrid), -1e9f);
        have.assign(static_cast<std::size_t>(kGrid * kGrid), 0);
        const float cp = std::cos(phi), sp = std::sin(phi);
        for (const worm::Vertex& v : b.vertices) {
            if (((v.kind >> 8) & 0xFFu) != 0u || (v.kind & 0xFFu) != 0u || v.at.z >= 0.0f) continue;
            const float dy = (v.at.y - level) * scale, dz = (v.at.z - zc) * scale;
            const float X = v.at.x * scale, Z = dz * cp + dy * sp, Y = dy * cp - dz * sp + 1.0f;
            const int i = static_cast<int>(std::lround((X + kHalf) / kCell)), j = static_cast<int>(std::lround((Z + kHalf) / kCell));
            if (i < 0 || j < 0 || i >= kGrid || j >= kGrid) continue;
            float& t = top[static_cast<std::size_t>(j * kGrid + i)];
            t = std::max(t, Y);
            have[static_cast<std::size_t>(j * kGrid + i)] = 1;
        }
        for (int pass = 0; pass < 9; ++pass) {   // the gaps between the mesh's points (about a metre and a half apart): from their neighbours; what lies beyond the head's edge stays empty
            std::vector<float> next = top;
            std::vector<unsigned char> nh = have;
            for (int j = 1; j + 1 < kGrid; ++j)
                for (int i = 1; i + 1 < kGrid; ++i) {
                    if (have[static_cast<std::size_t>(j * kGrid + i)]) continue;
                    float sum = 0.0f;
                    int n = 0;
                    for (int dj = -1; dj <= 1; ++dj)
                        for (int di = -1; di <= 1; ++di)
                            if (have[static_cast<std::size_t>((j + dj) * kGrid + i + di)]) sum += top[static_cast<std::size_t>((j + dj) * kGrid + i + di)], ++n;
                    if (n >= 2) next[static_cast<std::size_t>(j * kGrid + i)] = sum / static_cast<float>(n), nh[static_cast<std::size_t>(j * kGrid + i)] = 1;
                }
            top = next;
            have = nh;
        }
        for (int pass = 0; pass < 3; ++pass) {   // the plates' relief, softened: the skirt lies over it
            std::vector<float> next = top;
            for (int j = 1; j + 1 < kGrid; ++j)
                for (int i = 1; i + 1 < kGrid; ++i) {
                    if (!have[static_cast<std::size_t>(j * kGrid + i)]) continue;
                    float sum = 0.0f;
                    int n = 0;
                    for (int dj = -1; dj <= 1; ++dj)
                        for (int di = -1; di <= 1; ++di)
                            if (have[static_cast<std::size_t>((j + dj) * kGrid + i + di)]) sum += top[static_cast<std::size_t>((j + dj) * kGrid + i + di)], ++n;
                    next[static_cast<std::size_t>(j * kGrid + i)] = sum / static_cast<float>(n);
                }
            top = next;
        }
        fitted = true;
        // how far the skirt may go in each direction: along the head's top until it ends or falls away (about nine metres under the foot: the head's side, or the way down to
        // the mouth); never more than two and a half rims; and smoothed round, so that a gap in the mesh does not cut a notch or throw out a tongue
        constexpr int kRound = 120;
        reachTab.assign(kRound, 1.02f);
        slopeTab.assign(kRound, 1.0f);
        for (int k = 0; k < kRound; ++k) {
            const float a = kTau * static_cast<float>(k) / kRound, edge = edgeAt(a);
            const float rimG = skullAt(edge * std::sin(a), edge * std::cos(a)) - 0.4f;
            float lastR = edge, lastFit = rimG;
            bool seen = false;
            for (float r = edge; r < edge * 3.0f; r += 0.5f) {   // out from the rim along the head's top, until the soil's slope meets the skull, or the head's top ends
                bool ok = false;
                const float t = fitAt(r * std::sin(a), r * std::cos(a), &ok);
                if (!ok) break;
                lastR = r, lastFit = t, seen = true;
                if (rimG - (r - edge) <= t) break;
            }
            if (!seen || lastR - edge < 0.5f) continue;
            reachTab[static_cast<std::size_t>(k)] = lastR / edge;
            // as steep as it takes to be on the skull's own surface at the end of the skirt (one to one at the least): so it ends ON the plates, whatever they do there
            slopeTab[static_cast<std::size_t>(k)] = std::max(1.0f, (rimG - lastFit) / (lastR - edge));
        }
    }
    std::vector<float> slopeTab;
    float slopeAt(float a) const {
        if (slopeTab.empty()) return 1.0f;
        const float u = (a < 0.0f ? a + kTau : a) / kTau * static_cast<float>(slopeTab.size());
        const std::size_t i0 = static_cast<std::size_t>(u) % slopeTab.size(), i1 = (i0 + 1) % slopeTab.size();
        const float f = u - std::floor(u);
        return slopeTab[i0] * (1.0f - f) + slopeTab[i1] * f;
    }
    std::vector<float> reachTab;   // (in rims, every three degrees round)
    // How far the skirt goes in a direction (island units from the middle): along the head's top, until the top ends or falls away (about nine metres under the foot: that is
    // the head's side or the way down to the mouth), and never more than two and a half rims. Not the same all round: it is the head that decides.
    float reachAt(float a) const {
        const float edge = edgeAt(a);
        if (!fitted || reachTab.empty()) return edge * 1.05f;
        const float u = (a < 0.0f ? a + kTau : a) / kTau * static_cast<float>(reachTab.size());
        const std::size_t i0 = static_cast<std::size_t>(u) % reachTab.size(), i1 = (i0 + 1) % reachTab.size();
        const float f = u - std::floor(u);
        return edge * std::max(1.02f, reachTab[i0] * (1.0f - f) + reachTab[i1] * f);
    }
    // Ground and rock: the soil lies over the skull and thins out to nothing at its edge, where the plates come through; it is the head that is the island's rock.
    float height(float x, float z) const {
        const float r = std::hypot(x, z), a = std::atan2(x, z);
        const float edge = edgeAt(a);
        const float t = r / edge;
        const float sk = skullAt(x, z);
        if (t >= 1.0f) {
            if (!fitted) return sk - 0.4f - (t - 1.0f) * 60.0f;
            // the skirt: the soil comes down from the rim at a slope of one to one and meets the real skull, so that the island never hangs over the drop
            const float rim = skullAt(edge * std::sin(a), edge * std::cos(a)) - 0.4f, talus = rim - slopeAt(a) * (r - edge);
            bool on = false;
            const float onSkull = fitAt(x, z, &on);
            if (!on) return talus;
            const float lo = onSkull + 0.05f, k = 8.0f, h = std::max(k - std::abs(lo - talus), 0.0f) / k;   // (a smooth join: where the soil meets the plates the crease is rounded over about three metres)
            return std::max(lo, talus) + h * h * k * 0.25f;
        }
        return sk - 0.4f + 3.5f * (1.0f - smoothstep(0.80f, 1.0f, t)) + 8.0f * std::pow(1.0f - t * t, 0.9f) + 0.55f * std::sin(x * 0.17f) * std::sin(z * 0.21f) * (1.0f - t);
    }
    float soil(float x, float z) const {
        const float r = std::hypot(x, z), a = std::atan2(x, z);
        return height(x, z) - (fitted && r >= edgeAt(a) ? fitAt(x, z) : skullAt(x, z));
    }
    // a limb from a, along d: a tapering round of faces; returns its far end
    void limb(Vec3 a, Vec3 b, float r0, float r1, float sway0, float sway1) {
        const Vec3 y = normalize(b - a), x = normalize(cross(y, std::abs(y.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0})), z = cross(x, y);
        const int n = r0 > 0.8f ? 14 : r0 > 0.25f ? 8 : 4;
        const float len = length(b - a);
        for (int i = 0; i < n; ++i) {
            const float s = kTau * static_cast<float>(i) / n, t = kTau * static_cast<float>(i + 1) / n;
            const Vec3 p = x * std::cos(s) + z * std::sin(s), q = x * std::cos(t) + z * std::sin(t);
            const float u = static_cast<float>(i) / n, w = static_cast<float>(i + 1) / n;
            const Leaf A{a + p * r0, p, {u, 0}, 1, sway0}, B{a + q * r0, q, {w, 0}, 1, sway0}, C{b + q * r1, q, {w, len}, 1, sway1}, D{b + p * r1, p, {u, len}, 1, sway1};
            tri(A, B, C);
            tri(A, C, D);
        }
    }
    void leaves(Vec3 at, int n, float spread) {
        for (int i = 0; i < n; ++i) {
            const Vec3 p = at + Vec3{rng.signedUnit(), rng.signedUnit() * 0.7f, rng.signedUnit()} * spread;
            const Vec3 up = normalize(Vec3{rng.signedUnit(), rng.signedUnit() * 0.6f + 0.2f, rng.signedUnit()});
            const Vec3 side = normalize(cross(up, Vec3{rng.signedUnit(), 1.0f, rng.signedUnit()})), nn = cross(side, up);
            const float l = rng.range(0.8f, 1.5f), w = l * 0.6f;
            quad(p - side * w * 0.5f, p + side * w * 0.5f, p + side * w * 0.5f + up * l, p - side * w * 0.5f + up * l, nn, 2.0f, 0.55f, 0.8f);
        }
    }
    void branch(Vec3 from, Vec3 dir, float len, float r, int depth) {
        Vec3 p = from, d = normalize(dir);
        const int bends = 3;
        const float fine = 1.0f - std::min(r / 1.1f, 1.0f);
        for (int i = 0; i < bends; ++i) {
            d = normalize(d + Vec3{rng.signedUnit(), rng.signedUnit() * 0.5f + 0.12f, rng.signedUnit()} * 0.24f);
            const Vec3 q = p + d * (len / bends);
            const float a = r * (1.0f - 0.34f * static_cast<float>(i) / bends), b = r * (1.0f - 0.34f * static_cast<float>(i + 1) / bends);
            limb(p, q, a, b, fine * fine * 0.45f, fine * fine * 0.55f);
            p = q;
            if (depth > 0 && i > 0) {
                const Vec3 side = normalize(cross(d, Vec3{rng.signedUnit(), rng.signedUnit(), rng.signedUnit()}));
                branch(p, d * 0.45f + side + Vec3{0, 0.22f, 0}, len * rng.range(0.52f, 0.68f), b * 0.55f, depth - 1);
            }
            if (depth <= 1) leaves(p, depth == 0 ? 26 : 12, depth == 0 ? 1.7f : 2.2f);
        }
        if (depth > 0)
            for (int k = 0; k < 2; ++k) branch(p, d + Vec3{rng.signedUnit(), rng.signedUnit() * 0.6f, rng.signedUnit()} * 0.75f, len * rng.range(0.55f, 0.72f), r * 0.48f, depth - 1);
        else leaves(p, 40, 2.1f);
    }
    void build() {
        // the ground, and the rock it stands on, down into the dark
        constexpr int round_ = 120, rings = 56;
        auto ground = [&](int i, int j) {
            const float a = kTau * static_cast<float>(i) / round_, r = reachAt(a) * static_cast<float>(j) / rings;   // (only a skin of soil on the head: the head is the rock)
            const float x = r * std::sin(a), z = r * std::cos(a);
            const float e = 1.0f;
            const Vec3 n = normalize(Vec3{height(x - e, z) - height(x + e, z), 2.0f * e, height(x, z - e) - height(x, z + e)});
            return Leaf{{x, height(x, z), z}, n, {0, 0}, soil(x, z) < 0.6f ? 6.0f : 0.0f, 0.0f};
        };
        for (int j = 0; j < rings; ++j)
            for (int i = 0; i < round_; ++i) {
                tri(ground(i, j), ground(i, j + 1), ground(i + 1, j + 1));
                tri(ground(i, j), ground(i + 1, j + 1), ground(i + 1, j));
            }
        for (int k = 0; k < 140; ++k) {   // boulders along its shore
            const float a = kTau * rng.unit(), r = edgeAt(a) * rng.range(0.75f, 1.0f), x = r * std::sin(a), z = r * std::cos(a);
            const float s = rng.range(0.6f, 2.4f);
            const Vec3 c{x, height(x, z), z};
            Vec3 p[6] = {{s, 0, 0}, {-s, 0, 0}, {0, s * 0.7f, 0}, {0, -s, 0}, {0, 0, s}, {0, 0, -s}};
            for (Vec3& q : p) q = c + q * rng.range(0.6f, 1.3f);
            static const int f[8][3] = {{0, 2, 4}, {4, 2, 1}, {1, 2, 5}, {5, 2, 0}, {4, 3, 0}, {1, 3, 4}, {5, 3, 1}, {0, 3, 5}};
            for (const auto& t : f) {   // each face in four, its middles pushed out: a stone, not a die
                const Vec3 a0 = p[t[0]], a1 = p[t[1]], a2 = p[t[2]];
                auto mid = [&](Vec3 u, Vec3 w) { return c + normalize((u + w) * 0.5f - c) * (s * 0.92f); };
                const Vec3 m0 = mid(a0, a1), m1 = mid(a1, a2), m2 = mid(a2, a0);
                auto face = [&](Vec3 u, Vec3 w, Vec3 q) {
                    auto at = [&](Vec3 x) { return Leaf{x, normalize(x - c), {0, 0}, 6, 0}; };
                    tri(at(u), at(w), at(q));
                };
                face(a0, m0, m2), face(m0, a1, m1), face(m2, m1, a2), face(m0, m1, m2);
            }
        }
        // grass: blades in tufts
        for (int k = 0; k < 9000; ++k) {
            const float a = kTau * rng.unit(), r = 62.0f * std::sqrt(rng.unit()), cx = r * std::sin(a), cz = r * std::cos(a);
            if (soil(cx, cz) < 1.2f) continue;
            const int blades = 9;
            for (int b = 0; b < blades; ++b) {
                const float x = cx + rng.range(-0.55f, 0.55f), z = cz + rng.range(-0.55f, 0.55f), y = height(x, z) - 0.05f;
                const float h = rng.range(0.45f, 1.25f), w = rng.range(0.035f, 0.07f), turn = kTau * rng.unit();
                const Vec3 side{std::cos(turn) * w, 0, std::sin(turn) * w}, lean{rng.range(-0.35f, 0.35f), 0, rng.range(-0.35f, 0.35f)};
                const Vec3 n = normalize(Vec3{-side.z, 0.5f * w, side.x});
                const Vec3 p0{x, y, z}, p1 = p0 + Vec3{0, h * 0.6f, 0} + lean * 0.35f, p2 = p0 + Vec3{0, h, 0} + lean;
                const Leaf A{p0 - side, n, {0, 0}, 3, 0}, B{p0 + side, n, {1, 0}, 3, 0}, C{p1 + side * 0.65f, n, {1, 0.62f}, 3, 0.18f}, D{p1 - side * 0.65f, n, {0, 0.62f}, 3, 0.18f}, E{p2, n, {0.5f, 1}, 3, 0.5f};
                tri(A, B, C);
                tri(A, C, D);
                tri(D, C, E);
            }
        }
        // ferns, a few small clumps
        for (int k = 0; k < 70; ++k) {
            const float a = kTau * rng.unit(), r = rng.range(8.0f, 52.0f), x = r * std::sin(a), z = r * std::cos(a);
            const Vec3 c{x, height(x, z), z};
            for (int f = 0; f < 11; ++f) {
                const float t = kTau * static_cast<float>(f) / 11.0f + rng.unit();
                const Vec3 out{std::sin(t), 0, std::cos(t)}, side{out.z * 0.22f, 0, -out.x * 0.22f};
                const Vec3 mid = c + out * 1.1f + Vec3{0, rng.range(0.8f, 1.6f), 0}, end = c + out * rng.range(2.0f, 3.0f) + Vec3{0, 0.5f, 0};
                quad(c - side * 0.3f, c + side * 0.3f, mid + side, mid - side, {0, 1, 0}, 4.0f, 0.0f, 0.2f);
                quad(mid - side, mid + side, end + side * 0.1f, end - side * 0.1f, {0, 1, 0}, 4.0f, 0.2f, 0.5f);
            }
        }
        // the tree: one, old, and whole
        const Vec3 foot{0, height(0, 0) - 0.6f, 0};
        const Vec3 knee = foot + Vec3{0.9f, 7.0f, -0.4f}, fork = knee + Vec3{-0.7f, 6.5f, 0.7f};
        limb(foot, knee, 2.5f, 1.8f, 0, 0);
        limb(knee, fork, 1.8f, 1.35f, 0, 0);
        for (int k = 0; k < 7; ++k) {   // roots
            const float a = kTau * static_cast<float>(k) / 7.0f + rng.unit() * 0.5f;
            const Vec3 end{std::sin(a) * rng.range(5.0f, 9.0f), 0, std::cos(a) * rng.range(5.0f, 9.0f)};
            limb(foot + Vec3{0, 2.0f, 0}, {end.x, height(end.x, end.z) - 0.4f, end.z}, 1.0f, 0.15f, 0, 0);
        }
        branch(fork, {0.1f, 1.0f, 0.0f}, 13.0f, 1.05f, 3);
        for (int k = 0; k < 4; ++k) {
            const float a = kTau * static_cast<float>(k) / 4.0f + 0.4f;
            branch(k % 2 ? fork : knee + Vec3{0, 4.0f, 0}, {std::sin(a), rng.range(0.35f, 0.8f), std::cos(a)}, rng.range(12.0f, 15.0f), 0.85f, 2);
        }
    }
};

// ---- the scene ----------------------------------------------------------------------------------------------------------------------------------

struct Drop { Vec3 at, go; float born, life, size, grow, strength, own; };

enum class Act { Peace, Stir, Rise, Strike, Drag, Home };

struct Player {
    Vec3 at{0, 60, 600};
    float yaw = 0.0f, pitch = 0.0f, fov = 65.0f, speed = 60.0f;
    Vec3 forward() const { return basisFromYawPitch(yaw, pitch).forward(); }
    void lookAt(Vec3 t) {
        const Vec3 d = normalize(t - at);
        yaw = std::atan2(d.x, -d.z);
        pitch = std::asin(clampf(d.y, -0.999f, 0.999f));
    }
};

constexpr float kWormScale = 400.0f / 6580.0f;   // the creature, head and body, is 400 m long here
constexpr float kIsle = 0.4f;                    // and the island, 50 m across, lies on its head

struct Scene {
    Ship ship;
    Player player;
    Island island;
    bool damaged = false;
    float time = 0.0f;
    // the sky's clock: it starts at noon, F puts it two hours on, and the sun and the moon keep to their arcs (the great hole's light at noon)
    float hour = 12.0f, hourFrom = 12.0f, hourGoal = 12.0f, hourT = 1.0f, hourLen = 1.0f, skyClock = 0.0f, warp = 0.0f;
    Vec3 sunDir = capital::kSun, moonDir = {0.0f, -1.0f, 0.0f}, lightDir = capital::kSun, lightCol = {1.0f, 1.0f, 1.0f};
    float night = 0.0f, twilight = 0.0f, hourAngle = 0.0f;
    void celestial() {
        const float lat = 40.0f * kDegree;
        const Vec3 up{0.0f, 1.0f, 0.0f}, h0 = normalize(Vec3{capital::kSun.x, 0.0f, capital::kSun.z});
        const Vec3 axis = normalize(h0 * (-std::cos(lat)) + up * std::sin(lat));
        auto turn = [&](Vec3 v, float a) { return v * std::cos(a) + cross(axis, v) * std::sin(a) + axis * (dot(axis, v) * (1.0f - std::cos(a))); };
        hourAngle = (hour - 12.0f) * 15.0f * kDegree;
        sunDir = turn(capital::kSun, hourAngle);
        moonDir = turn(capital::kSun, hourAngle + 165.0f * kDegree);
        const float es = std::asin(clampf(sunDir.y, -1.0f, 1.0f)), em = std::asin(clampf(moonDir.y, -1.0f, 1.0f));
        const float wS = smoothstep(-0.09f, 0.14f, es), warm = 1.0f - smoothstep(0.0f, 0.38f, es), wM = (1.0f - wS) * smoothstep(-0.03f, 0.14f, em);
        const Vec3 sunCol{1.0f, 1.0f - 0.38f * warm, 1.0f - 0.66f * warm}, moonCol{0.16f, 0.22f, 0.40f};
        lightCol = sunCol * wS + moonCol * wM;
        lightDir = normalize(sunDir * (wS + 1e-3f) + moonDir * wM);
        night = 1.0f - smoothstep(-0.14f, 0.07f, es);
        twilight = smoothstep(-0.14f, 0.0f, es) * (1.0f - smoothstep(0.0f, 0.26f, es));
    }
    void clockStep(float dt) {
        if (hourT < 1.0f) {
            hourT = std::min(1.0f, hourT + dt / hourLen);
            const float e = hourT * hourT * (3.0f - 2.0f * hourT);
            hour = hourFrom + (hourGoal - hourFrom) * e;
            warp = std::sin(3.14159265f * hourT);
        } else hour = hourGoal, warp = approach(warp, 0.0f, 3.0f, dt);
        skyClock += dt * (1.0f + warp * 40.0f);   // (what the fast-forward is: the clouds and the stars race)
        celestial();
    }
    void nextTwoHours() { hourFrom = hour, hourGoal += 2.0f, hourT = 0.0f, hourLen = clampf((hourGoal - hourFrom) * 1.5f, 1.5f, 7.0f); }
    // the trap: the island is the crown of the worm's skull
    Act act = Act::Peace;
    float actAt = 0.0f, integrity = 100.0f, shake = 0.0f, red = 0.0f;
    Vec3 head{0, -900, 0}, heading{0, 0, -1}, crown{0, 1, 0}, far_{}, grabbedAt{}, riseTo{};
    Vec3 spin{0.0f, 0.0f, 0.0f};   // how the head turns, as an axis and a rate
    float pace = 0.0f, jaw = 0.0f, disturb = 0.0f, stir = 0.0f, waveClock = 0.0f;
    bool frozen = false;   // (development: the worm held in a showcase pose)
    bool studioDetect = false;   // (development: only what stands out of the water, flat magenta)
    bool studio = false;   // (development: nothing but the worm and a plane)
    Chunk plane;
    bool armed = true, inbound = false, hooked = false, tourist = false, lureOn = false, lureCarried = false;
    Vec3 lure{0, 0, 0};   // the duck: what the worm goes for, and then holds   // (tourist: the worm goes for a point on the lake and the player is left alone, for looking)
    float grip = 0.0f, tilt = 0.0f, coolDown = 0.0f;
    int homePhase = 0;
    Vec3 moor{0, 0, 0}, carried{0, 0, 0}, homeStart{}, homeContact{}, homeWay{};
    Vec3 isleAt{0, 0, 0}, isleX{1, 0, 0}, isleY{0, 1, 0}, isleZ{0, 0, 1};
    float seatCurve = 0.0028f;
    bool seatPicked = false;
    float skull = 100.0f, seat = 0.0f, seatSlope = 0.0f;   // (seatSlope: how steeply the top of the skull falls towards the nose where the island sits, in radians)
      // how high the skull stands over the head's middle, and how far back the island sits (below 0: ahead)
    std::deque<Vec3> trail;
    worm::Build beast;
    std::vector<Drop> spray;
    Rng rng{hashCombine(9u, tag("SPRY"))};
    Vec4 hits[8] = {}, shade[16] = {}, waves[24] = {}, wake[96] = {}, wakeB[96] = {};
    Mat4 duckModel;
    bool duckShow = false;
    int waveNext = 0;
    struct Fly { Vec3 at, go; float own; };
    std::vector<Fly> flies;

    Vec3 toWorld(Vec3 p) const { return isleAt + (isleX * p.x + isleY * p.y + isleZ * p.z) * kIsle; }
    Vec3 toIsle(Vec3 w) const { const Vec3 d = (w - isleAt) * (1.0f / kIsle); return {dot(d, isleX), dot(d, isleY), dot(d, isleZ)}; }
    float rideAt() const { return -(skull - 1.0f); }   // the head's depth when only the island shows

    // Where the island sits on the skull: the real top of the plates, from the mesh, `f` of the way to the snout: how high it stands over the head's spine, how steeply it
    // falls towards the nose there (the least squares line through the highest plate of each slice of the skull along that stretch), and how it curves across.
    // Returns the height of the seat above the head's highest point when the head is pitched nose-up to make the top level there (model units; >= 0: it is the highest).
    float seatOn(float f) {
        const float L = beast.headLength, zc = -f * L, span = 0.115f * L, binW = 2.0f * span / 32.0f;   // (the whole stretch the island lies on)
        std::vector<float> top(32, -1e9f), at(32, 0.0f);
        for (const worm::Vertex& v : beast.vertices) {
            if (((v.kind >> 8) & 0xFFu) != 0u || (v.kind & 0xFFu) != 0u || v.at.z >= 0.0f || std::abs(v.at.z - zc) > span || std::abs(v.at.x) > 0.25f * beast.radius) continue;
            const int b = std::clamp(static_cast<int>((v.at.z - (zc - span)) / binW), 0, 31);
            if (v.at.y > top[static_cast<std::size_t>(b)]) top[static_cast<std::size_t>(b)] = v.at.y, at[static_cast<std::size_t>(b)] = v.at.z;
        }
        double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (std::size_t b = 0; b < top.size(); ++b) {
            if (top[b] < -1e8f) continue;
            const double x = -static_cast<double>(at[b] - zc), y = top[b];   // (x: towards the snout)
            n += 1, sx += x, sy += y, sxx += x * x, sxy += x * y;
        }
        if (n < 4) return -1e9f;
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), level = (sy - slope * sx) / n;
        // across: the highest plate of each strip of the width, within the island's reach, as a parabola through the middle
        const float reach = 30.0f / kWormScale;
        std::vector<float> row(24, -1e9f);
        for (const worm::Vertex& v : beast.vertices) {
            if (((v.kind >> 8) & 0xFFu) != 0u || (v.kind & 0xFFu) != 0u || v.at.z >= 0.0f || std::abs(v.at.z - zc) > 0.03f * L || std::abs(v.at.x) > reach) continue;
            const int b = std::clamp(static_cast<int>(std::abs(v.at.x) / reach * 24.0f), 0, 23);
            row[static_cast<std::size_t>(b)] = std::max(row[static_cast<std::size_t>(b)], v.at.y);
        }
        double cn = 0, cxy = 0, cxx = 0;
        const double y0 = row[0] > -1e8f ? row[0] : level;
        for (int b = 1; b < 24; ++b) {
            if (row[static_cast<std::size_t>(b)] < -1e8f) continue;
            const double X = (b + 0.5) / 24.0 * reach * kWormScale, drop = y0 - row[static_cast<std::size_t>(b)];   // (metres across, model units down)
            cn += 1, cxy += X * X * drop * kWormScale, cxx += X * X * X * X;
        }
        seatCurve = cn >= 4 && cxx > 0.0 ? clampf(static_cast<float>(cxy / cxx), 0.0f, 0.05f) : seatCurve;
        const float phi = static_cast<float>(-std::atan(slope));
        // with the head pitched so (phi), the height of every part of the head (to a little way down the neck) above the head's own origin, against the seat's
        float high = -1e9f;
        for (const worm::Vertex& v : beast.vertices)
            if (v.at.z <= 0.35f * L) high = std::max(high, v.at.y * std::cos(phi) - v.at.z * std::sin(phi));
        const float seated = static_cast<float>(level) * std::cos(phi) - zc * std::sin(phi);
        seat = zc * kWormScale;
        skull = static_cast<float>(level) * kWormScale;
        seatSlope = phi;
        return seated - high;
    }
    // The first seat, from the snout back, where the island lies level on the skull and nothing of the worm stands higher: that is where it is.
    void pickSeat() {
        if (seatPicked) return;
        seatPicked = true;
        float bestGap = -1e9f, bestF = 0.6f;
        for (int k = 0; k <= 45; ++k) {
            const float f = 0.88f - 0.01f * static_cast<float>(k), gap = seatOn(f);
            if (std::getenv("MC_SEATS")) logMessage("seat f %.2f pitch %.1f deg gap %.1f m curve %.4f", static_cast<double>(f), static_cast<double>(seatSlope * 57.29578f), static_cast<double>(gap * kWormScale), static_cast<double>(seatCurve));
            if (gap > bestGap) bestGap = gap, bestF = f;
            if (gap >= 0.0f) { bestF = f; bestGap = gap; break; }
        }
        seatOn(bestF);
        logMessage("the island's seat: %.2f of the way to the snout, the head pitched %.1f degrees nose-up, %.1f metres between the seat and the next highest part of the worm, ground curvature %.4f",
                   static_cast<double>(bestF), static_cast<double>(seatSlope * 57.29578f), static_cast<double>(bestGap * kWormScale), static_cast<double>(seatCurve));
    }

    // The whole body is there from the start, hanging from the head: the head is pitched nose-up so that the top of the skull where the island sits is level, and the body
    // leaves the back of it, bends down in a wide smooth curve (no tighter than the body is thick) and then hangs straight down into the lake. Afterwards it only follows
    // the way the head goes: nothing of it is made, moved or taken away by hand.
    std::vector<Vec3> trailTarget() const {
        std::vector<Vec3> out;
        Vec3 flatBack = Vec3{-heading.x, 0.0f, -heading.z};
        flatBack = length(flatBack) > 0.05f ? normalize(flatBack) : Vec3{0.0f, 0.0f, 1.0f};
        const float bend = 5.8f * 2.0f * beast.radius * kWormScale, total = beast.length * kWormScale + 150.0f;
        float theta = std::asin(clampf(heading.y, -1.0f, 1.0f));   // (the way back, below level by as much as the head points up)
        Vec3 p = head;
        for (float s = 12.0f; s < total; s += 12.0f) {
            theta = std::min(theta + 12.0f / bend, 1.5707963f);
            p = p + flatBack * (std::cos(theta) * 12.0f) + Vec3{0.0f, -std::sin(theta) * 12.0f, 0.0f};
            out.push_back(p);
        }
        return out;
    }
    void layTrail() {
        const std::vector<Vec3> t = trailTarget();
        trail.assign(t.begin(), t.end());
        wetAt.assign(t.size(), time);
        headWetAt = time;
    }
    // When each part of it was last under the lake (the time): what it has been out for, and so how wet it is, is told from that - not made up at the moment it comes out.
    std::deque<float> wetAt;
    float headWetAt = 0.0f;
    void wetSync() {
        while (wetAt.size() < trail.size()) wetAt.push_back(time);   // (far down the body: under the lake)
        while (wetAt.size() > trail.size()) wetAt.pop_back();
    }
    void wetUpdate() {
        wetSync();
        if (head.y < -8.0f) headWetAt = time;
        for (std::size_t k = 0; k < trail.size(); ++k)
            if (trail[k].y < -8.0f) wetAt[k] = time;
    }
    Vec3 restHead{0, 0, 0}, restHeading{0, 0, -1}, restCrown{0, 1, 0};   // (where it lies asleep: the head and the way it points; the body hangs from it)
    bool relaxing = false;   // (after coming home: the body still settling into its hang)
    std::vector<Vec3> relaxDir, relaxTo;   // (the way each part of the body leads away from the one before it: as it lay, and as it hangs)
    std::vector<float> relaxLen;
    // Asleep in the middle of the lake: the head pitched, the island level on it at the middle of the lake, and the head's top at the island just under the water.
    void rest() {
        pickSeat();
        seatOn(std::abs(seat) / (beast.headLength * kWormScale));   // (the seat that was picked)
        heading = {0.0f, std::sin(seatSlope), -std::cos(seatSlope)};
        crown = {0.0f, std::cos(seatSlope), std::sin(seatSlope)};
        head = {0, rideAt(), 0};
        jaw = pace = 0.0f;
        for (int k = 0; k < 2; ++k) {   // (so that the island comes to the middle exactly)
            layTrail();
            ride();
            head = head - carried;
        }
        vel = {0.0f, 0.0f, 0.0f}, airW = yawRate = pitchRate = accel = 0.0f, wasAbove = false, homeStage = 0;
        head.y -= 1.4f;   // (the island's foot is a metre under the top of the head: the top is then 0.4 m under the water, and the island's own ground stands out of it)
        layTrail();
        ride();
        restHead = head, restHeading = heading, restCrown = crown;
    }
    // The island is on the head, always: wherever the head is, and as the head is turned.
    void ride(float dt = 1.0f / 60.0f) {
        const worm::Pose p = pose();
        const Vec3 p0 = Vec3{p.point[0].x, p.point[0].y, p.point[0].z} * kWormScale, p1 = Vec3{p.point[1].x, p.point[1].y, p.point[1].z} * kWormScale;
        // Exactly the frame the skin shader puts the skull in (wormFrame, z < 0): from the first spine point, along the first stretch, its up square to that.
        // Anything else - the way it swims, say - is not where the head is drawn, and the island would sit beside it.
        const Vec3 pz = normalize(p1 - p0), pu0{p.up[0].x, p.up[0].y, p.up[0].z};
        const Vec3 py = normalize(pu0 - pz * dot(pu0, pz));
        // The island lies on the skull's own surface where it sits: its up is that surface's normal (the top falls towards the nose by seatSlope), and it is fast to the head.
        const Vec3 n = py * std::cos(seatSlope) - pz * std::sin(seatSlope), back = pz * std::cos(seatSlope) + py * std::sin(seatSlope);
        carried = p0 + pz * seat + py * skull - n * 1.0f;   // (the foot a metre under the top of the plates)
        hooked = true;
        tilt = 1.0f;
        isleZ = normalize(back);
        isleY = normalize(n - isleZ * dot(n, isleZ));
        isleX = normalize(cross(isleY, isleZ));
        isleAt = carried;
        if (std::getenv("MC_TRACE")) {   // (development) the skull's real top, from the mesh, placed as the shader places it: how far is the island's foot from it
            static int top = -2;
            if (top == -2) {
                top = -1;
                const float zs = -0.33f * beast.headLength;
                for (std::size_t k = 0; k < beast.vertices.size(); ++k) {
                    const worm::Vertex& v = beast.vertices[k];
                    if (((v.kind >> 8) & 0xFFu) != 0u || (v.kind & 0xFFu) != 0u || std::abs(v.at.z - zs) > 0.04f * beast.headLength || std::abs(v.at.x) > 0.12f * beast.radius) continue;
                    if (top < 0 || v.at.y > beast.vertices[static_cast<std::size_t>(top)].at.y) top = static_cast<int>(k);
                }
            }
            if (top >= 0) {
                const Vec3 a = beast.vertices[static_cast<std::size_t>(top)].at;
                const Vec3 b0{p.point[0].x, p.point[0].y, p.point[0].z}, b1{p.point[1].x, p.point[1].y, p.point[1].z};
                const Vec3 back = normalize(b1 - b0);
                Vec3 up{p.up[0].x, p.up[0].y, p.up[0].z};
                up = normalize(up - back * dot(up, back));
                const Vec3 right = cross(up, back);
                const Vec3 world = (b0 + back * a.z + right * a.x + up * a.y) * kWormScale;
                logMessage("seat %.3f top %.3f skull %.3f off %.3f", static_cast<double>(time), static_cast<double>(a.y * kWormScale), static_cast<double>(skull), static_cast<double>(length(world - carried)));
            }
        }
        if (std::getenv("MC_TRACE")) logMessage("trace %.6f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f", static_cast<double>(time), static_cast<double>(head.x), static_cast<double>(head.y), static_cast<double>(head.z), static_cast<double>(carried.x), static_cast<double>(carried.y), static_cast<double>(carried.z), static_cast<double>(pz.x), static_cast<double>(pz.y), static_cast<double>(pz.z));   // (development)
    }

    void start(bool wasDamaged) {
        damaged = wasDamaged;
        ship.build(damaged);
        integrity = damaged ? 50.0f : 100.0f;
        act = Act::Peace;
        actAt = 0.0f;
        armed = true;
        stir = disturb = shake = red = 0.0f;
        coolDown = 0.0f;
        for (Vec4& w : waves) w = {0, 0, -1e6f, 0};
        spray.clear();
        flies.clear();
        for (int i = 0; i < 16; ++i)
            flies.push_back({{rng.range(-22.0f, 22.0f), rng.range(8.0f, 34.0f), rng.range(-22.0f, 22.0f)}, {0, 0, 0}, rng.unit()});
        if (beast.headLength > 0.0f && !beast.vertices.empty()) rest();
    }
    void go(Act a) {
        act = a, actAt = 0.0f;
        logMessage("worm: t %.1f act %d head %.0f %.0f %.0f heading %.2f %.2f %.2f", static_cast<double>(time), static_cast<int>(a), static_cast<double>(head.x), static_cast<double>(head.y), static_cast<double>(head.z), static_cast<double>(heading.x), static_cast<double>(heading.y), static_cast<double>(heading.z));
    }
    // The trap: the one who comes to the island is swum out to.
    void trigger(bool force = false) {
        if (act != Act::Peace || (coolDown > 0.0f && !force)) return;
        armed = false;
        vel = {0.0f, 0.0f, 0.0f}, pace = 0.0f, yawRate = pitchRate = accel = airW = 0.0f;
        relaxing = false, wasAbove = false, homeStage = 0, exitAt = entryAt = Vec3{head.x, 0.0f, head.z}, entryTime = -1e9f;
        // it leaps the way it lies, turned towards the prey as far as a wide turn allows
        const Vec3 t = prey();
        const float restYaw = yawOf(restHeading);
        aimYaw = std::hypot(t.x - head.x, t.z - head.z) > 40.0f ? restYaw + clampf(std::remainder(std::atan2(t.x - head.x, -(t.z - head.z)) - restYaw, kTau), -0.7f, 0.7f) : restYaw;
        ring(isleAt, 1.0f);
        go(Act::Stir);
    }
    Vec3 prey() const { return lureOn ? lure : Vec3{-380.0f, 12.0f, 260.0f}; }
    Vec3 mouth() const { return head + heading * (beast.headLength * kWormScale * 0.55f); }

    void crawl(Vec3 toward, float speed, float turn, float dt) {
        const Vec3 want = normalize(toward - head);
        const float c = clampf(dot(heading, want), -1.0f, 1.0f), ang = std::acos(c);
        // (the turning itself comes and goes gently, as a whole - its axis too, not only its rate: when what it goes for changes, the head's turn must not change plane
        // at once, or the skull and the island on it, sixty metres out on the lever, jump. The gain is low enough that it does not swing past what it turns to.)
        Vec3 axis = cross(heading, want);
        if (length(axis) < 1e-3f) axis = cross(heading, Vec3{0.0f, 1.0f, 0.0f}) + Vec3{1e-4f, 0, 0};
        axis = normalize(axis);
        const Vec3 spinWant = ang > 1e-3f ? axis * std::min(turn, ang) : Vec3{0, 0, 0};
        spin = spin + (spinWant - spin) * (1.0f - std::exp(-dt / 0.25f));
        if (const float w = length(spin); w > 1e-5f) {
            const Vec3 k = spin * (1.0f / w);
            const float a = w * dt, ca = std::cos(a), sa = std::sin(a);
            heading = normalize(heading * ca + cross(k, heading) * sa + k * (dot(k, heading) * (1.0f - ca)));
        }
        pace = approach(pace, speed, 0.7f, dt);
        head += heading * (pace * dt);
        // (its crown stays upward as far as the way it goes allows)
        const Vec3 was = crown;
        crown += Vec3{0.0f, 1.2f * dt * (1.0f - heading.y * heading.y), 0.0f};   // (the less so the steeper it points: straight up or down there is no upward to keep to, and the crown would spin)
        crown -= heading * dot(crown, heading);
        crown = length(crown) > 0.05f ? normalize(crown) : was;
        if (trail.empty() || length(head - trail.front()) > 12.0f) trail.push_front(head), wetSync(), wetAt.push_front(headWetAt);
        const std::size_t most = static_cast<std::size_t>(beast.length * kWormScale / 12.0f) + 24;
        while (trail.size() > most) trail.pop_back();
    }

    // Where its body lies: along the way its head has been.
    worm::Pose pose() const {
        worm::Pose p;
        p.step = beast.length / static_cast<float>(worm::kSpinePoints - 1);
        const float step = p.step * kWormScale;
        // The way it has gone is a row of points twelve metres apart; the body lies along a smooth curve through them (and through the head, leaving the way the head
        // points), not along the chords: along the chords the head's direction would jump every time a point is laid.
        // (A cubic through the points, each leaving the way the points on either side of it lie, and as long as the stretch it crosses: the points are not
        // evenly spaced - the newest is as near as the head has come since the last was laid - and a curve that took them for even would swing out, a little
        // more or less each time one is laid: the head's frame, and the island on it, would step.)
        std::vector<Vec3> ctl, dense;
        std::vector<float> ctlW, denseW;   // (the seconds each has been out of the lake; -1 while it is under it)
        const bool told = wetAt.size() == trail.size();
        auto outFor = [&](const Vec3& at, float since) { return at.y < -8.0f ? -1.0f : time - since; };
        ctl.push_back(head);
        ctlW.push_back(outFor(head, headWetAt));
        for (std::size_t k = 0; k < trail.size(); ++k)
            if (length(trail[k] - ctl.back()) > (ctl.size() == 1 ? 6.0f : 0.5f)) ctl.push_back(trail[k]), ctlW.push_back(outFor(trail[k], told ? wetAt[k] : time));
        std::vector<Vec3> dir(ctl.size());
        dir[0] = heading * -1.0f;
        for (std::size_t i = 1; i < ctl.size(); ++i) dir[i] = normalize(ctl[std::min(i + 1, ctl.size() - 1)] - ctl[i - 1] + Vec3{1e-6f, 0, 0});
        dense.reserve(ctl.size() * 6);
        dense.push_back(head);
        denseW.push_back(ctlW[0]);
        for (std::size_t i = 0; i + 1 < ctl.size(); ++i) {
            const Vec3 p1 = ctl[i], p2 = ctl[i + 1];
            const float L = length(p2 - p1);
            const Vec3 m1 = dir[i] * L, m2 = dir[i + 1] * L;
            const int n = std::max(2, static_cast<int>(std::ceil(L / 2.5f)));
            for (int k = 1; k <= n; ++k) {
                const float u = static_cast<float>(k) / static_cast<float>(n), u2 = u * u, u3 = u2 * u;
                dense.push_back(p1 * (2.0f * u3 - 3.0f * u2 + 1.0f) + m1 * (u3 - 2.0f * u2 + u) + p2 * (-2.0f * u3 + 3.0f * u2) + m2 * (u3 - u2));
                denseW.push_back(u < 0.5f ? ctlW[i] : ctlW[i + 1]);
            }
        }
        std::size_t seg = 0;
        float gone = 0.0f;
        Vec3 a = head, up = crown;
        for (int i = 0; i < worm::kSpinePoints; ++i) {
            const float want = step * static_cast<float>(i);
            Vec3 b = seg < dense.size() ? dense[seg] : a + Vec3{0, -1.0f, 0};
            while (seg < dense.size() && gone + length(b - a) < want) {
                gone += length(b - a);
                a = b;
                if (++seg < dense.size()) b = dense[seg];
            }
            const float len = length(b - a);
            const Vec3 at = seg < dense.size() && len > 1e-3f ? a + (b - a) * ((want - gone) / len) : a + Vec3{0, -(want - gone), 0};
            const Vec3 back = normalize(at - (i ? Vec3{p.point[i - 1].x, p.point[i - 1].y, p.point[i - 1].z} * kWormScale : head + heading * step));   // (the first: from a length ahead)
            const Vec3 across = up - back * dot(up, back);
            if (length(across) > 0.05f) up = normalize(across);
            p.point[i] = {at.x / kWormScale, at.y / kWormScale, at.z / kWormScale, at.y > -8.0f ? (studio ? 500.0f : (seg < denseW.size() ? std::max(denseW[seg], 0.0f) : 0.0f)) : -1.0f};   // (how long it has been out: from when it was last in)
            p.up[i] = {up.x, up.y, up.z, 0.0f};
        }
        // The skull is drawn in the frame of the first stretch (head to the second point). That stretch lies straight back from the head, the way the head points: from
        // the curve it would turn a little, now more now less, each time the first point behind the head is passed - and a skull sixty metres across swings its island with it.
        {
            const Vec3 back = heading * -1.0f, at0{p.point[0].x, p.point[0].y, p.point[0].z};
            const Vec3 at1 = at0 + back * (step / kWormScale);
            p.point[1] = {at1.x, at1.y, at1.z, p.point[1].w};
        }
        return p;
    }

    void splash(Vec3 at, float wide, int n, float force) {
        for (int i = 0; i < n && spray.size() < 24000; ++i) {
            const float a = kTau * rng.unit(), r = wide * (0.6f + 0.7f * rng.unit());
            const Vec3 out{std::sin(a), 0, std::cos(a)};
            spray.push_back({at + out * r + Vec3{0, rng.range(0.0f, 4.0f), 0}, out * (force * rng.range(0.1f, 0.6f)) + Vec3{0, force * rng.range(0.25f, 1.3f), 0},
                             time - rng.range(0.0f, 0.1f), rng.range(2.0f, 5.5f), rng.range(2.0f, 9.0f), rng.range(2.0f, 7.0f), rng.range(0.3f, 0.75f), rng.unit()});
        }
    }

    void ring(Vec3 at, float hard) {
        waves[waveNext] = {at.x, at.z, time, hard};
        waveNext = (waveNext + 1) % 24;
    }
    // The CPU's copy of the lake's rings (the shader's lakeWave), for what is thrown up at the walls.
    float waveAt(Vec2 p) const {
        float h = 0.0f;
        for (const Vec4& w : waves) {
            const float age = time - w.z;
            if (w.w <= 0.0f || age < 0.0f || age > 100.0f) continue;
            const float d = std::max(std::hypot(p.x - w.x, p.y - w.y), 1.0f), R = 110.0f * age, fade = w.w * (1.0f - smoothstep(70.0f, 100.0f, age));
            for (int back = 0; back < 2; ++back) {
                if (back == 1 && R < 4486.0f) break;
                const float off = d - (back == 0 ? R : 8972.0f - R);
                if (std::abs(off) > 420.0f) continue;
                h += 7.0f * fade * std::exp(-off * off / 28900.0f) * std::sqrt(300.0f / (300.0f + R)) * (back == 0 ? 1.0f : 0.6f) * std::sin(off * 0.052f);
            }
        }
        return h;
    }
    bool moving() const { return act != Act::Peace; }

    // ---------------------------------------------------------------------------------------------------------------------------------------------------------------
    // The attack. One piece of motion, from the sleeping worm back to the sleeping worm, and nothing in it is placed by hand: the head is flown (a speed and a heading,
    // both changed only through smoothed rates), the body is the path the head has left, and every turn the head makes, in the plan or in the vertical, is no tighter than
    // five of its own diameters.
    //   Stir/Rise  the head comes up out of the lake the way it lies (nose up, the body hanging under it), speeds up smoothly along its own heading, the body streaming out
    //              of the water after it, and the jaw opens; it bends a little towards the prey, no more than a turn that wide allows
    //   Strike     the gravity takes it: a parabola, over the prey, with the mouth open
    //   Drag       it goes into the lake, and pulls out of the dive in one wide curve
    //   Home       out of the dive at once, and up to the surface in one wide curve, slower and slower; there only the island is seen, level on the head as it lies,
    //              the head itself just under the water and the neck and body hanging from it as they hang when it sleeps. In that pose, which does not change, it goes
    //              to the middle: slowly, on a wide turn, with next to no wake, and stops there exactly as it lay
    //   Peace      the body sinks back into its hang (slowly, under the water); two minutes later it can be woken again
    // ---------------------------------------------------------------------------------------------------------------------------------------------------------------
    static float yawOf(Vec3 h) { return std::atan2(h.x, -h.z); }
    static float pitchOf(Vec3 h) { return std::asin(clampf(h.y, -1.0f, 1.0f)); }
    static Vec3 dirOf(float yaw, float pitch) { const float c = std::cos(pitch); return {std::sin(yaw) * c, std::sin(pitch), -std::cos(yaw) * c}; }
    static float mod2pi(float a) { a = std::fmod(a, kTau); return a < 0.0f ? a + kTau : a; }
    float headDia() const { return 2.0f * beast.radius * kWormScale; }
    float turnR() const { return 4.5f * headDia(); }   // (the tightest curve the head is asked for anywhere: about four head diameters, the body bending a little wider than that)
    float surfY() const { return restHead.y; }          // (the height of the head's middle when the top of the skull is at the water)

    // The shortest way, a turn, a straight and a turn, of radius `r`, from where the head is to where it must be (plan only; angles as yawOf). `first` is the way to turn
    // now: +1 to the left, -1 to the right, 0 straight on.
    struct Dub { int first = 0; float total = 1e9f; };
    static Dub dubins(float x0, float z0, float yaw0, float x1, float z1, float yaw1, float r) {
        const float dx = (x1 - x0) / r, dy = -(z1 - z0) / r, d = std::hypot(dx, dy), ph = std::atan2(dy, dx);
        const float al = mod2pi((kPi * 0.5f - yaw0) - ph), be = mod2pi((kPi * 0.5f - yaw1) - ph);
        const float sa = std::sin(al), sb = std::sin(be), ca = std::cos(al), cb = std::cos(be), cab = std::cos(al - be);
        Dub best;
        auto word = [&](int a, int b, float t, float p, float q) {   // (a: the way of the first turn, b: of the last; +1 left)
            if (t > kTau - 0.06f) t = 0.0f;   // (a hair the wrong side of straight on is not a whole turn)
            if (q > kTau - 0.06f) q = 0.0f;
            const float total = (t + p + q) * r;
            if (!(total < best.total) || !std::isfinite(total)) return;
            best.total = total;
            best.first = t > 0.01f ? a : (p > 0.01f ? 0 : b);
        };
        {   // left, straight, left
            const float p2 = 2.0f + d * d - 2.0f * cab + 2.0f * d * (sa - sb), t1 = std::atan2(cb - ca, d + sa - sb);
            if (p2 >= 0.0f) word(1, 1, mod2pi(t1 - al), std::sqrt(p2), mod2pi(be - t1));
        }
        {   // right, straight, right
            const float p2 = 2.0f + d * d - 2.0f * cab + 2.0f * d * (sb - sa), t1 = std::atan2(ca - cb, d - sa + sb);
            if (p2 >= 0.0f) word(-1, -1, mod2pi(al - t1), std::sqrt(p2), mod2pi(-be + t1));
        }
        {   // left, straight, right
            const float p2 = -2.0f + d * d + 2.0f * cab + 2.0f * d * (sa + sb);
            if (p2 >= 0.0f) {
                const float p = std::sqrt(p2), t0 = std::atan2(-ca - cb, d + sa + sb) - std::atan2(-2.0f, p);
                word(1, -1, mod2pi(t0 - al), p, mod2pi(t0 - mod2pi(be)));
            }
        }
        {   // right, straight, left
            const float p2 = d * d - 2.0f + 2.0f * cab - 2.0f * d * (sa + sb);
            if (p2 >= 0.0f) {
                const float p = std::sqrt(p2), t0 = std::atan2(ca + cb, d - sa - sb) - std::atan2(2.0f, p);
                word(-1, 1, mod2pi(al - t0), p, mod2pi(be - t0));
            }
        }
        return best;
    }

    // The last curve home: from level, at depth, up to the head's own pitch, at the middle. Where it starts, and the way along the lake it runs.
    float finalR() const { return turnR() * 1.1f; }
    Vec3 flatRest() const { return normalize(Vec3{restHeading.x, 0.0f, restHeading.z} + Vec3{1e-6f, 0.0f, 0.0f}); }
    float finalRise() const { return finalR() * (1.0f - std::cos(seatSlope)); }
    float finalRun() const { return finalR() * std::sin(seatSlope); }
    Vec3 finalStart() const { return restHead - flatRest() * finalRun() + Vec3{0.0f, -finalRise(), 0.0f}; }
    float bottomY() const { return finalStart().y; }   // (how deep the dive is taken: where the curve up to the surface begins)
    Vec3 finalAt(float theta) const {   // the point of the last curve where its tangent is `theta` above level
        const float R = finalR();
        return restHead + flatRest() * (R * (std::sin(theta) - std::sin(seatSlope))) + Vec3{0.0f, R * (std::cos(seatSlope) - std::cos(theta)), 0.0f};
    }

    static constexpr float kExit = 86.0f, kLaunch = 12.0f * kDegree, kCruise = 50.0f, kTraverse = 28.0f, kRiseEnd = 0.3f, kDragV = 55.0f;   // (m/s along the way out; the angle of the climb; the speed of the long turn)
    float airW = 0.0f, yawRate = 0.0f, pitchRate = 0.0f, accel = 0.0f;
    float aimYaw = 0.0f, homeTotal = 1.0f, finalT = 0.0f, finalV0 = 1.0f, finalClock = 0.0f, relaxT = 0.0f, ringClock = 0.0f;
    Vec3 vel{0.0f, 0.0f, 0.0f}, finalErr{0.0f, 0.0f, 0.0f}, finalErrV{0.0f, 0.0f, 0.0f};
    int homeStage = 0;   // 0 up to the surface, 1 round to the line to the middle, 2 along it and stop, 3 settle
    std::vector<Vec3> neckLoc;   // (the neck: where each part of it is from the head, in the head's own frame: right, up, forward)
    std::deque<Vec3> spine;      // (and the path the end of the neck has gone, which the rest of the body lies along)
    Vec3 arcOrigin{0.0f, 0.0f, 0.0f}, Bpos{0.0f, 0.0f, 0.0f}, Bhead{0.0f, 0.0f, -1.0f};
    Vec3 settleV{0.0f, 0.0f, 0.0f};
    float settleYawV = 0.0f;
    float arcYaw = 0.0f, arcTheta0 = 0.0f, settleClock = 0.0f, homeV = 0.0f;
    static constexpr float kLead = 900.0f;   // (metres of straight line before the last curve: it comes to it lined up)
    bool wasAbove = false;
    Vec3 exitAt{0.0f, 0.0f, 0.0f}, entryAt{0.0f, 0.0f, 0.0f};
    float entryTime = -1e9f;

    // How much of gravity the head is under: nothing in the water, all of it clear of it; it changes no faster than a second and a half, so the head's path has no corner in it.
    void airUpdate(float dt) {
        const float h = head.y - surfY();
        // (up: not until it is high enough and has the speed for a curve as wide as it must be - at the top of the arc the radius of the curve is the speed across it squared over g)
        const float want = vel.y > 0.0f ? smoothstep(150.0f, 200.0f, h) * smoothstep(0.93f, 0.99f, pace / kExit) : smoothstep(40.0f, 130.0f, h);
        airW += clampf(want - airW, -dt * 1.6f, dt * 0.45f);   // (it takes gravity on slowly, and lets it go as the water takes the head)
    }
    // Keeps the crown upward (no roll): where the island is level, it is level.
    void crownUpdate(float dt, float tau) {
        const Vec3 up{0.0f, 1.0f, 0.0f};
        Vec3 t = up - heading * dot(up, heading);
        if (length(t) < 0.2f) return;
        t = normalize(t);
        crown += (t - crown) * (1.0f - std::exp(-dt / tau));
        crown -= heading * dot(crown, heading);
        crown = length(crown) > 0.05f ? normalize(crown) : t;
    }
    // One step of the head: the turns it is asked for (rad/s, yaw and pitch), the speed it is asked for, and gravity by how clear of the water it is. Every one of them
    // goes in through a smoothing, so that the head's heading, its speed and its turning have no jumps: it has no more than a gentle change of any of them at any time.
    float yawSlew = 0.0f;
    void flyStep(float yawWant, float pitchWant, float vWant, float aMax, float dt) {
        float yaw = yawOf(heading), pitch = pitchOf(heading);
        const float lim = std::max(pace, 0.5f) / (turnR() * 1.02f), tot = std::hypot(yawWant * std::cos(pitch), pitchWant);
        if (tot > lim) yawWant *= lim / tot, pitchWant *= lim / tot;
        const float k1 = 1.0f - std::exp(-dt / 1.4f);
        if (yawSlew > 0.0f) yawRate += clampf(yawWant * (1.0f - airW) - yawRate, -yawSlew * dt, yawSlew * dt);   // (the head is far from the point that is steered: how fast the turn comes and goes is how hard it is thrown about)
        else yawRate += (yawWant * (1.0f - airW) - yawRate) * k1;
        pitchRate += (pitchWant * (1.0f - airW) - pitchRate) * k1;
        yaw += yawRate * dt, pitch = clampf(pitch + pitchRate * dt, -1.2f, 1.2f);
        const float aWant = clampf((vWant - pace) / 2.5f, -aMax, aMax) * (1.0f - airW);
        accel += (aWant - accel) * (1.0f - std::exp(-dt / 1.2f));
        const Vec3 powered = dirOf(yaw, pitch) * std::max(pace + accel * dt, 0.0f), ball = vel + Vec3{0.0f, -9.81f * dt, 0.0f}, was = vel;
        vel = powered + (ball - powered) * airW;
        head += (was + vel) * (0.5f * dt);
        pace = length(vel);
        if (pace > 0.05f) heading = normalize(vel);
        crownUpdate(dt, 0.5f);
    }
    void leaveTrail() {   // (the head leaves a point every twelve metres)
        if (trail.empty() || length(head - trail.front()) > 12.0f) trail.push_front(head), wetSync(), wetAt.push_front(headWetAt);
        const std::size_t most = static_cast<std::size_t>(beast.length * kWormScale / 12.0f) + 24;
        while (trail.size() > most) trail.pop_back();
    }

    void encounter(float dt) {
        actAt += dt;
        const float flat = std::hypot(lure.x - isleAt.x, lure.z - isleAt.z);
        // The trap: not on seeing the island, only on coming to it. It sets itself again once whoever came has gone well away.
        if (act == Act::Peace && flat > 250.0f) armed = true;
        if (act == Act::Peace && armed && lureOn && flat < 130.0f) trigger();
        disturb = approach(disturb, act == Act::Stir ? 1.0f : act == Act::Rise || act == Act::Strike || act == Act::Drag ? 0.7f : 0.0f, act == Act::Stir ? 1.4f : 4.0f, dt);
        if (act == Act::Peace) coolDown = std::max(0.0f, coolDown - dt);
        const bool wasAboveNow = head.y > surfY() + 20.0f;
        switch (act) {
            case Act::Stir:   // it wakes: up out of the water, the way it lies, faster and faster, the jaw coming open
            case Act::Rise: {
                airUpdate(dt);
                const float yawWant = clampf(0.4f * std::remainder(aimYaw - yawOf(heading), kTau), -1.0f, 1.0f);
                flyStep(yawWant, 1.0f * (kLaunch - pitchOf(heading)), kExit * (act == Act::Stir ? smoothstep(0.0f, 1.2f, actAt) : 1.0f), 17.0f, dt);   // (the pitch comes down as fast as a curve that wide allows, the speed goes up as fast as it can be borne)
                jaw = approach(jaw, 0.95f, 2.2f, dt);
                if (act == Act::Stir && head.y > surfY() + 60.0f) go(Act::Rise), shake = 0.15f;
                if (airW > 0.97f) go(Act::Strike);
                break;
            }
            case Act::Strike:   // over the prey, with the mouth open, and down by gravity alone
                airUpdate(dt);
                flyStep(0.0f, 0.0f, kExit, 9.0f, dt);
                jaw = approach(jaw, head.y - surfY() < 50.0f && vel.y < 0.0f ? 0.35f : 0.95f, 1.6f, dt);
                if (head.y - surfY() < 24.0f && vel.y < 0.0f) go(Act::Drag);
                if (actAt > 60.0f) go(Act::Drag);
                break;
            case Act::Drag: {   // into the lake, and out of the dive in one wide curve at the depth it has to be
                airUpdate(dt);
                const float d = std::max(head.y - bottomY() - 0.85f * pace, 0.0f);   // (the pitch is turned with a lag: the curve is begun that much sooner, so that it comes out level at the depth)
                const float pitchD = -std::min(std::acos(clampf(1.0f - d / finalR(), -1.0f, 1.0f)), 0.52f);
                flyStep(0.0f, 0.5f * (pitchD - pitchOf(heading)), kDragV, 6.0f, dt);   // (it keeps its speed while the rest of it is still coming down: the tail follows where the head went, and has to be pulled into the lake)
                jaw = approach(jaw, 0.0f, 3.0f, dt);
                bool tailUp = false;
                for (const Vec3& p : trail) if (p.y > -70.0f) { tailUp = true; break; }
                if ((airW < 0.05f && head.y < bottomY() + 20.0f && std::abs(pitchOf(heading)) < 0.015f && pace < kDragV + 3.0f && !tailUp) || actAt > 120.0f) {
                    homeStage = 0, finalClock = -1.0f;
                    go(Act::Home);
                }
                break;
            }
            case Act::Home: {
                red = approach(red, 0.0f, 1.0f, dt);
                jaw = approach(jaw, 0.0f, 1.0f, dt);
                lureCarried = false;
                airUpdate(dt);
                const Vec3 f = flatRest(), q = finalStart();
                if (homeStage == 0) {   // up out of the dive: one wide curve from level, at the depth the neck needs, to the head's own pitch at the surface, slower and slower; the path made of time exactly, and the little that the head is off it taken out as it goes
                    if (finalClock < 0.0f) {   // the curve is begun from where the head is, and the way it goes (not from where it should be: so that nothing of it is taken out later, to bend the neck)
                        finalClock = 0.0f;
                        arcYaw = yawOf(heading), arcTheta0 = std::min(pitchOf(heading), seatSlope - 0.05f);
                        arcOrigin = head;
                        finalV0 = std::max(pace, 6.0f);
                        finalT = finalR() * (seatSlope - arcTheta0) / (0.5f * (finalV0 + kRiseEnd));
                    }
                    finalClock += dt;
                    const float u = clampf(finalClock / finalT, 0.0f, 1.0f);
                    const float s = finalT * (kRiseEnd * u + (finalV0 - kRiseEnd) * (u - u * u * u + 0.5f * u * u * u * u));
                    const float theta = clampf(arcTheta0 + s / finalR(), arcTheta0, seatSlope);
                    const Vec3 at = arcOrigin + Vec3{std::sin(arcYaw), 0.0f, -std::cos(arcYaw)} * (finalR() * (std::sin(theta) - std::sin(arcTheta0))) + Vec3{0.0f, finalR() * (std::cos(arcTheta0) - std::cos(theta)), 0.0f};
                    const Vec3 before = head;
                    head = at;
                    vel = (head - before) * (1.0f / dt);
                    pace = length(vel);
                    heading = dirOf(arcYaw, theta);
                    crownUpdate(dt, 0.4f);
                    yawRate = pitchRate = accel = 0.0f;
                    if (u >= 1.0f) {   // at the surface: the neck is what the path behind the head is, for as far as it is the curve; that, from here, is fixed to the head (in its own frame), and the body goes on from its end
                        heading = dirOf(arcYaw, seatSlope);
                        const float yaw = arcYaw;
                        const Vec3 right{std::cos(yaw), 0.0f, std::sin(yaw)}, fwd{std::sin(yaw), 0.0f, -std::cos(yaw)};
                        float along = 0.0f;
                        std::size_t n = 0;
                        Vec3 was = head;
                        while (n < trail.size() && along < finalR() * seatSlope) along += length(trail[n] - was), was = trail[n], ++n;
                        n = std::max<std::size_t>(n, 2);
                        neckLoc.clear();
                        for (std::size_t k = 0; k < n; ++k) {
                            const Vec3 d = trail[k] - head;
                            neckLoc.push_back({dot(d, right), d.y, dot(d, fwd)});
                        }
                        spine.assign(trail.begin() + static_cast<std::ptrdiff_t>(n), trail.end());
                        const Vec3 b = trail[n - 1];
                        Bpos = b, Bhead = dirOf(yaw, 0.0f);
                        vel = Bhead * pace;
                        yawRate = pitchRate = accel = 0.0f;
                        homeStage = 1;
                        homeTotal = 0.0f, homeV = pace;
                    }
                } else if (homeStage <= 2) {   // on the surface, with the head level as it sleeps: the point where the neck ends (and the body goes on from) is what is steered, under the water
                    const Vec3 crownWas = crown;
                    head = Bpos, heading = Bhead;
                    const float yaw0 = yawOf(Bhead);
                    const Vec3 right0{std::cos(yaw0), 0.0f, std::sin(yaw0)}, fwd0{std::sin(yaw0), 0.0f, -std::cos(yaw0)}, lastN = neckLoc.back();
                    const Vec3 off = right0 * lastN.x + Vec3{0.0f, lastN.y, 0.0f} + fwd0 * lastN.z;   // (from the head to the neck's end)
                    if (homeStage == 1) {   // round, as wide as it may, to face the middle, and in; slowing so as to stop a little short of it
                        const Vec3 tB = restHead + off;
                        const float dB = std::hypot(tB.x - Bpos.x, tB.z - Bpos.z);
                        const float err = std::remainder(std::atan2(tB.x - Bpos.x, -(tB.z - Bpos.z)) - yaw0, kTau);
                        const float yawWant = (err < 0.0f ? -1.0f : 1.0f) * std::min(0.05f, 0.8f * std::sqrt(2.0f * 0.004f * std::abs(err)));
                        homeV = std::min(homeV + 1.0f * dt, kTraverse);
                        const float vWant = std::min(homeV, 0.4f + std::sqrt(2.0f * 0.4f * std::max(dB - 60.0f, 0.0f)));   // (slowing as a steady brake would)
                        yawSlew = 0.004f;
                        flyStep(yawWant, 0.6f * (0.0f - pitchOf(heading)), vWant, 1.0f, dt);
                        yawSlew = 0.0f;
                        const float dy = clampf(tB.y - head.y, -1.5f * dt, 1.5f * dt);   // (the little it is too high or low: the whole of it lifted, slowly, so that no part of the body bends)
                        head.y += dy;
                        for (Vec3& p : spine) p.y += dy;
                        if ((dB < 160.0f && pace < 1.5f) || actAt > 1500.0f) {   // close enough, and slow: from here it only drifts, sideways, to the middle, as it is (it sleeps facing the way it came)
                            homeStage = 2, settleClock = 0.0f, settleV = vel;
                            const float turn = std::remainder(yawOf(Bhead) - yawOf(restHeading), kTau), c = std::cos(turn), s = std::sin(turn);
                            restHeading = normalize(Vec3{restHeading.x * c - restHeading.z * s, restHeading.y, restHeading.z * c + restHeading.x * s});
                            restCrown = normalize(Vec3{restCrown.x * c - restCrown.z * s, restCrown.y, restCrown.z * c + restCrown.x * s});
                        }
                    } else {   // the drift: the whole of it taken to the middle together, with no hurry and no step in its speed
                        settleClock += dt;
                        const float w = 0.08f;
                        settleV += ((restHead - (Bpos - off)) * (w * w) - settleV * (2.0f * w)) * dt;
                        const Vec3 shift = settleV * dt;
                        for (Vec3& p : spine) p += shift;
                        head = Bpos + shift;
                        vel = settleV, pace = length(vel);
                        if ((length(restHead - (head - off)) < 0.01f && length(settleV) < 0.004f) || settleClock > 240.0f) homeStage = 3;
                    }
                    Bpos = head, Bhead = heading;
                    if (spine.empty() || length(Bpos - spine.front()) > 12.0f) spine.push_front(Bpos);
                    const std::size_t most = static_cast<std::size_t>(beast.length * kWormScale / 12.0f) + 24;
                    while (spine.size() + neckLoc.size() > most) spine.pop_back();
                    crown = crownWas;
                    const float yaw = yawOf(Bhead);
                    const Vec3 right{std::cos(yaw), 0.0f, std::sin(yaw)}, fwd{std::sin(yaw), 0.0f, -std::cos(yaw)}, last = neckLoc.back();
                    head = Bpos - (right * last.x + Vec3{0.0f, last.y, 0.0f} + fwd * last.z);
                    heading = dirOf(yaw, seatSlope);
                    crownUpdate(dt, 0.4f);
                } else {   // arrived: all is as it lay, the body hanging as it does
                    pace = 0.0f, vel = {0.0f, 0.0f, 0.0f};
                    if (true) {
                        head = restHead, heading = restHeading, crown = restCrown;
                        {
                            const std::vector<Vec3> hang = trailTarget();
                            while (trail.size() > hang.size()) trail.pop_back();
                            for (std::size_t i = trail.size(); i < hang.size(); ++i) trail.push_back(hang[i]);
                            relaxDir.assign(trail.size(), Vec3{0.0f, -1.0f, 0.0f}), relaxTo.assign(trail.size(), Vec3{0.0f, -1.0f, 0.0f}), relaxLen.assign(trail.size(), 12.0f);
                            Vec3 was = head, wasHang = head;
                            for (std::size_t i = 0; i < trail.size(); ++i) {
                                relaxLen[i] = std::max(length(trail[i] - was), 1e-3f);
                                relaxDir[i] = (trail[i] - was) * (1.0f / relaxLen[i]);
                                relaxTo[i] = normalize(hang[i] - wasHang + Vec3{1e-7f, 0.0f, 0.0f});
                                was = trail[i], wasHang = hang[i];
                            }
                        }
                        wetSync();
                        relaxing = true, relaxT = 0.0f;
                        go(Act::Peace);
                        coolDown = 120.0f;   // two minutes' rest before it can be woken again
                        homeStage = 0, settleClock = 0.0f;
                    }
                }
                if (homeStage >= 1 && act == Act::Home) {   // (the body, as the neck and what the neck's end has gone through)
                    const float yaw = yawOf(heading);
                    const Vec3 right{std::cos(yaw), 0.0f, std::sin(yaw)}, fwd{std::sin(yaw), 0.0f, -std::cos(yaw)};
                    trail.clear();
                    for (const Vec3& n : neckLoc) trail.push_back(head + right * n.x + Vec3{0.0f, n.y, 0.0f} + fwd * n.z);
                    for (const Vec3& p : spine) trail.push_back(p);
                    wetSync();
                }
                break;
            }
            case Act::Peace:   // lying still
                pace = 0.0f, vel = {0.0f, 0.0f, 0.0f};
                break;
        }
        if (act != Act::Peace && !(act == Act::Home && homeStage >= 1)) leaveTrail();
        if (act == Act::Peace && relaxing) {   // asleep again: the body sinks into its hang, the whole of it turning as one from the way it lay to the way it hangs (every part of it keeps its length, and turns no tighter than it did or than it will)
            relaxT += dt;
            const float u = clampf(relaxT / 110.0f, 0.0f, 1.0f), a = u * u * (3.0f - 2.0f * u);
            Vec3 at = head;
            for (std::size_t i = 0; i < trail.size() && i < relaxDir.size(); ++i) {
                const Vec3 d = relaxDir[i] + (relaxTo[i] - relaxDir[i]) * a;
                at = at + normalize(d + Vec3{1e-7f, 0.0f, 0.0f}) * (relaxLen[i] + (12.0f - relaxLen[i]) * a);
                trail[i] = at;
            }
            if (u >= 1.0f) relaxing = false;
        } else if (act != Act::Peace) relaxing = false;
        wetUpdate();
        ride(dt);
        // Where it goes through the lake: a ring goes out of the place it came out, and of the place it goes in, as often as the lake can show them
        if (act != Act::Peace && wasAboveNow != wasAbove) {
            wasAbove = wasAboveNow;
            (wasAbove ? exitAt : entryAt) = Vec3{head.x, 0.0f, head.z};
            if (!wasAbove) entryTime = time;
            ring(wasAbove ? exitAt : entryAt, 1.0f);
        }
        // The lake: lashed while it moves; once it lies still, two minutes to glass again.
        if (moving()) stir = approach(stir, act == Act::Home ? (homeStage >= 1 ? 0.25f : 0.75f) : 1.0f, act == Act::Home ? 8.0f : 2.0f, dt);
        else stir = std::max(0.0f, stir - dt * 0.75f / 120.0f);
        waveClock -= dt;
        if (moving() && waveClock <= 0.0f) {
            waveClock = 4.0f;
            // (from where the body is going through the lake: out of the place it came out while it comes out, into the place it went in while it goes in, and then from the head)
            const bool in = time - entryTime < 30.0f;
            ring(head.y > surfY() + 20.0f || (!in && !wasAbove && act == Act::Rise) ? exitAt : in ? entryAt : Vec3{head.x, 0.0f, head.z}, act == Act::Home ? (homeStage >= 1 ? 0.12f : 0.4f) : act == Act::Stir ? 0.3f : 0.9f);
        }
        shake = approach(shake, 0.0f, 1.5f, dt);
        if (act == Act::Peace) lureCarried = false;
    }

    void advance(float dt) {
        time += dt;
        clockStep(dt);
        if (frozen) ride(dt);
        else encounter(dt);
        for (Vec4& h : hits) h = {0, 0, 0, 0};
        for (Vec4& h : shade) h = {0, 0, 0, 0};
        if (moving()) {   // where it goes through the water: white, thrown, and running off it
            const worm::Pose p = pose();
            for (int k = 0; k < 16; ++k) {
                const int i = k * (worm::kSpinePoints - 1) / 15;
                const float y = p.point[i].y * kWormScale, R = beast.radius * kWormScale * 1.3f * (k == 0 ? 1.4f : 1.0f - 0.04f * k);
                if (y < 0.0f && y > -300.0f) shade[k] = {p.point[i].x * kWormScale, p.point[i].z * kWormScale, R * 1.5f, (1.0f - smoothstep(140.0f, 300.0f, -y))};
            }
            int n = 0;
            for (int i = 0; i + 1 < worm::kSpinePoints; ++i) {
                const float y0 = p.point[i].y * kWormScale, y1 = p.point[i + 1].y * kWormScale;
                const Vec3 at{p.point[i].x * kWormScale, 0.0f, p.point[i].z * kWormScale};
                const float R = beast.radius * kWormScale * 1.25f;
                if ((y0 > 0.0f) != (y1 > 0.0f) && n < 8) {
                    const float force = clampf(pace / 140.0f, 0.2f, 1.0f);
                    hits[n++] = {at.x, at.z, R, force};
                    splash(at, R, static_cast<int>(dt * 700.0f * force + rng.unit()), 42.0f * force);
                }
                if (y0 > R && rng.chance(dt * 9.0f) && spray.size() < 24000)   // cascading off it
                    spray.push_back({at + Vec3{rng.range(-R, R), y0, rng.range(-R, R)}, {0, -6.0f, 0}, time, std::min(std::sqrt(y0 / 4.9f), 6.0f), rng.range(2.0f, 6.0f), 3.0f, 0.45f, rng.unit()});
            }
            // water running off the island's edges as it rises
            if (isleAt.y > 8.0f)
            {
                // Waterfalls: the lake runs off the island's rim in a dozen streams that keep to their places, and a thin sheet between them.
                const float high = clampf((isleAt.y - 8.0f) / 60.0f, 0.0f, 1.0f) * (1.0f - smoothstep(35.0f, 90.0f, pace));   // (flung off when it is quick; poured when it is slow)
                for (float k = dt * 420.0f * high + rng.unit(); k >= 1.0f && spray.size() < 24000; k -= 1.0f) {
                    const int outlet = static_cast<int>(rng.unit() * 12.0f);
                    const bool stream = rng.chance(0.8f);
                    const float a = stream ? (static_cast<float>(outlet) + 0.3f * std::sin(static_cast<float>(outlet) * 7.0f)) * kTau / 12.0f + rng.range(-0.035f, 0.035f) : kTau * rng.unit();
                    const float edge = Island::edgeAt(a);
                    const float r = edge + rng.range(-3.0f, 3.0f);
                    const Vec3 out = isleX * std::sin(a) + isleZ * std::cos(a);
                    spray.push_back({isleAt + (out * r + isleY * (-4.0f)) * kIsle, out * rng.range(0.5f, 2.5f) + Vec3{0, -4.0f, 0}, time, std::min(std::sqrt(isleAt.y / 4.9f) + 0.5f, 7.0f), rng.range(stream ? 2.5f : 1.5f, stream ? 4.5f : 3.0f), 3.0f, 0.55f, rng.unit()});
                }
            }
        }
        // the lake against its walls
        const float out = std::hypot(player.at.x, player.at.z);
        if (length(player.at) < 4995.0f) {
            const bool nearWall = out > 3300.0f;
            const float around = std::atan2(player.at.x, player.at.z);
            for (float k = dt * 90.0f + rng.unit(); k >= 1.0f && spray.size() < 24000; k -= 1.0f) {
                const float a = nearWall ? around + rng.range(-0.3f, 0.3f) : kTau * rng.unit();
                const Vec3 radial{std::sin(a), 0, std::cos(a)};
                const float r = rng.range(4440.0f, 4482.0f), h = waveAt({radial.x * r, radial.z * r});
                const float energy = std::max(h, 0.0f) / 5.0f + stir * stir * 0.55f;
                if (rng.unit() >= energy) continue;
                const float big = nearWall ? 1.0f : 3.0f;
                for (int i = 0; i < 4; ++i)
                    spray.push_back({radial * r + Vec3{rng.range(-9.0f, 9.0f), rng.range(0.0f, 3.0f), rng.range(-9.0f, 9.0f)},
                                     radial * -rng.range(0.0f, 9.0f) + Vec3{0, rng.range(6.0f, 16.0f) + rng.range(0.0f, 26.0f) * std::min(energy, 1.0f), 0}, time, rng.range(1.6f, 4.0f),
                                     rng.range(2.0f, 6.0f) * big, rng.range(2.0f, 6.0f) * big, rng.range(0.3f, 0.6f), rng.unit()});
            }
        }
        // the sea against the hull, near the eye
        if (std::abs(out - 5000.0f) < 1500.0f && player.at.y < 900.0f && length(player.at) > 4995.0f) {
            const float around = std::atan2(player.at.x, player.at.z);
            for (float k = dt * 46.0f + rng.unit(); k >= 1.0f && spray.size() < 24000; k -= 1.0f) {
                const float a = around + rng.range(-0.22f, 0.22f);
                const Vec3 o{std::sin(a), 0, std::cos(a)};
                const float surge = std::max(0.0f, std::sin(a * 900.0f + time * 0.9f) * std::sin(a * 340.0f - time * 0.6f));
                const int burst = 2 + static_cast<int>(surge * 14.0f);
                for (int i = 0; i < burst; ++i)
                    spray.push_back({o * (5001.0f + rng.range(0.0f, 9.0f)) + Vec3{rng.range(-6.0f, 6.0f), rng.range(0.0f, 4.0f), rng.range(-6.0f, 6.0f)},
                                     o * rng.range(0.0f, 7.0f) + Vec3{0, rng.range(3.0f, 10.0f) + surge * rng.range(8.0f, 30.0f), 0}, time, rng.range(1.5f, 4.0f), rng.range(1.0f, 4.0f), rng.range(1.0f, 4.0f), rng.range(0.25f, 0.55f), rng.unit()});
            }
        }
        std::erase_if(spray, [&](const Drop& d) { return time - d.born > d.life; });
        for (Drop& d : spray) {
            d.go.y -= 9.81f * dt;
            d.go = d.go * std::exp(-0.35f * dt);
            d.at += d.go * dt;
        }
        // butterflies: slow, wandering round the tree; scattered when the water wakes
        for (Fly& f : flies) {
            const Vec3 home = toWorld({14.0f * std::sin(time * 0.11f + f.own * 17.0f), 18.0f + 11.0f * std::sin(time * 0.07f + f.own * 29.0f), 14.0f * std::cos(time * 0.09f + f.own * 41.0f)});
            const float s = f.own * 100.0f;
            Vec3 push{std::sin(time * 1.7f + s) + std::sin(time * 3.1f + s * 2.0f), std::sin(time * 2.3f + s * 3.0f), std::cos(time * 1.9f + s) + std::sin(time * 2.7f + s * 5.0f)};
            if (moving() && act != Act::Home) push += normalize(f.at - isleAt + Vec3{0, 8.0f, 0}) * 14.0f;
            else if (length(home - f.at) > 600.0f) f.at = home, f.go = {};   // (others, that live there)
            else push += (home - f.at) * 0.10f;
            f.go = (f.go + push * (1.6f * dt)) * std::exp(-0.8f * dt);
            f.at += f.go * dt;
            f.at.y = std::max(f.at.y, 3.0f);
        }
    }

    // The player: flown, and kept out of everything solid.
    void fly(Vec3 wish, bool fast, float dt) {
        const float v = player.speed * (fast ? 6.0f : 1.0f);
        const Vec3 move = length(wish) > 0.0f ? normalize(wish) * (v * dt) : Vec3{};
        const int n = std::max(1, static_cast<int>(length(move) / 1.2f) + 1);
        for (int i = 0; i < n; ++i) {
            player.at += move / static_cast<float>(n);
            ship.collide(player.at, 3.0f);
            if (tilt < 0.15f) {
                Vec3 l = toIsle(player.at);
                const float h = island.height(l.x, l.z);
                if (l.y < h + 3.0f && std::hypot(l.x, l.z) < 96.0f && l.y > h - 20.0f) {
                    l.y = h + 3.0f;
                    player.at = toWorld(l);
                }
            }
        }
    }
};

// ---- the drawing --------------------------------------------------------------------------------------------------------------------------------

struct Target {
    GLuint fbo = 0, tex = 0, depthTex = 0, depthRb = 0, colourRb = 0;
    int w = 0, h = 0;
};
using Multisample = void(APIENTRY*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);

GLuint texture(int w, int h, GLint internal, GLenum format, GLenum type) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, type, nullptr);
    const GLint filter = format == GL_DEPTH_COMPONENT ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    return t;
}
Target target(int w, int h, bool depthTexture, int samples, Multisample ms) {
    Target t;
    t.w = w, t.h = h;
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    if (samples > 1) {
        glGenRenderbuffers(1, &t.colourRb);
        glBindRenderbuffer(GL_RENDERBUFFER, t.colourRb);
        ms(GL_RENDERBUFFER, samples, GL_RGBA16F, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t.colourRb);
        glGenRenderbuffers(1, &t.depthRb);
        glBindRenderbuffer(GL_RENDERBUFFER, t.depthRb);
        ms(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT32F, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t.depthRb);
    } else {
        t.tex = texture(w, h, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
        if (depthTexture) {
            t.depthTex = texture(w, h, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t.depthTex, 0);
        }
    }
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) std::fprintf(stderr, "capital: a framebuffer of %dx%d is not whole\n", w, h);
    return t;
}

// A rubber duck, 20 cm long: ellipsoids, its bill and its eyes. Metres, nose along +z, up +y, floating with its waterline at y = 0.
struct DuckVertex { float p[3], n[3], kind; };
void ellipsoid(std::vector<DuckVertex>& v, Vec3 c, Vec3 r, float kind) {
    constexpr int kLat = 16, kLon = 28;
    auto at = [&](int i, int j) {
        const float t = kPi * static_cast<float>(i) / kLat, a = kTau * static_cast<float>(j) / kLon;
        const Vec3 d{std::sin(t) * std::sin(a), std::cos(t), std::sin(t) * std::cos(a)};
        const Vec3 p = c + Vec3{d.x * r.x, d.y * r.y, d.z * r.z};
        const Vec3 n = normalize(Vec3{d.x / r.x, d.y / r.y, d.z / r.z});
        return DuckVertex{{p.x, p.y, p.z}, {n.x, n.y, n.z}, kind};
    };
    for (int i = 0; i < kLat; ++i)
        for (int j = 0; j < kLon; ++j) {
            const DuckVertex a = at(i, j), b = at(i + 1, j), c2 = at(i + 1, j + 1), d = at(i, j + 1);
            v.insert(v.end(), {a, b, c2, a, c2, d});
        }
}
std::vector<DuckVertex> duckMesh() {
    std::vector<DuckVertex> v;
    ellipsoid(v, {0.0f, 0.040f, -0.012f}, {0.062f, 0.052f, 0.088f}, 0.0f);    // the body, a third of it under water
    ellipsoid(v, {0.0f, 0.078f, -0.088f}, {0.030f, 0.030f, 0.042f}, 0.0f);    // the tail, turned up
    ellipsoid(v, {0.0f, 0.118f, 0.052f}, {0.039f, 0.040f, 0.040f}, 0.0f);     // the head
    ellipsoid(v, {0.0f, 0.106f, 0.050f}, {0.030f, 0.036f, 0.034f}, 0.0f);     // (the neck)
    ellipsoid(v, {-0.057f, 0.058f, -0.016f}, {0.012f, 0.032f, 0.058f}, 0.0f); // the wings
    ellipsoid(v, {0.057f, 0.058f, -0.016f}, {0.012f, 0.032f, 0.058f}, 0.0f);
    ellipsoid(v, {0.0f, 0.108f, 0.092f}, {0.021f, 0.008f, 0.028f}, 1.0f);     // the bill
    ellipsoid(v, {-0.027f, 0.129f, 0.075f}, {0.0065f, 0.0065f, 0.0065f}, 2.0f);   // the eyes
    ellipsoid(v, {0.027f, 0.129f, 0.075f}, {0.0065f, 0.0065f, 0.0065f}, 2.0f);
    return v;
}

struct Renderer {
    GLuint box = 0, boxFar = 0, boxDepth = 0, flora = 0, water = 0, spray = 0, steam = 0, beast = 0, sky = 0, shaft = 0, cloud = 0, blur = 0, final_ = 0;
    GLuint duckProg = 0, duckVao = 0, duckVbo = 0;
    GLsizei duckCount = 0;
    GLuint cube = 0, cubeHalf = 0, none = 0, floraVao = 0, floraVbo = 0, flyVao = 0, flyVbo = 0, sprayVao = 0, sprayVbo = 0;
    GLsizei floraCount = 0;
    gfx::Mesh sea, wormMesh;
    std::vector<float> seaRing;   // the radius of each ring of the sea
    Target scene, resolved, refl, shafts, clouds, q1, q2, e1, e2;
    Multisample ms = nullptr;
    int width = 0, height = 0;
    std::size_t drawn = 0;
    bool lamps = true;
    float lampLevel = 1.0f;

    // The walls' surfaces, made once: see kSkinFrag. They stay bound to units 5 to 8.
    bool bakeSkins(const std::string& head) {
        const GLuint bake = program(head + kScreenVert, head + kSkinFrag, "surfaces");
        if (!bake) return false;
        GLuint fbo;
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, 2048, 2048);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glBindVertexArray(none);
        glUseProgram(bake);
        const char* names[4] = {"uSkinMetal", "uSkinMetalB", "uSkinStone", "uSkinStoneB"};
        for (int i = 0; i < 4; ++i) {
            const bool metal = i < 2, masks = i % 2 == 1;
            glActiveTexture(GL_TEXTURE0 + 5u + static_cast<GLenum>(i));
            const GLuint t = texture(2048, 2048, masks ? GL_RGBA8 : GL_RGBA16F, GL_RGBA, masks ? GL_UNSIGNED_BYTE : GL_HALF_FLOAT);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
            glUniform1i(glGetUniformLocation(bake, "uMetal"), metal ? 1 : 0);
            glUniform1i(glGetUniformLocation(bake, "uPass"), masks ? 1 : 0);
            glUniform2f(glGetUniformLocation(bake, "uTile"), metal ? 36.8f : 40.0f, metal ? 37.2f : 36.0f);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8.0f);   // (sharp when seen aslant)
        }
        // and the noise the stains are drawn from
        glActiveTexture(GL_TEXTURE0 + 9u);
        const GLuint n = texture(1024, 1024, GL_R8, GL_RED, GL_UNSIGNED_BYTE);
        glViewport(0, 0, 1024, 1024);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, n, 0);
        glUniform1i(glGetUniformLocation(bake, "uPass"), 2);
        glUniform2f(glGetUniformLocation(bake, "uTile"), 32.0f, 32.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8.0f);
        for (const GLuint p : {box, boxFar}) {
            glUseProgram(p);
            glUniform1i(glGetUniformLocation(p, "uNoise"), 9);
            for (int i = 0; i < 4; ++i) glUniform1i(glGetUniformLocation(p, names[i]), 5 + i);
        }
        glActiveTexture(GL_TEXTURE0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteProgram(bake);
        return true;
    }

    bool start() {
        static const char* cheap = std::getenv("MC_CHEAP");   // (development: how much of the box's surface is worked out, to find what costs)
        const std::string head = std::string("#version 330 core\n") + (cheap ? std::string("#define CHEAP") + cheap + "\n" : std::string()), common = kCommon;
        const std::string vs = head + common + kVertexHead, fs = head + common + kLit;
        box = program(vs + kBoxVert, fs + kBoxFrag, "boxes");
        {   // the same, for what is far: its depth from the corners (the card can then skip what lies behind the inner wall before lighting it)
            const std::string farHead = head + "#define FAR_DEPTH\n";
            boxFar = program(farHead + common + kVertexHead + kBoxVert, farHead + common + kLit + kBoxFrag, "far boxes");
            boxDepth = program(farHead + common + kVertexHead + kBoxDepthVert, head + "out vec4 frag;\nvoid main() { frag = vec4(0.0); }\n", "far boxes, depth");
        }
        flora = program(vs + kFloraVert, fs + kFloraFrag, "flora");
        water = program(vs + kWaterVert, fs + kWaterFrag, "water");
        spray = program(vs + kSprayVert, fs + kSprayFrag, "spray");
        steam = program(vs + kSteamVert, fs + kSteamFrag, "steam");
        duckProg = program(vs + kDuckVert, fs + kDuckFrag, "duck");
        const std::string lib = shaders::worm_skin_glsl;
        beast = program(head + "#define WORM_VERTEX\n" + lib + common + kVertexHead + kWormVert, head + "#define WORM_FRAGMENT\n" + lib + common + kLit + kWormFrag, "worm");
        const std::string screen = head + kScreenVert;
        sky = program(screen, head + common + kSkyFrag, "sky");
        shaft = program(screen, head + common + kShaftFrag, "shafts");
        cloud = program(screen, head + common + kCloudFrag, "clouds");
        blur = program(screen, head + kBlurFrag, "blur");
        final_ = program(screen, head + kFinalFrag, "final");
        ms = reinterpret_cast<Multisample>(SDL_GL_GetProcAddress("glRenderbufferStorageMultisample"));
        if (!box || !flora || !water || !spray || !steam || !duckProg || !beast || !sky || !shaft || !cloud || !blur || !final_ || !ms) return false;
        glGenVertexArrays(1, &none);
        if (!bakeSkins(head)) return false;
        {   // the duck
            const std::vector<DuckVertex> d = duckMesh();
            duckCount = static_cast<GLsizei>(d.size());
            glGenVertexArrays(1, &duckVao);
            glGenBuffers(1, &duckVbo);
            glBindVertexArray(duckVao);
            glBindBuffer(GL_ARRAY_BUFFER, duckVbo);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(d.size() * sizeof(DuckVertex)), d.data(), GL_STATIC_DRAW);
            attribute(0, 3, GL_FLOAT, false, sizeof(DuckVertex), 0);
            attribute(1, 3, GL_FLOAT, false, sizeof(DuckVertex), 12);
            attribute(2, 1, GL_FLOAT, false, sizeof(DuckVertex), 24);
            glBindVertexArray(0);
        }
        // the unit box
        std::vector<float> c;
        for (int axis = 0; axis < 3; ++axis)
            for (const float s : {-0.5f, 0.5f}) {
                const int a = (axis + 1) % 3, b = (axis + 2) % 3;
                const float corner[6][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
                for (const auto& k : corner) {
                    float p[3], n[3] = {0, 0, 0};
                    p[axis] = s, p[a] = k[0], p[b] = k[1], n[axis] = s * 2.0f;
                    c.insert(c.end(), {p[0], p[1], p[2], n[0], n[1], n[2]});
                }
            }
        glGenBuffers(1, &cube);
        glBindBuffer(GL_ARRAY_BUFFER, cube);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(c.size() * sizeof(float)), c.data(), GL_STATIC_DRAW);
        {   // and its three faces on the + side, for the far: the shader turns each to the eye's side
            std::vector<float> h;
            for (int axis = 0; axis < 3; ++axis) h.insert(h.end(), c.begin() + (axis * 12 + 6) * 6, c.begin() + (axis * 12 + 12) * 6);
            glGenBuffers(1, &cubeHalf);
            glBindBuffer(GL_ARRAY_BUFFER, cubeHalf);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(h.size() * sizeof(float)), h.data(), GL_STATIC_DRAW);
        }
        // the water: rings round the eye
        std::vector<Vec2> at;
        std::vector<std::uint32_t> index;
        constexpr int kRound = 480;
        int rings = 0;
        for (float r = 0.0f; r < 70000.0f; r = r < 60.0f ? r + 2.5f : r * 1.012f, ++rings) {
            seaRing.push_back(r);
            for (int i = 0; i < kRound; ++i) at.push_back({r * std::cos(kTau * static_cast<float>(i) / kRound), r * std::sin(kTau * static_cast<float>(i) / kRound)});
        }
        for (int j = 0; j + 1 < rings; ++j)
            for (int i = 0; i < kRound; ++i) {
                const auto a = static_cast<std::uint32_t>(j * kRound + i), b = static_cast<std::uint32_t>(j * kRound + (i + 1) % kRound);
                index.insert(index.end(), {a, b, a + kRound, b, b + kRound, a + kRound});
            }
        const gfx::Attribute layout[] = {{0, 2, GL_FLOAT, false, 0}};
        sea.create(at.data(), at.size() * sizeof(Vec2), index.data(), index.size(), layout, 1, sizeof(Vec2));
        auto leafArray = [&](GLuint& vao, GLuint& vbo) {
            glGenVertexArrays(1, &vao);
            glGenBuffers(1, &vbo);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            attribute(0, 3, GL_FLOAT, false, sizeof(Leaf), offsetof(Leaf, p));
            attribute(1, 3, GL_FLOAT, false, sizeof(Leaf), offsetof(Leaf, n));
            attribute(2, 2, GL_FLOAT, false, sizeof(Leaf), offsetof(Leaf, uv));
            attribute(3, 2, GL_FLOAT, false, sizeof(Leaf), offsetof(Leaf, kind));
        };
        leafArray(floraVao, floraVbo);
        leafArray(flyVao, flyVbo);
        glGenVertexArrays(1, &sprayVao);
        glGenBuffers(1, &sprayVbo);
        glBindVertexArray(sprayVao);
        glBindBuffer(GL_ARRAY_BUFFER, sprayVbo);
        attribute(0, 4, GL_FLOAT, false, 24, 0, 1);
        attribute(1, 2, GL_FLOAT, false, 24, 16, 1);
        glBindVertexArray(0);
        return true;
    }

    void load(Scene& s) {
        s.beast = worm::build(5u, std::getenv("MC_WORMLEN") ? static_cast<float>(std::atof(std::getenv("MC_WORMLEN"))) : 29500.0f, 1000.0f, 1.0f);   // (seven sections of plates were 7200; twenty more make 27)
        logMessage("the worm: %zu sections (rings of plates) make its length of %.0f units", s.beast.lips.size(), static_cast<double>(s.beast.length));   // (the same segment as before - 7200 over 79 - and twenty more of them)
        s.pickSeat();
        s.island.curve = s.seatCurve;
        s.island.fit(s.beast, kWormScale, s.seat / kWormScale, s.skull / kWormScale, s.seatSlope);
        {
            std::string r;
            char b[32];
            for (int k = 0; k < 12; ++k) {
                const float a = kTau * static_cast<float>(k) / 12.0f;
                std::snprintf(b, sizeof b, " %.2f", static_cast<double>(s.island.reachAt(a) / s.island.edgeAt(a)));
                r += b;
            }
            std::string g;
            for (int k = 0; k < 12; ++k) {
                const float a = kTau * static_cast<float>(k) / 12.0f, e = s.island.edgeAt(a);
                for (float f : {0.8f, 1.0f, 1.2f}) {
                    bool ok = false;
                    const float t = s.island.fitAt(e * f * std::sin(a), e * f * std::cos(a), &ok);
                    std::snprintf(b, sizeof b, ok ? " %.1f" : " --", static_cast<double>(t * 0.4f));
                    g += b;
                }
                g += " |";
            }
            logMessage("skull top (m, vs the island foot) at 0.8/1.0/1.2 rims, every 30 deg: %s", g.c_str());
            logMessage("the skirt's reach, in rims, every 30 degrees round (0 = towards the neck, 180 = towards the snout):%s", r.c_str());
        }
        s.island.build();
        glBindBuffer(GL_ARRAY_BUFFER, floraVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(s.island.v.size() * sizeof(Leaf)), s.island.v.data(), GL_STATIC_DRAW);
        floraCount = static_cast<GLsizei>(s.island.v.size());
        const gfx::Attribute layout[] = {{0, 3, GL_FLOAT, false, offsetof(worm::Vertex, at)}, {1, 3, GL_FLOAT, false, offsetof(worm::Vertex, normal)},
                                         {2, 2, GL_FLOAT, false, offsetof(worm::Vertex, uv)}, {3, 4, GL_UNSIGNED_BYTE, false, offsetof(worm::Vertex, kind)}};
        uploadWorks(s.ship);   // (the whole of the works is on the card from the start: nothing is sent while the camera goes through)
        wormMesh.create(s.beast.vertices.data(), s.beast.vertices.size() * sizeof(worm::Vertex), s.beast.indices.data(), s.beast.indices.size(), layout, 4, sizeof(worm::Vertex));
    }

    // The works: all of them, packed, in a few great buffers; each region its own vertex array pointing into one.
    std::vector<GLuint> worksVbos, worksVaos;
    int worksMade = -1;
    void worksVao(capital::Region& r) {
        worksVaoOf(r, r.vao, cube);
        worksVaoOf(r, r.vaoFar, cubeHalf);
    }
    void worksVaoOf(capital::Region& r, unsigned& vao, GLuint shape) {
        glGenVertexArrays(1, &vao);
        worksVaos.push_back(vao);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, shape);
        attribute(0, 3, GL_FLOAT, false, 24, 0);
        attribute(1, 3, GL_FLOAT, false, 24, 12);
        glBindBuffer(GL_ARRAY_BUFFER, r.vbo);
        const std::size_t base = static_cast<std::size_t>(r.first) * sizeof(capital::Packed);
        attribute(2, 3, GL_FLOAT, false, sizeof(capital::Packed), base + offsetof(capital::Packed, o), 1);
        attribute(3, 3, GL_HALF_FLOAT, false, sizeof(capital::Packed), base + offsetof(capital::Packed, ax), 1);
        attribute(4, 3, GL_HALF_FLOAT, false, sizeof(capital::Packed), base + offsetof(capital::Packed, ay), 1);
        attribute(5, 3, GL_HALF_FLOAT, false, sizeof(capital::Packed), base + offsetof(capital::Packed, az), 1);
        attribute(6, 4, GL_UNSIGNED_BYTE, true, sizeof(capital::Packed), base + offsetof(capital::Packed, colour), 1);
        attribute(7, 1, GL_UNSIGNED_BYTE, false, sizeof(capital::Packed), base + offsetof(capital::Packed, mat), 1);
        glBindVertexArray(0);
    }
    void uploadWorks(capital::Ship& ship) {
        for (GLuint v : worksVaos) glDeleteVertexArrays(1, &v);
        for (GLuint b : worksVbos) glDeleteBuffers(1, &b);
        worksVaos.clear(), worksVbos.clear();
        constexpr std::size_t kCap = std::size_t{1} << 20;
        std::vector<capital::Packed> staging;
        staging.reserve(kCap);
        std::vector<capital::Region*> pending;
        auto flush = [&] {
            if (staging.empty()) return;
            GLuint vbo = 0;
            glGenBuffers(1, &vbo);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(staging.size() * sizeof(capital::Packed)), staging.data(), GL_STATIC_DRAW);
            worksVbos.push_back(vbo);
            for (capital::Region* r : pending) r->vbo = vbo, worksVao(*r);
            pending.clear();
            staging.clear();
        };
        for (capital::Region& r : ship.regions) {
            if (staging.size() + r.gpu.size() > kCap) flush();
            r.first = static_cast<int>(staging.size());
            r.capacity = r.count;
            staging.insert(staging.end(), r.gpu.begin(), r.gpu.end());
            pending.push_back(&r);
            r.gpu.clear();
            r.gpu.shrink_to_fit();
            r.dirty = false;
        }
        flush();
        worksMade = ship.worksMade;
    }
    // A region the worm's strike took boxes from: its new ones where its old ones were (never more of them).
    void refreshWorks(capital::Region& r) {
        r.count = std::min(static_cast<int>(r.gpu.size()), r.capacity);
        for (int l = 0; l < capital::kLods; ++l) r.lod[l] = std::min(r.lod[l], r.count);
        if (r.count > 0) {
            glBindBuffer(GL_ARRAY_BUFFER, r.vbo);
            glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(static_cast<std::size_t>(r.first) * sizeof(capital::Packed)), static_cast<GLsizeiptr>(static_cast<std::size_t>(r.count) * sizeof(capital::Packed)), r.gpu.data());
        }
        r.gpu.clear();
        r.gpu.shrink_to_fit();
        r.dirty = false;
    }

    void upload(Chunk& c) {
        if (!c.vao) {
            glGenVertexArrays(1, &c.vao);
            glGenBuffers(1, &c.vbo);
            glBindVertexArray(c.vao);
            glBindBuffer(GL_ARRAY_BUFFER, cube);
            attribute(0, 3, GL_FLOAT, false, 24, 0);
            attribute(1, 3, GL_FLOAT, false, 24, 12);
            glBindBuffer(GL_ARRAY_BUFFER, c.vbo);
            attribute(2, 3, GL_FLOAT, false, sizeof(Box), offsetof(Box, o), 1);
            attribute(3, 3, GL_FLOAT, false, sizeof(Box), offsetof(Box, ax), 1);
            attribute(4, 3, GL_FLOAT, false, sizeof(Box), offsetof(Box, ay), 1);
            attribute(5, 3, GL_FLOAT, false, sizeof(Box), offsetof(Box, az), 1);
            attribute(6, 4, GL_UNSIGNED_BYTE, true, sizeof(Box), offsetof(Box, colour), 1);
            attribute(7, 1, GL_FLOAT, false, sizeof(Box), offsetof(Box, mat), 1);
            glBindVertexArray(0);
        }
        glBindBuffer(GL_ARRAY_BUFFER, c.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(c.boxes.size() * sizeof(Box)), c.boxes.data(), GL_STATIC_DRAW);
        c.uploaded = static_cast<int>(c.boxes.size());
        Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const Box& b : c.boxes) {
            const Vec3 h{0.5f * (std::abs(b.ax.x) + std::abs(b.ay.x) + std::abs(b.az.x)), 0.5f * (std::abs(b.ax.y) + std::abs(b.ay.y) + std::abs(b.az.y)),
                         0.5f * (std::abs(b.ax.z) + std::abs(b.ay.z) + std::abs(b.az.z))};
            lo = minv(lo, b.o - h), hi = maxv(hi, b.o + h);
        }
        if (!c.boxes.empty()) c.centre = (lo + hi) * 0.5f, c.radius = length(hi - lo) * 0.5f;
    }
    static void forget(Chunk& c) {
        if (c.vao) glDeleteVertexArrays(1, &c.vao), glDeleteBuffers(1, &c.vbo);
        c.vao = c.vbo = 0;
    }

    void size(int w, int h) {
        if (w == width && h == height) return;
        for (Target* t : {&scene, &resolved, &refl, &shafts, &clouds, &q1, &q2, &e1, &e2}) {
            if (t->fbo) glDeleteFramebuffers(1, &t->fbo);
            if (t->tex) glDeleteTextures(1, &t->tex);
            if (t->depthTex) glDeleteTextures(1, &t->depthTex);
            if (t->depthRb) glDeleteRenderbuffers(1, &t->depthRb);
            if (t->colourRb) glDeleteRenderbuffers(1, &t->colourRb);
            *t = {};
        }
        width = w, height = h;
        static const int samples = std::getenv("MC_SAMPLES") ? std::atoi(std::getenv("MC_SAMPLES")) : 4;   // (development)
        scene = target(w, h, false, samples, ms);
        resolved = target(w, h, true, 1, ms);
        refl = target(w / 2, h / 2, true, 1, ms);
        shafts = target(w / 2, h / 2, false, 1, ms);
        clouds = target(w / 2, h / 2, false, 1, ms);
        q1 = target(w / 4, h / 4, false, 1, ms);
        q2 = target(w / 4, h / 4, false, 1, ms);
        e1 = target(w / 12, h / 12, false, 1, ms);
        e2 = target(w / 12, h / 12, false, 1, ms);
    }

    Mat4 relVp;
    Vec3 anchorNow{0, 0, 0}, headNow{0, 0, 0};   // (what the vertex shaders place things by: see island::Eye)
    void common(GLuint p, const Scene& s, const Mat4& vp, Vec3 eye, float mirror, float far_) {
        glUseProgram(p);
        auto loc = [&](const char* n) { return glGetUniformLocation(p, n); };
        (void)vp;
        glUniformMatrix4fv(loc("uViewProj"), 1, GL_FALSE, relVp.m);
        glUniform3f(loc("uAnchor"), anchorNow.x, anchorNow.y, anchorNow.z);
        glUniform3f(loc("uHead"), headNow.x, headNow.y, headNow.z);
        glUniform3f(loc("uEye"), eye.x, eye.y, eye.z);
        glUniform3f(loc("uSun"), s.lightDir.x, s.lightDir.y, s.lightDir.z);   // (the light that is up: the sun, or the moon: the columns through the holes are its)
        glUniform3f(loc("uSunDir"), s.sunDir.x, s.sunDir.y, s.sunDir.z);
        glUniform3f(loc("uMoonDir"), s.moonDir.x, s.moonDir.y, s.moonDir.z);
        glUniform3f(loc("uLightCol"), s.lightCol.x, s.lightCol.y, s.lightCol.z);
        glUniform1f(loc("uNight"), s.night);
        glUniform1f(loc("uTwilight"), s.twilight);
        glUniform1f(loc("uHourAngle"), s.hourAngle);
        glUniform1f(loc("uSkyClock"), s.skyClock);
        glUniform1f(loc("uTime"), s.time);
        glUniform1f(loc("uFcoef"), 1.0f / std::log2(far_ + 1.0f));
        Vec4 b[9], u[9], sh[9];
        int n = 0;
        for (const capital::Breach& k : s.ship.breaches)
            if (k.open && n < 9) b[n] = {k.dir, k.angle}, u[n] = {k.u, k.turn}, sh[n] = {k.elong, k.a1, k.a2, k.f1}, ++n;
        glUniform1i(loc("uBreaches"), n);
        glUniform4fv(loc("uBreach"), n, &b[0].x);
        glUniform4fv(loc("uBreachU"), n, &u[0].x);
        glUniform4fv(loc("uBreachS"), n, &sh[0].x);
        glUniform1f(loc("uDisturb"), s.disturb);
        glUniform4fv(loc("uHit"), 8, &s.hits[0].x);
        glUniform4fv(loc("uShade"), 16, &s.shade[0].x);
        glUniform1f(loc("uMirror"), mirror);
        glUniform1f(loc("uStudio"), s.studio ? (s.studioDetect ? 2.0f : 1.0f) : 0.0f);
        glUniform1f(loc("uStudioY"), std::getenv("MC_DETECTY") ? static_cast<float>(std::atof(std::getenv("MC_DETECTY"))) : 0.0f);   // (development: the height the test counts from; the water's own is 0)
        const Basis look = basisFromYawPitch(s.player.yaw, s.player.pitch);
        const Vec3 nose = s.player.at - look.y * 1.8f, way = look.forward();
        glUniform3f(loc("uHeadAt"), nose.x, nose.y, nose.z);
        glUniform3f(loc("uHeadWay"), way.x, way.y, way.z);
        glUniform3f(loc("uHeadSide"), look.x.x, look.x.y, look.x.z);
        {
            const float at = length(s.player.at);   // (the headlights fade with the radius; no switch)
            glUniform1f(loc("uHeadOn"), lamps ? lampLevel * smoothstep(4430.0f, 4520.0f, at) * (1.0f - smoothstep(4990.0f, 5060.0f, at)) : 0.0f);
        }
        const Vec3 tree = s.toWorld({0.0f, 24.0f, 0.0f});
        glUniform3f(loc("uTree"), tree.x, tree.y, tree.z);
        glUniform3f(loc("uIsle"), s.isleAt.x, s.isleAt.y, s.isleAt.z);
        glUniform1f(loc("uStir"), s.stir);
        glUniform4fv(loc("uWave"), 24, &s.waves[0].x);
        glUniform4fv(loc("uWake"), 96, &s.wake[0].x);
        glUniform4fv(loc("uWakeB"), 96, &s.wakeB[0].x);
    }

    // A region of the works: as much of it as can be seen from `gap` metres (a box while its middle measure is two pixels or more: less would shimmer).
    float seePix = 0.002f;   // the angle two pixels of the target being drawn take
    void drawRegion(capital::Region& r, float gap, float mirror, bool distant) {
        static const float seeK = std::getenv("MC_SEEK") ? static_cast<float>(std::atof(std::getenv("MC_SEEK"))) : 0.0f;   // (development: the threshold, tried)
        const float need = gap * (seeK > 0.0f ? seeK : seePix);
        int n = r.count;
        for (int l = 0; l < capital::kLods; ++l)
            if (capital::kLodSize[l] <= need) {
                n = std::min(r.lod[l], r.count);
                break;
            }
        if (n <= 0) return;
        glBindVertexArray(distant ? r.vaoFar : r.vao);
        glDrawArraysInstanced(GL_TRIANGLES, 0, distant ? 18 : 36, static_cast<GLsizei>(n));
        if (mirror < 0.5f) drawn += static_cast<std::size_t>(n), (distant ? drawnFar : drawnNear) += static_cast<std::size_t>(n);
    }
    std::size_t drawnFar = 0, drawnNear = 0;

    // Everything solid, as seen by this eye.
    void things(Scene& s, const Mat4& vp, Vec3 eye, float mirror, float far_) {
        Frustum f;
        f.fromViewProj(vp);
        common(box, s, vp, eye, mirror, far_);
        auto draw = [&](Chunk& c) {
            if (c.boxes.empty()) return;
            if (c.uploaded != static_cast<int>(c.boxes.size())) upload(c);
            if (!f.testSphere(c.centre, c.radius)) return;
            const float d = length(c.centre - eye);
            if (c.radius < d * 0.012f) return;   // (smaller than two thirds of a degree across: gone)
            glBindVertexArray(c.vao);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 36, static_cast<GLsizei>(c.boxes.size()));
            if (mirror < 0.5f) drawn += c.boxes.size();
        };
        if (s.studio) draw(s.plane);
        else {
            for (Chunk& c : s.ship.fixed) draw(c);
            // All of the works, from anywhere: a box is drawn while its middle measure is two pixels or more (the rest would be less than a pixel, and shimmer).
            if (s.ship.worksMade != worksMade) uploadWorks(s.ship);
            // Near first, with the exact depth; then the far, whose depth comes from the corners, so that what the inner wall hides costs nothing.
            static std::vector<std::pair<float, capital::Region*>> distant;
            distant.clear();
            // How far the air lets anything be seen from here (as through() in the shaders has it): past the distance at which the brightest wall is
            // less than half a step of the screen's 256 (1/512 of itself), nothing of it can be seen, and it is not sent.
            const float reachAir = 34000.0f, seenTo = reachAir * std::log(512.0f);
            markPass("works: before");
            for (capital::Region& r : s.ship.regions) {
                if (r.dirty) refreshWorks(r);
                if (r.count == 0 || r.vao == 0 || !f.testSphere(r.centre, r.radius)) continue;
                const Vec3 nearest{std::clamp(eye.x, r.lo.x, r.hi.x), std::clamp(eye.y, r.lo.y, r.hi.y), std::clamp(eye.z, r.lo.z, r.hi.z)};
                const float gap = length(nearest - eye);   // (to the box it all lies in: nearer ones the sphere would count are not near)
                if (gap > seenTo) continue;
                static const float oldReach = std::getenv("MC_OLDREACH") ? 760.0f : 1e9f;   // (development: only what the streamed works drew, to compare)
                if (gap > oldReach) continue;
                static const float nearTo = std::getenv("MC_NEARTO") ? static_cast<float>(std::atof(std::getenv("MC_NEARTO"))) : 6.0f;
                if (gap > nearTo) distant.push_back({gap, &r});
                else drawRegion(r, gap, mirror, false);
            }
            markPass("works: near regions");
            if (!distant.empty()) {
                std::sort(distant.begin(), distant.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                // first only how near each is, then lit only where it is the nearest: through the wall's gaps the decks stand one behind another, and
                // each would be lit in full before the next hid it
                // (the lake's picture is small and soft, its pixels cheap: it is drawn once, nearest first, without the first pass)
                if (mirror < 0.5f) {
                    common(boxDepth, s, vp, eye, mirror, far_);
                    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                    for (const auto& [gap, r] : distant) drawRegion(*r, gap, 1.0f, true);
                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    glDepthMask(GL_FALSE);
                    glDepthFunc(GL_LEQUAL);
                }
                markPass("works: depth");
                common(boxFar, s, vp, eye, mirror, far_);
                for (const auto& [gap, r] : distant) drawRegion(*r, gap, mirror, true);
                markPass("works: lit");
                glDepthFunc(GL_LESS);
                glDepthMask(GL_TRUE);
            }
        }
        if (length(eye) < 4995.0f || mirror > 0.5f || s.studio) {
            common(flora, s, vp, eye, mirror, far_);
            auto placed = [&](Vec3 x, Vec3 y, Vec3 z, Vec3 o) {
                Mat4 m;
                m.m[0] = x.x, m.m[1] = x.y, m.m[2] = x.z, m.m[4] = y.x, m.m[5] = y.y, m.m[6] = y.z;
                m.m[8] = z.x, m.m[9] = z.y, m.m[10] = z.z, m.m[12] = o.x, m.m[13] = o.y, m.m[14] = o.z;
                glUniformMatrix4fv(glGetUniformLocation(flora, "uIsland"), 1, GL_FALSE, m.m);
            };
            placed(s.isleX * kIsle, s.isleY * kIsle, s.isleZ * kIsle, s.isleAt);
            if (length(eye - s.isleAt) < 3500.0f || mirror > 0.5f) {
                glBindVertexArray(floraVao);
                glDrawArrays(GL_TRIANGLES, 0, floraCount);
            }
            if (length(eye - s.isleAt) < 900.0f && mirror < 0.5f) {   // the butterflies, near only
                std::vector<Leaf> w;
                for (const Scene::Fly& fly : s.flies) {
                    const Vec3 fwd = normalize(Vec3{fly.go.x, 0.0f, fly.go.z} + Vec3{0.001f, 0, 0}), side = normalize(cross(fwd, {0, 1, 0}));
                    const float flap = 0.9f * std::sin(s.time * 11.0f + fly.own * 50.0f);
                    for (const float hand : {-1.0f, 1.0f}) {
                        const Vec3 tip = side * (hand * std::cos(flap) * 0.55f) + Vec3{0, std::sin(flap) * 0.55f, 0};
                        const Vec3 a = fly.at - fwd * 0.28f, b = a + tip, c = fly.at + fwd * 0.28f + tip, d = fly.at + fwd * 0.28f, n{0, 1, 0};
                        const Leaf A{a, n, {0, 0}, 5, fly.own}, B{b, n, {1, 0}, 5, fly.own}, C{c, n, {1, 1}, 5, fly.own}, D{d, n, {0, 1}, 5, fly.own};
                        w.insert(w.end(), {A, B, C, A, C, D});
                    }
                }
                // (their wind is their own: the flora's sway carries their number here)
                for (Leaf& l : w) l.sway *= 0.001f;
                placed({1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0});   // (they are where they are)
                glBindVertexArray(flyVao);
                glBindBuffer(GL_ARRAY_BUFFER, flyVbo);
                glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(w.size() * sizeof(Leaf)), w.data(), GL_STREAM_DRAW);
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(w.size()));
            }
        }
        if (s.duckShow && !s.studio && mirror < 0.5f) {
            common(duckProg, s, vp, eye, mirror, far_);
            glUniformMatrix4fv(glGetUniformLocation(duckProg, "uModel"), 1, GL_FALSE, s.duckModel.m);
            glBindVertexArray(duckVao);
            glDrawArrays(GL_TRIANGLES, 0, duckCount);
        }
        if (s.head.y > -450.0f) {
            common(beast, s, vp, eye, mirror, far_);
            auto loc = [&](const char* n) { return glGetUniformLocation(beast, n); };
            const worm::Pose p = s.pose();
            static Mat4 joints[worm::kJoints];
            worm::joints(s.beast, s.jaw, s.time, joints);
            const worm::Look& l = s.beast.look;
            auto v3 = [&](const char* n, Vec3 v) { glUniform3f(loc(n), v.x, v.y, v.z); };
            glUniform1f(loc("uScale"), kWormScale);
            glUniform1f(loc("uWormR"), s.beast.radius);
            glUniform4fv(loc("uWormPoint"), worm::kSpinePoints, &p.point[0].x);
            glUniform4fv(loc("uWormUp"), worm::kSpinePoints, &p.up[0].x);
            glUniform1f(loc("uWormStep"), p.step);
            glUniform1f(loc("uWormSpeed"), 1e6f);
            glUniformMatrix4fv(loc("uWormJoint"), worm::kJoints, GL_FALSE, joints[0].m);
            v3("uWormDark", l.dark), v3("uWormLight", l.light), v3("uWormSheen", l.sheen), v3("uWormLamp", l.lamp), v3("uWormSeam", l.seam);
            v3("uWormWays", {l.scales, l.lines, l.rust});
            glUniform1f(loc("uWormOwn"), 0.37f);
            glUniform1f(loc("uWormJaw"), s.jaw);
            glUniform2f(loc("uWormPulse"), s.time, s.jaw);
            wormMesh.draw();
        }
    }

    void full(GLuint p, const Target& t) {
        glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
        glViewport(0, 0, t.w, t.h);
        glUseProgram(p);
        glBindVertexArray(none);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    void bind(GLuint p, const char* name, int unit, GLuint tex) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform1i(glGetUniformLocation(p, name), unit);
        glActiveTexture(GL_TEXTURE0);
    }

    // The picture is worked out at a fraction of the screen's size and stretched to it, the fraction found from what the card takes (a 4K screen is
    // eight million pixels, each of them the sea or a wall to light): down while a frame takes longer than the refresh of a good screen, and back up when
    // there is room. In steps, and not often, so that it is not seen. (A headset's eyes are drawn whole.)
    float scale = 1.0f;
    GLuint timer[3] = {0, 0, 0};
    int timerAt = 0, framesSeen = 0, sinceChange = 0;
    double gpuMs = 0.0;
    void adapt(bool windowed) {
        static const char* pinned = std::getenv("MC_SCALE");
        if (pinned) { scale = static_cast<float>(std::atof(pinned)); return; }
        if (!windowed) return;   // (A headset's eyes are drawn whole: shrinking them made the dome overhead a smear of big pixels.)
        const double kWant = 1000.0 / 72.0;
        ++sinceChange;
        if (framesSeen > 3) {
            GLuint64 ns = 0;
            glGetQueryObjectui64v(timer[(timerAt + 2) % 3], 0x8866 /* GL_QUERY_RESULT */, &ns);
            const double ms = static_cast<double>(ns) * 1e-6;
            gpuMs = gpuMs == 0.0 ? ms : gpuMs + (ms - gpuMs) * 0.08;
        }
        if (sinceChange < (gpuMs > kWant * 1.3 ? 12 : 45) || framesSeen < 20) return;
        float next = scale;
        if (gpuMs > kWant * 1.04) next = scale - 0.0625f;
        else if (gpuMs < kWant * 0.62 * scale && scale < 1.0f) next = scale + 0.0625f;   // (what it would take at the next step up, guessed from the pixels)
        next = std::clamp(next, 0.4f, 1.0f);
        if (next != scale) logMessage("render scale %.3f -> %.3f (the card takes %.1f ms a frame)", static_cast<double>(scale), static_cast<double>(next), gpuMs), scale = next, sinceChange = 0, gpuMs = 0.0;
    }

    // (development: what each pass costs the card, the passes told apart by waiting for each)
    std::map<std::string, double> spent;
    std::chrono::steady_clock::time_point lastT = std::chrono::steady_clock::now();
    void markPass(const char* name) {
        static const bool timed = std::getenv("MC_PASSES") != nullptr;
        if (!timed) return;
        glFinish();
        const auto now = std::chrono::steady_clock::now();
        spent[name] += std::chrono::duration<double, std::milli>(now - lastT).count();
        lastT = now;
    }

    void draw(Scene& s, const island::Eye& view, int fullW, int fullH, GLuint out, float fade) {
        if (fullW < 64 || fullH < 64) return;   // (folded away)
        if (!timer[0]) glGenQueries(3, timer);
        const bool windowed = out == 0;
        adapt(windowed);
        const int w = windowed ? std::max(64, static_cast<int>(static_cast<float>(fullW) * scale) & ~1) : fullW, h = windowed ? std::max(64, static_cast<int>(static_cast<float>(fullH) * scale) & ~1) : fullH;
        timerAt = (timerAt + 1) % 3;
        glBeginQuery(0x88BF /* GL_TIME_ELAPSED */, timer[timerAt]);
        size(w, h);
        const float far_ = 420000.0f, nearD = 0.05f;
        const float tanX0 = view.left, tanX1 = view.right, tanY0 = view.down, tanY1 = view.up, tanY = 0.5f * (tanY1 - tanY0);
        const Vec3 eye = view.at;
        const Basis basis = view.basis;
        const Mat4 proj = mat4Frustum(tanX0, tanX1, tanY0, tanY1, nearD, far_);
        const Mat4 vp = proj * mat4View(basis, eye);   // (for what is culled: in the world's own numbers)
        const Mat4 rel = proj * mat4View(basis, Vec3{0.0f, 0.0f, 0.0f});
        relVp = rel, anchorNow = view.split ? view.anchor : eye, headNow = view.split ? view.head : Vec3{0.0f, 0.0f, 0.0f};
        const float hx = 0.5f * (tanX1 - tanX0), hy = 0.5f * (tanY1 - tanY0), cx = 0.5f * (tanX1 + tanX0), cy = 0.5f * (tanY1 + tanY0);
        const Vec3 rx = basis.x * hx, ry = basis.y * hy, rz = basis.z * -1.0f + basis.x * cx + basis.y * cy;
        const bool within = length(eye) < 4995.0f;
        auto rays = [&](GLuint p, Vec3 x, Vec3 y, Vec3 z) {
            glUniform3f(glGetUniformLocation(p, "uX"), x.x, x.y, x.z);
            glUniform3f(glGetUniformLocation(p, "uY"), y.x, y.y, y.z);
            glUniform3f(glGetUniformLocation(p, "uZ"), z.x, z.y, z.z);
        };
        static int framesT = 0;
        static const bool timed = std::getenv("MC_PASSES") != nullptr;
        auto mark = [&](const char* name) { markPass(name); };
        mark("(before)");
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        if (std::getenv("MC_DRAWN")) {   // (development) how many boxes, every 120 frames
            static int nth = 0;
            if (++nth % 120 == 0) logMessage("drawn %zu boxes (works near %zu, far %zu), %zu cells made again so far (the eye %.0f %.0f %.0f)", drawn, drawnNear, drawnFar, s.ship.reworked_, static_cast<double>(eye.x), static_cast<double>(eye.y), static_cast<double>(eye.z));
        }
        drawn = 0, drawnNear = 0, drawnFar = 0;
        const bool reflect = within && eye.y > 0.0f && !s.studio;
        if (reflect) {   // the lake's picture of what stands round it: the world upside down
            const Mat4 flip = mat4Scale({1.0f, -1.0f, 1.0f});
            glBindFramebuffer(GL_FRAMEBUFFER, refl.fbo);
            glViewport(0, 0, refl.w, refl.h);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glDepthMask(GL_FALSE);
            glDisable(GL_DEPTH_TEST);
            common(sky, s, vp, eye, 1.0f, far_);
            glUniform1f(glGetUniformLocation(sky, "uPixelAngle"), 2.0f * tanY / static_cast<float>(std::max(h, 1)));
            rays(sky, rx, Vec3{ry.x, ry.y, ry.z}, rz);
            glBindVertexArray(none);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glDepthMask(GL_TRUE);
            glEnable(GL_DEPTH_TEST);
            seePix = 4.0f * 2.0f * tanY / static_cast<float>(std::clamp(refl.h, 1, 540));   // (the lake's picture is rippled and soft: its boxes need not be fine)
            relVp = rel * flip, anchorNow = Vec3{eye.x, -eye.y, eye.z}, headNow = Vec3{0.0f, 0.0f, 0.0f};
            things(s, vp * flip, eye, 1.0f, far_);
            relVp = rel, anchorNow = view.split ? view.anchor : eye, headNow = view.split ? view.head : Vec3{0.0f, 0.0f, 0.0f};
        }
        mark("mirror");
        glBindFramebuffer(GL_FRAMEBUFFER, scene.fbo);
        glViewport(0, 0, w, h);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDepthMask(GL_FALSE);
        glDisable(GL_DEPTH_TEST);
        if (s.studio) glClearColor(0.20f, 0.23f, 0.27f, 1.0f), glClear(GL_COLOR_BUFFER_BIT);
        else {
            common(sky, s, vp, eye, 0.0f, far_);
            glUniform1f(glGetUniformLocation(sky, "uPixelAngle"), 2.0f * tanY / static_cast<float>(std::max(h, 1)));
            rays(sky, rx, ry, rz);
            glBindVertexArray(none);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        mark("clear+sky");
        seePix = 2.0f * 2.0f * tanY / static_cast<float>(std::max(fullH, 1));   // (a box is drawn from two pixels of the screen's own lines, whatever the picture is worked out at: thin beams hold the big ones up, and must not go first)
        things(s, vp, eye, 0.0f, far_);
        mark("things");
        // the water over it
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (!s.studio) {
        common(water, s, vp, eye, 0.0f, far_);
        glUniform1f(glGetUniformLocation(water, "uReflect"), reflect ? 1.0f : 0.0f);
        glUniform1f(glGetUniformLocation(water, "uGrain"), 2.0f * tanY / static_cast<float>(h));
        glUniform2f(glGetUniformLocation(water, "uScreen"), static_cast<float>(w), static_cast<float>(h));
        bind(water, "uRefl", 0, refl.tex);
        if (length(eye) < 4480.0f) {   // inside the world a wall stands between the eye and the sea outside: only the rings that reach the lake's far shore are drawn
            const float reach = std::hypot(eye.x, eye.z) + 4500.0f;
            const std::size_t last = std::min<std::size_t>(static_cast<std::size_t>(std::upper_bound(seaRing.begin(), seaRing.end(), reach) - seaRing.begin()), seaRing.size() - 1);
            sea.drawRanges({{0u, static_cast<std::uint32_t>(last * 6 * 480)}});
        } else sea.draw();
        glDepthMask(GL_FALSE);
        if (within) {   // steam over the water
            common(steam, s, vp, eye, 0.0f, far_);
            const Vec3 flat = normalize(Vec3{basis.x.x, 0.0f, basis.x.z});
            glUniform3f(glGetUniformLocation(steam, "uRight"), flat.x, flat.y, flat.z);
            glBindVertexArray(none);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 784);
        }
        }
        mark("water+steam");
        // spray
        {
            struct P { Vec4 at; float a, own; };
            std::vector<P> p;
            p.reserve(s.spray.size());
            for (const Drop& d : s.spray) {
                const float age = s.time - d.born, t = age / d.life;
                if (t < 0.0f || t >= 1.0f) continue;
                p.push_back({{d.at, d.size + d.grow * age}, d.strength * std::min(t * 8.0f, 1.0f) * (1.0f - t), d.own});
            }
            common(spray, s, vp, eye, 0.0f, far_);
            glUniform3f(glGetUniformLocation(spray, "uRight"), basis.x.x, basis.x.y, basis.x.z);
            glUniform3f(glGetUniformLocation(spray, "uUp"), basis.y.x, basis.y.y, basis.y.z);
            glBindVertexArray(sprayVao);
            glBindBuffer(GL_ARRAY_BUFFER, sprayVbo);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(p.size() * sizeof(P)), p.data(), GL_STREAM_DRAW);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(p.size()));
        }
        glDisable(GL_BLEND);
        mark("spray");
        glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved.fbo);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        glDisable(GL_DEPTH_TEST);
        mark("resolve");
        // the light shafts
        common(shaft, s, vp, eye, 0.0f, far_);
        rays(shaft, rx, ry, rz);
        bind(shaft, "uDepth", 0, resolved.depthTex);
        full(shaft, shafts);
        mark("shafts");
        // the storm
        common(cloud, s, vp, eye, 0.0f, far_);
        rays(cloud, rx, ry, rz);
        glUniform1f(glGetUniformLocation(cloud, "uLoD"), out != 0 ? 1.0f : 0.0f);
        bind(cloud, "uDepth", 0, resolved.depthTex);
        full(cloud, clouds);
        mark("clouds");
        // the glow
        auto soft = [&](GLuint from, const Target& to, float sx, float sy, float threshold) {
            glUseProgram(blur);
            glUniform2f(glGetUniformLocation(blur, "uStep"), sx, sy);
            glUniform1f(glGetUniformLocation(blur, "uThreshold"), threshold);
            bind(blur, "uTex", 0, from);
            full(blur, to);
        };
        soft(resolved.tex, q2, 2.0f / static_cast<float>(w), 0.0f, 0.75f);
        soft(q2.tex, q1, 0.0f, 1.5f / static_cast<float>(q1.h), 0.0f);
        soft(q1.tex, e2, 1.5f / static_cast<float>(e1.w), 0.0f, 0.0f);
        soft(e2.tex, e1, 0.0f, 1.5f / static_cast<float>(e1.h), 0.0f);
        mark("bloom");
        glEndQuery(0x88BF);
        ++framesSeen;
        glBindFramebuffer(GL_FRAMEBUFFER, out);
        glViewport(0, 0, fullW, fullH);
        glUseProgram(final_);
        glUniform1f(glGetUniformLocation(final_, "uFade"), fade);
        bind(final_, "uScene", 0, resolved.tex);
        bind(final_, "uShafts", 1, shafts.tex);
        bind(final_, "uClouds", 4, clouds.tex);
        bind(final_, "uSceneDepth", 5, resolved.depthTex);
        glUniform2f(glGetUniformLocation(final_, "uFullSize"), static_cast<float>(w), static_cast<float>(h));
        glUniform2f(glGetUniformLocation(final_, "uCloudSize"), static_cast<float>(clouds.w), static_cast<float>(clouds.h));
        bind(final_, "uBloom", 2, q1.tex);
        bind(final_, "uBloom2", 3, e1.tex);
        glUniform2f(glGetUniformLocation(final_, "uShaftStep"), 1.3f / static_cast<float>(shafts.w), 1.3f / static_cast<float>(shafts.h));
        glUniform1f(glGetUniformLocation(final_, "uExposure"), s.studio ? 0.7f : 1.10f * (1.0f + 0.6f * s.night));
        glUniform1f(glGetUniformLocation(final_, "uRed"), std::max(s.red, 0.0f));
        glUniform1f(glGetUniformLocation(final_, "uDark"), 0.0f);
        glBindVertexArray(none);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        mark("final");
        if (timed && ++framesT % 100 == 0) {
            std::string line;
            for (auto& [k, v] : spent) line += k + " " + std::to_string(v / 100.0).substr(0, 5) + "  ", v = 0.0;
            logMessage("passes, ms a frame: %s", line.c_str());
        }
    }
};

// (the world, below)

}  // namespace

// ---- the world: the camera and its film, the duck, the hands --------------------------------------------------------------------------------------

namespace island {
namespace {

float fract1(float v) { return v - std::floor(v); }
float hash2(float px, float py) {   // (the shader's hash)
    float qx = fract1(px * 0.1031f), qy = fract1(py * 0.1031f), qz = fract1(px * 0.1031f);
    const float d = qx * (qy + 33.33f) + qy * (qz + 33.33f) + qz * (qx + 33.33f);
    qx += d, qy += d, qz += d;
    return fract1((qx + qy) * qz);
}
float noise2(float px, float py) {   // (and its noise)
    const float ix = std::floor(px), iy = std::floor(py);
    float fx = px - ix, fy = py - iy;
    fx = fx * fx * (3.0f - 2.0f * fx), fy = fy * fy * (3.0f - 2.0f * fy);
    const float a = hash2(ix, iy), b = hash2(ix + 1.0f, iy), c = hash2(ix, iy + 1.0f), d = hash2(ix + 1.0f, iy + 1.0f);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

// How high the lake stands at a place: what the water shader's vertices do, for the duck to ride on it.
float lakeHeight(const Scene& s, float x, float z) {
    float h = s.waveAt({x, z});
    const float chop = s.stir * s.stir;
    if (chop > 0.001f) {
        static const float w[3][3] = {{0.83f, 0.55f, 47.0f}, {-0.60f, 0.80f, 71.0f}, {0.20f, -0.98f, 113.0f}};
        for (int i = 0; i < 3; ++i) {
            const float k = kTau / w[i][2], a = (x * w[i][0] + z * w[i][1]) * k - s.time * std::sqrt(9.81f * k) + 2.0f * noise2(x / 160.0f, z / 160.0f);
            h += chop * (0.9f + 0.55f * static_cast<float>(i)) * std::sin(a);
        }
    }
    for (const Vec4& k : s.hits) {
        if (k.w <= 0.0f) continue;
        const float d = std::hypot(x - k.x, z - k.y), R = k.z, u = (d - R * 1.25f) / (R * 0.45f);
        h += k.w * (7.0f * std::exp(-u * u) + 4.0f * std::sin(d * 0.09f - s.time * 7.0f) * std::exp(-d / 260.0f) * smoothstep(R, R * 1.8f, d));
    }
    const float r = std::hypot(x, z);
    if (s.disturb > 0.0f && r < 900.0f) h += s.disturb * (2.2f * std::sin(r * 0.085f - s.time * 4.5f) + 1.3f * std::sin(x * 0.11f + z * 0.07f - s.time * 6.0f)) * std::exp(-r / 420.0f) * smoothstep(70.0f, 130.0f, r);
    return h;
}

constexpr float kFade = 1.4f;   // seconds to dark and back

struct Pose {
    Vec3 at{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f, pitch = 0.0f, fov = 62.0f;
    bool lamps = false;
};
Pose lookFrom(Vec3 at, Vec3 target, float fov, bool lamps = false) {
    Pose p;
    const Vec3 d = normalize(target - at + Vec3{0.0f, 1e-4f, 0.0f});
    p.at = at, p.yaw = std::atan2(d.x, -d.z), p.pitch = std::asin(clampf(d.y, -0.999f, 0.999f)), p.fov = fov, p.lamps = lamps;
    return p;
}
float turnTo(float from, float to, float k) { return from + std::remainder(to - from, kTau) * k; }

// The camera that wanders the works with its headlights: it looks ahead for room and goes where there is most.
struct Wander {
    Vec3 at{0.0f, 4700.0f, 0.0f}, dir{0.0f, 0.0f, -1.0f}, look{0.0f, 0.0f, -1.0f};
    float stuck = 0.0f, gone = 0.0f;
    void reset(Vec3 a, Vec3 d) {
        at = a, dir = normalize(d), look = dir, stuck = gone = 0.0f;
    }
    void step(float dt, const capital::Ship& ship, float speed) {
        static const float yaws[] = {0.0f, 0.2f, -0.2f, 0.45f, -0.45f, 0.8f, -0.8f, 1.2f, -1.2f, 1.8f, -1.8f, 2.6f, -2.6f, 3.14159f};
        static const float pits[] = {0.0f, 0.3f, -0.3f};
        const Vec3 up{0.0f, 1.0f, 0.0f};
        Vec3 side = cross(dir, up);
        side = length(side) > 0.05f ? normalize(side) : Vec3{1.0f, 0.0f, 0.0f};
        const Vec3 upv = normalize(cross(side, dir));
        Vec3 best = dir;
        float bestScore = -1e9f, bestFree = 0.0f;
        for (const float yw : yaws)
            for (const float pt : pits) {
                const Vec3 c = normalize(dir * (std::cos(yw) * std::cos(pt)) + side * (std::sin(yw) * std::cos(pt)) + upv * std::sin(pt));
                float room = 0.0f;
                for (float d = 4.0f; d <= 90.0f; d += 6.0f) {
                    Vec3 q = at + c * d;
                    if (ship.collide(q, 12.0f)) break;
                    room = d;
                }
                const float rr = length(at + c * 36.0f);
                float pen = 0.0f;
                if (rr > 4930.0f) pen += (rr - 4930.0f) * 3.0f;
                if (rr < 4535.0f) pen += (4535.0f - rr) * 3.0f;
                const float score = room + 26.0f * dot(c, dir) - pen;
                if (score > bestScore) bestScore = score, best = c, bestFree = room;
            }
        stuck = bestFree < 14.0f ? stuck + dt : 0.0f;
        dir = normalize(dir + (best - dir) * (1.0f - std::exp(-dt * (bestFree < 24.0f ? 3.5f : 1.5f))));
        const Vec3 was = at;
        at += dir * (speed * (bestFree < 20.0f ? 0.5f : 1.0f) * dt);
        ship.collide(at, 9.0f);
        gone += length(at - was);
        look = normalize(look + (dir - look) * (1.0f - std::exp(-dt * 1.8f)));
    }
};

struct Duck {
    Vec3 pos{-1500.0f, 0.0f, 400.0f};
    float heading = 0.0f, speed = 0.0f, pitch = 0.0f, roll = 0.0f, wakeDist = 0.0f;
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward() const { return {std::sin(heading), 0.0f, -std::cos(heading)}; }
    Vec3 right() const { return {std::cos(heading), 0.0f, std::sin(heading)}; }
};
struct WakePoint { float x, z, born, strength, px, pz; };   // (and the point before it: the stretch between is one piece of the churn)

struct ShotDef { const char* name; float len; };
const ShotDef kShots[] = {{"high circle", 55.0f}, {"along the inner shell", 55.0f}, {"the works, in the headlights", 75.0f}, {"round the island", 50.0f}, {"the light columns", 55.0f},
                          {"low over the lake", 50.0f}, {"the storm outside", 50.0f}, {"in by a great way", 50.0f}, {"up at the holes", 35.0f}, {"the tree", 30.0f},
                          {"the sea from above", 55.0f}, {"down from twenty kilometres", 40.0f}};
constexpr int kShotCount = 12;
// the keys: 2..9 are the first eight, 0 the sea from above (the holes and the tree are the film's only)
int shotOfKey(int key) { return key == 0 ? 10 : key - 2; }

}  // namespace

struct World::Impl {
    Renderer r;
    Scene s;
    std::vector<Chunk> dropped;
    Mode mode = Mode::Film;
    int held = -1, shot = 0;
    float shotT = 0.0f, ease = 0.0f, idleFor = 0.0f, flySpeed = 90.0f, flyBoost = 1.0f;
    bool leaving = false;
    Mode after = Mode::Film;
    // by hand
    Vec3 go{0, 0, 0};
    float fovNow = 62.0f;
    // the duck
    Duck duck;
    std::deque<WakePoint> wakes;
    float carry = 0.0f;
    bool wormCam = false;   // while the worm is up the camera is its own: a cut to a place where it is seen
    float wormSide = 1.0f;
    Vec3 wormAt{0, 0, 0}, wormLook{0, 0, 0};
    float orbitYaw = 0.0f, orbitPitch = 0.0f, orbitIdle = 0.0f, camYaw = 0.0f, camLevel = 0.0f, duckIdle = 0.0f, followSpeed = 0.0f;
    bool duckControlled = false, camStarted = false, visiting = false, visitSeen = false;
    float visitIn = 100.0f, visitFor = 0.0f;   // (the duck, on its own, goes to the island once in a couple of minutes)
    Wander wander;
    float chaseFar = 1.0f;
    float spin = 0.0f;
    Vec3 camSmooth{0, 0, 0};

    void stream(int most) {
        dropped.clear();
        s.ship.stream(s.player.at, most, dropped);
        for (Chunk& c : dropped) Renderer::forget(c);
    }

    // --- the film's shots
    Pose shotPose(int k, float t, float dt) {
        const float len = kShots[k].len, u = t / len;
        const Vec3 isle = s.isleAt;
        switch (k) {
            case 0: {   // inside, a free camera round a circle of a kilometre, two up, looking at the middle
                const float a = 0.7f + t * kTau / 80.0f;
                return lookFrom({1000.0f * std::sin(a), 2000.0f, 1000.0f * std::cos(a)}, {0.0f, 0.0f, 0.0f}, 62.0f);
            }
            case 1: {   // close to the inner shell: along it, a little way off, its world going by
                const float R = 2700.0f, phi = 0.6f + 0.016f * t, elev = (3.0f + 11.0f * smoothstep(0.0f, 1.0f, u)) * kDegree;   // (well in from the shell: the lake and the island in view, the walls behind them)
                auto at = [&](float ph) { return Vec3{std::sin(ph) * std::cos(elev), std::sin(elev), std::cos(ph) * std::cos(elev)} * R; };
                const Vec3 p = at(phi), ahead = at(phi + 0.02f);
                Vec3 look = lerp(p + normalize(ahead - p) * 400.0f - normalize(p) * 200.0f, isle + Vec3{0.0f, 30.0f, 0.0f}, 0.6f);
                Pose q = lookFrom(p, look, 66.0f);
                s.ship.collide(q.at, 6.0f);
                return q;
            }
            case 2: {   // the works: headlights, and room to be found
                Pose q = lookFrom(wander.at, wander.at + wander.look * 100.0f + Vec3{0.0f, 4.0f * std::sin(t * 0.5f), 0.0f}, 72.0f, true);
                return q;
            }
            case 3: {   // round the island
                const float a = 0.5f + t * 0.13f, rad = 118.0f - 30.0f * smoothstep(0.0f, 1.0f, std::sin(u * kPi)), y = 20.0f + 22.0f * std::sin(u * kPi);
                return lookFrom(isle + Vec3{rad * std::sin(a), y, rad * std::cos(a)}, isle + Vec3{0.0f, 18.0f, 0.0f}, 64.0f);
            }
            case 4: {   // a circle at height, the light columns and the island both in view
                const float a = 2.0f - t * 0.045f, y = 340.0f + 140.0f * std::sin(u * kPi);
                return lookFrom({1650.0f * std::sin(a), y, 1650.0f * std::cos(a)}, {0.0f, 520.0f, 0.0f}, 68.0f);
            }
            case 5: {   // low over the lake, up to the island and past it
                const float g = 0.6f * u + 0.4f * smoothstep(0.0f, 1.0f, u);
                const Vec3 a = isle + Vec3{-700.0f, 0.0f, 300.0f}, b = isle + Vec3{200.0f, 0.0f, -130.0f};
                Vec3 p = a + (b - a) * g;
                p.y = 11.0f + 5.0f * std::sin(t * 0.4f);
                return lookFrom(p, isle + Vec3{0.0f, 20.0f, 0.0f}, 62.0f);
            }
            case 6: {   // outside, in the storm: the hull above the waves
                const float a = 1.9f + 0.011f * t;
                const Vec3 p = Vec3{std::sin(a), 0.0f, std::cos(a)} * 5750.0f + Vec3{0.0f, 46.0f + 12.0f * std::sin(t * 0.3f), 0.0f};
                return lookFrom(p, Vec3{std::sin(a + 0.07f), 0.0f, std::cos(a + 0.07f)} * 5000.0f + Vec3{0.0f, 80.0f, 0.0f}, 64.0f);
            }
            case 7: {   // in by a great way, and then up to look at the world within
                const Vec3 d = capital::hallDir(0);
                const float g = smoothstep(0.0f, 1.0f, u);
                Vec3 p = d * (5900.0f - 1560.0f * g);
                Pose q = lookFrom(p, p - d * 600.0f, 70.0f);
                const float turn = smoothstep(0.55f, 0.95f, u);
                const Vec3 toMiddle = Vec3{0.0f, 250.0f, 0.0f} - p;
                const Vec3 w = normalize(normalize(d * -1.0f) * (1.0f - turn) + normalize(toMiddle) * turn);
                q = lookFrom(p, p + w * 600.0f, 70.0f);
                s.ship.collide(q.at, 6.0f);
                return q;
            }
            case 8: {   // from the water, straight up the shafts to the holes
                const float g = smoothstep(0.0f, 1.0f, u);
                const Vec3 p{-520.0f + 160.0f * u, 30.0f + 1500.0f * g, -310.0f};
                return lookFrom(p, p + capital::kSun * 3000.0f + Vec3{0.0f, 0.0f, 0.0f}, 70.0f - 12.0f * g);
            }
            case 10: {   // outside, high over the top of the hull, looking down into the sea
                const float a = 0.4f + 0.006f * t;
                const Vec3 out{std::sin(a), 0.0f, std::cos(a)}, side{std::cos(a), 0.0f, -std::sin(a)};
                const Vec3 p = out * 5350.0f + Vec3{0.0f, 1500.0f + 120.0f * std::sin(t * 0.2f), 0.0f} + side * (40.0f * t - 1000.0f);
                return lookFrom(p, out * 7600.0f + side * (200.0f * std::sin(t * 0.1f)), 66.0f);
            }
            case 11: {   // from twenty kilometres up, down to the sea beside the ship
                const float g = smoothstep(0.0f, 1.0f, u), a = 2.6f;
                const Vec3 out{std::sin(a), 0.0f, std::cos(a)};
                const Vec3 p = out * (6200.0f + 1400.0f * g) + Vec3{0.0f, 20000.0f * (1.0f - g) * (1.0f - g) + 260.0f, 0.0f};
                return lookFrom(p, out * (7600.0f + 1500.0f * g), 62.0f);
            }
            default: {  // the tree, near, from the side
                const Vec3 from = s.toWorld({-46.0f + 24.0f * u, 7.0f + 8.0f * u, -30.0f + 17.0f * u});
                return lookFrom(from, s.toWorld({0.0f, 20.0f, 0.0f}), 46.0f - 14.0f * u);
            }
        }
    }
    void enter(int k) {
        logMessage("island: shot %d, %s (the works wandered %.0f m, camera at %.0f %.0f %.0f)", k, kShots[k].name, static_cast<double>(wander.gone), static_cast<double>(s.player.at.x), static_cast<double>(s.player.at.y), static_cast<double>(s.player.at.z));
        shot = k, shotT = 0.0f;
        if (k == 2) {
            const Vec3 d = capital::hallDir(3), tang = normalize(cross(d, Vec3{0.0f, 1.0f, 0.0f}) + Vec3{1e-3f, 0, 0});
            s.ship.stream(d * 4800.0f, 100000, dropped);
            wander.reset(d * 4800.0f, tang);
            for (Chunk& c : dropped) Renderer::forget(c);
        }
        const Pose p = shotPose(k, 0.0f, 0.0f);
        s.player.at = p.at, s.player.yaw = p.yaw, s.player.pitch = p.pitch, s.player.fov = p.fov;
        stream(100000);
    }
    void apply(const Pose& p) {
        s.player.at = p.at, s.player.yaw = p.yaw, s.player.pitch = p.pitch, s.player.fov = p.fov;
        r.lamps = p.lamps;
    }

    // --- the duck
    void swim(float dt, float power, float rudder, bool boost, bool autopilot) {
        Duck& d = duck;
        if (autopilot) {   // round the island, a few hundred metres off, at a gentle pace
            const float a = std::atan2(d.pos.x - s.isleAt.x, d.pos.z - s.isleAt.z) - 0.25f;
            Vec3 aim = Vec3{s.isleAt.x + 520.0f * std::sin(a), 0.0f, s.isleAt.z + 520.0f * std::cos(a)} - d.pos;
            if (visiting && s.act == Act::Peace) aim = Vec3{s.isleAt.x, 0.0f, s.isleAt.z} - d.pos;   // (this time it goes in to the island)
            const float want = std::atan2(aim.x, -aim.z);
            rudder = clampf(std::remainder(want - d.heading, kTau) * 1.5f, -1.0f, 1.0f);
            power = visiting && s.act == Act::Peace ? 0.8f : 0.45f;
            boost = false;
        }
        const float top = 50.0f / 3.6f;
        const float target = power >= 0.0f ? power * top * (boost ? 4.0f : 1.0f) : power * 4.0f;
        d.speed += (target - d.speed) * (1.0f - std::exp(-dt * (std::abs(target) > std::abs(d.speed) ? 1.1f : 0.9f)));
        const float turnRate = 1.9f * std::abs(d.speed) / (std::abs(d.speed) + 2.0f) / (1.0f + std::abs(d.speed) / 22.0f) + 0.25f * std::min(std::abs(rudder), 1.0f);
        d.heading += rudder * turnRate * dt * (d.speed >= 0.0f ? 1.0f : -1.0f);
        d.heading = std::remainder(d.heading, kTau);
        Vec3 next = d.pos + d.forward() * (d.speed * dt);
        // the lake's wall, the island, and whatever stands in the water
        const float rr = std::hypot(next.x, next.z);
        if (rr > 4400.0f) next = next * (4400.0f / rr), d.speed *= 0.6f;
        const Vec2 off{next.x - s.isleAt.x, next.z - s.isleAt.z};
        const float od = std::hypot(off.x, off.y);
        if (s.isleAt.y < 4.0f && od < 40.0f) {
            next.x = s.isleAt.x + off.x / std::max(od, 0.01f) * 40.0f, next.z = s.isleAt.z + off.y / std::max(od, 0.01f) * 40.0f;
            d.speed *= 0.5f;
        }
        if (s.act == Act::Home || s.act == Act::Drag || s.act == Act::Strike) {   // the churn of the lake takes it away from where the worm is
            const Vec2 o2{next.x - s.isleAt.x, next.z - s.isleAt.z};
            const float dd = std::hypot(o2.x, o2.y);
            if (dd < 260.0f) {
                const float push = 14.0f * (1.0f - dd / 260.0f) * dt;
                next.x += o2.x / std::max(dd, 0.1f) * push, next.z += o2.y / std::max(dd, 0.1f) * push;
            }
        }
        Vec3 probe{next.x, 0.2f, next.z};
        if (s.ship.collide(probe, 0.35f)) next.x = probe.x, next.z = probe.z, d.speed *= 0.7f;
        const Vec3 from = d.pos;
        d.pos = next;
        const float f = 0.13f, sd = 0.09f;
        const Vec3 fw = d.forward(), rt = d.right();
        const float hC = lakeHeight(s, d.pos.x, d.pos.z), hF = lakeHeight(s, d.pos.x + fw.x * f, d.pos.z + fw.z * f), hB = lakeHeight(s, d.pos.x - fw.x * f, d.pos.z - fw.z * f);
        const float hR = lakeHeight(s, d.pos.x + rt.x * sd, d.pos.z + rt.z * sd), hL = lakeHeight(s, d.pos.x - rt.x * sd, d.pos.z - rt.z * sd);
        const float wantPitch = std::atan2(hF - hB, 2.0f * f) * 0.85f - d.speed * 0.006f, wantRoll = std::atan2(hR - hL, 2.0f * sd) * 0.85f - rudder * std::min(d.speed, 12.0f) * 0.012f;
        d.pitch += (wantPitch - d.pitch) * (1.0f - std::exp(-dt * 9.0f));
        d.roll += (wantRoll - d.roll) * (1.0f - std::exp(-dt * 9.0f));
        d.pos.y = hC + 0.012f;   // (it floats: it is where the water is, not a moment behind it - the worm's rings rise and fall metres a second)
        // its wake
        const float moved = length(d.pos - from), gap = clampf(std::abs(d.speed) * 0.07f, 0.28f, 4.0f);   // (further apart when it is fast, so that the rings reach as far back; the churn is drawn between them)
        d.wakeDist += moved;
        while (d.wakeDist >= gap && moved > 1e-4f && std::abs(d.speed) > 0.25f) {   // (a ring for every stretch of its way, however fast it goes)
            d.wakeDist -= gap;
            const float frac = 1.0f - d.wakeDist / moved;
            const Vec3 at = from + (d.pos - from) * clampf(frac, 0.0f, 1.0f);
            const float ax = at.x - fw.x * 0.1f, az = at.z - fw.z * 0.1f;
            wakes.push_back({ax, az, s.time - dt * (1.0f - clampf(frac, 0.0f, 1.0f)), std::abs(d.speed), wakes.empty() ? ax : wakes.back().x, wakes.empty() ? az : wakes.back().z});
        }
        while (!wakes.empty() && s.time - wakes.front().born > 14.0f) wakes.pop_front();
        while (wakes.size() > 1600) wakes.pop_front();
    }
    void duckModel() {
        const Duck& d = duck;
        const Vec3 fw = d.forward(), rt = d.right(), up{0.0f, 1.0f, 0.0f};
        // pitch (nose up positive) about the right axis, roll about the forward
        const float cp = std::cos(d.pitch), sp = std::sin(d.pitch), cr = std::cos(d.roll), sr = std::sin(d.roll);
        const Vec3 z1 = fw * cp + up * sp, y1 = up * cp - fw * sp;
        const Vec3 x2 = rt * cr + y1 * sr, y2 = y1 * cr - rt * sr;
        Mat4 m;
        m.m[0] = x2.x, m.m[1] = x2.y, m.m[2] = x2.z;
        m.m[4] = y2.x, m.m[5] = y2.y, m.m[6] = y2.z;
        m.m[8] = z1.x, m.m[9] = z1.y, m.m[10] = z1.z;
        m.m[12] = d.pos.x, m.m[13] = d.pos.y - 0.045f, m.m[14] = d.pos.z;
        s.duckModel = m;
    }
    void uploadWake() {
        for (Vec4& w : s.wake) w = {0, 0, -1e6f, 0};
        for (Vec4& w : s.wakeB) w = {0, 0, 0, 0};
        std::vector<std::pair<float, const WakePoint*>> near_;
        for (const WakePoint& w : wakes) {
            const float dx = w.x - duck.pos.x, dz = w.z - duck.pos.z;   // (the stretch round the duck: that is where it is seen from any camera)
            near_.push_back({dx * dx + dz * dz, &w});
        }
        const std::size_t n = std::min<std::size_t>(96, near_.size());
        std::partial_sort(near_.begin(), near_.begin() + static_cast<std::ptrdiff_t>(n), near_.end(), [](auto& a, auto& b) { return a.first < b.first; });
        std::size_t used = 0;
        if (!wakes.empty() && std::abs(duck.speed) > 0.25f) {   // (the stretch from the duck itself back to the last point laid: the wake starts at its stern)
            const Vec3 fw = duck.forward();
            s.wake[used] = {duck.pos.x - fw.x * 0.1f, duck.pos.z - fw.z * 0.1f, s.time, std::abs(duck.speed)};
            s.wakeB[used] = {wakes.back().x, wakes.back().z, 0.0f, 0.0f};
            ++used;
        }
        for (std::size_t i = 0; i < n && used < 96; ++i, ++used) {
            const WakePoint& w = *near_[i].second;
            s.wake[used] = {w.x, w.z, w.born, w.strength};
            s.wakeB[used] = {w.px, w.pz, 0.0f, 0.0f};
        }
    }
    // While the worm is up the camera is nobody's own: it cuts to where the worm is seen whole, standing off at the side, and cuts back when the worm is gone.
    void wormView(Pose& p, float dt) {
        const bool active = s.act != Act::Peace && mode != Mode::Free && !(s.act == Act::Home && s.homeStage >= 1 && std::hypot(s.isleAt.x - s.restHead.x, s.isleAt.z - s.restHead.z) > 450.0f);   // (the long slow way home is not looked at: the film goes on; the camera comes back when the island is near the middle)
        if (active != wormCam) {
            wormCam = active;
            ease = std::min(ease, 0.25f);   // (a cut, dipped through the dark)
            if (active) {
                const Vec3 f0 = s.act == Act::Stir ? s.isleAt : s.mouth();
                wormLook = f0 + Vec3{0.0f, 40.0f, 0.0f};
                Vec3 side = cross(s.heading, Vec3{0.0f, 1.0f, 0.0f});
                side.y = 0.0f;
                side = length(side) > 0.05f ? normalize(side) : Vec3{1.0f, 0.0f, 0.0f};
                wormSide = length(wormLook + side * 520.0f) < length(wormLook - side * 520.0f) ? 1.0f : -1.0f;   // (the side nearer the middle of the lake: room to stand in)
                wormAt = wormLook + side * (520.0f * wormSide) + Vec3{0.0f, 40.0f, 0.0f};
            } else camStarted = false;
        }
        if (wormCam) {
            Vec3 focus = s.act == Act::Stir || s.mouth().y < 10.0f ? s.isleAt + Vec3{0.0f, 40.0f, 0.0f} : (s.mouth() + s.head) * 0.5f;   // (under water, the island is where it will be seen)
            focus.y = std::max(focus.y, 30.0f);
            Vec3 side = cross(s.heading, Vec3{0.0f, 1.0f, 0.0f});
            side.y = 0.0f;
            side = length(side) > 0.05f ? normalize(side) : Vec3{1.0f, 0.0f, 0.0f};
            const float stand = s.act == Act::Home ? 240.0f : 520.0f;   // (near, when it is the island coming up that is looked at)
            Vec3 want = focus + side * (stand * wormSide) + Vec3{0.0f, 25.0f + 0.12f * focus.y, 0.0f};
            const float out = std::hypot(want.x, want.z);
            if (out > 4200.0f) want.x *= 4200.0f / out, want.z *= 4200.0f / out;
            wormAt += (want - wormAt) * (1.0f - std::exp(-dt * 0.8f));
            wormLook += (focus - wormLook) * (1.0f - std::exp(-dt * 2.0f));
            wormAt.y = std::max(wormAt.y, 40.0f);
            p = lookFrom(wormAt, wormLook, 58.0f, true);
        }
    }
    // the third person camera behind the duck: the sea may toss the duck, the camera is steadied, and never goes under the surface
    void followDuck(float dt, const Input& in) {
        const Duck& d = duck;
        orbitPitch = clampf(orbitPitch + in.lookY * 0.0030f, -0.35f, 1.1f);   // (vertical look inverted: the mouse forward looks down)
        if (in.lookX != 0.0f || in.lookY != 0.0f) orbitIdle = 0.0f;
        else orbitIdle += dt;
        if (orbitIdle > 4.0f) orbitYaw *= std::exp(-dt * 0.7f), orbitPitch += (0.0f - orbitPitch) * (1.0f - std::exp(-dt * 0.7f));
        if (!camStarted) camYaw = d.heading, camLevel = d.pos.y, camStarted = true, followSpeed = d.speed;
        camYaw = turnTo(camYaw, d.heading, 1.0f - std::exp(-dt * 1.3f));
        camLevel += (d.pos.y - camLevel) * (1.0f - std::exp(-dt * 0.8f));   // (about two seconds to follow the heave: the waves go by under the camera)
        followSpeed += (std::abs(d.speed) - followSpeed) * (1.0f - std::exp(-dt * 1.0f));
        if (const char* e = std::getenv("MC_PITCH")) orbitPitch = static_cast<float>(std::atof(e));   // (development: a view from above)
        if (const char* e = std::getenv("MC_CHASEFAR")) chaseFar = clampf(static_cast<float>(std::atof(e)), 1.0f, 40.0f);   // (development: the wheel's zoom, as the player has it)
        const float dist = (0.95f + followSpeed * 0.045f) * chaseFar, lift = 0.16f + dist * (0.24f + orbitPitch);
        const Vec3 base{d.pos.x, 0.0f, d.pos.z};
        Vec3 at = base - Vec3{std::sin(camYaw + orbitYaw), 0.0f, -std::cos(camYaw + orbitYaw)} * dist;
        at.y = std::max(camLevel + lift, lakeHeight(s, at.x, at.z) + 0.14f);
        Vec3 head = d.pos + Vec3{0.0f, 0.10f, 0.0f};
        Pose p = lookFrom(at, head + d.forward() * (0.15f + 0.02f * followSpeed), 66.0f, true);
        apply(p);
    }

    // --- by hand
    void fly(float dt, const Input& in, float times) {
        Player& pl = s.player;
        pl.yaw -= in.lookX * 0.0016f * pl.fov / 60.0f * -1.0f;
        pl.pitch = clampf(pl.pitch - in.lookY * 0.0016f * pl.fov / 60.0f, -1.5f, 1.5f);
        const Basis b = basisFromYawPitch(pl.yaw, pl.pitch);
        const Vec3 f = in.gaze, rgt = normalize(cross(f, Vec3{0.0f, 1.0f, 0.0f}) + Vec3{1e-5f, 0, 0});
        const Vec3 pushed = f * in.move.z + rgt * in.move.x + Vec3{0.0f, in.move.y, 0.0f};
        (void)b;
        const float radius = length(pl.at);
        const float scale = radius > 4470.0f && radius < 5000.0f ? 0.25f : pl.at.y > 600.0f ? 3.0f : 1.0f;
        Vec3 want{0, 0, 0};
        if (const float l = length(pushed); l > 1e-3f) want = pushed * (flySpeed * scale * times * (in.fast ? 5.0f : 1.0f) / std::max(l, 1.0f));
        go = go + (want - go) * (1.0f - std::exp(-dt * 1.8f));
        pl.at += go * dt;
        s.ship.collide(pl.at, 6.0f);
        if (s.tilt < 0.15f) {
            Vec3 l = s.toIsle(pl.at);
            const float h = s.island.height(l.x, l.z);
            if (l.y < h + 3.0f && std::hypot(l.x, l.z) < 96.0f && l.y > h - 20.0f) l.y = h + 3.0f, pl.at = s.toWorld(l);
        }
        pl.at.y = std::max(pl.at.y, -150.0f);
        pl.fov += (62.0f - pl.fov) * (1.0f - std::exp(-dt * 1.0f));
        r.lampLevel = 1.0f;
        r_lamps();
    }
    void r_lamps() { r.lamps = length(s.player.at) > 4400.0f; }
};

World::World() : p_(new Impl) {}
World::~World() = default;

bool World::start() {
    Impl& m = *p_;
    if (!m.r.start()) return false;
    m.s.start(false);
    m.r.load(m.s);
    m.s.rest();
    m.duck.pos = {-1500.0f, 0.0f, 400.0f};
    m.duck.heading = 1.0f;
    m.s.hits[0] = {0, 0, 0, 0};
    m.enter(0);
    m.ease = 0.0f;
    return true;
}
void World::stop() {}

Mode World::mode() const { return p_->mode; }
int World::camera() const { return p_->mode == Mode::Duck ? 1 : p_->held; }
bool World::held() const { return p_->mode == Mode::Duck || (p_->mode == Mode::Film && p_->held >= 0); }
float World::lit() const {
    const Impl& m = *p_;
    const float e = smoothstep(0.0f, 1.0f, m.ease);
    if (m.mode != Mode::Film) return e;
    const float len = kShots[m.shot].len;
    return e * clampf(std::min(m.shotT, len - m.shotT) / kFade, 0.0f, 1.0f);
}
bool World::idle() const { return p_->mode == Mode::Free && p_->idleFor > 30.0f; }
const char* World::place() const { return p_->mode == Mode::Duck ? "the duck" : p_->mode == Mode::Free ? "by hand" : kShots[p_->shot].name; }
void World::jumpTo(double seconds) {
    Impl& m = *p_;
    double t = seconds;
    int k = 0;
    while (k < kShotCount - 1 && t >= static_cast<double>(kShots[k].len)) t -= static_cast<double>(kShots[k].len), ++k;
    m.enter(k);
    m.shotT = static_cast<float>(t);
}
void World::choose(int key) {
    Impl& m = *p_;
    m.leaving = false;
    if (key == 1) {
        m.mode = Mode::Duck, m.held = -1, m.camStarted = false, m.duckIdle = 0.0f, m.orbitYaw = m.orbitPitch = 0.0f;
        m.duckControlled = false;
    } else {
        m.mode = Mode::Film, m.held = key;
        m.enter(shotOfKey(key));
    }
    m.ease = std::max(m.ease, 0.6f);
}
void World::toFilm() {
    Impl& m = *p_;
    if (m.mode == Mode::Film && m.held < 0) return;
    m.leaving = true, m.after = Mode::Film;
}
void World::seize() {
    Impl& m = *p_;
    if (m.mode == Mode::Free) return;
    m.mode = Mode::Free, m.held = -1, m.leaving = false, m.go = {0, 0, 0}, m.idleFor = 0.0f;
    m.r.lamps = length(m.s.player.at) > 4400.0f;
}
void World::fly(Vec3 at, float yawDegrees, float pitchDegrees) {
    seize();
    p_->s.player.at = at, p_->s.player.yaw = yawDegrees * kDegree, p_->s.player.pitch = pitchDegrees * kDegree;
}
void World::wake() { p_->s.trigger(true); }
// (development) The whole attack with no picture: the worm woken at once, the duck (the prey) at `lx, lz`, run `seconds` of the scene's own time. A line a second goes to the log and
// the head's path to `path`; at the end the numbers that matter: the tightest turn of the head, how much it speeds up and slows down, how quickly that changes, the tightest bend of the body,
// the nearest two parts of the body that are not neighbours, the fastest any part of it moves, and how level the island is when it is done.
void World::simulateWorm(const char* path, float seconds, float lx, float lz) {
    Scene& s = p_->s;
    FILE* f = path && *path ? std::fopen(path, "w") : nullptr;
    s.lureOn = true, s.lure = {lx, 0.1f, lz};
    s.trigger(true);
    const float dt = 1.0f / 30.0f;
    Vec3 pv = s.head, ph = s.heading;
    float pa = 0.0f, pacePrev = s.pace;
    double minR[6] = {1e9, 1e9, 1e9, 1e9, 1e9, 1e9}, maxA[6] = {}, maxJ[6] = {}, maxTurn[6] = {}, maxStep = 0.0, minBend = 1e9, minApart = 1e9, maxSpine = 0.0, maxHead = 0.0;
    double spineWhenBend = 0.0, spineWhenApart = 0.0, spineWhenFast = 0.0, maxApex = -1e9, restErr = 0.0;
    Vec3 prevSpine[worm::kSpinePoints];
    std::deque<Vec3> hist;
    bool haveSpine = false;
    int lastAct = -1, steps = static_cast<int>(seconds / dt);
    for (int n = 0; n < steps; ++n) {
        s.advance(dt);
        const int a = static_cast<int>(s.act);
        if (a != lastAct) {
            logMessage("sim %.1f s: act %d head %.0f %.0f %.0f pace %.1f pitch %.1f yaw %.1f", static_cast<double>(s.time), a, static_cast<double>(s.head.x), static_cast<double>(s.head.y), static_cast<double>(s.head.z), static_cast<double>(s.pace),
                       static_cast<double>(Scene::pitchOf(s.heading) / kDegree), static_cast<double>(Scene::yawOf(s.heading) / kDegree));
            lastAct = a;
        }
        const Vec3 v = (s.head - pv) * (1.0f / dt);
        const float acc = (length(v) - pacePrev) / dt, jerk = (acc - pa) / dt;
        const float turn = std::acos(clampf(dot(normalize(s.heading), normalize(ph)), -1.0f, 1.0f)) / dt;   // rad/s
        const float speed = length(v);
        hist.push_back(s.head);
        if (hist.size() > 61) hist.pop_front();
        float radius = 1e9f;   // (the circle through where the head was two seconds ago, one second ago and now)
        if (hist.size() == 61) {
            const Vec3 A = hist[0], B = hist[30], C = hist[60];
            const float ar = length(cross(B - A, C - A)) * 0.5f;
            if (ar > 1e-3f) radius = length(B - A) * length(C - B) * length(A - C) / (4.0f * ar);
        }
        const double step = length(s.head - pv);
        if (n > 0 && s.act != Act::Peace) {
            const std::size_t k = static_cast<std::size_t>(a);
            if (speed > 8.0f) minR[k] = std::min<double>(minR[k], radius);
            if (speed > 8.0f && radius < 5.0f * s.headDia() && k >= 4 && std::getenv("MC_SIMTIGHT")) logMessage("sim tight %.2f s: act %d radius %.0f speed %.1f", static_cast<double>(s.time), a, static_cast<double>(radius), static_cast<double>(speed));
            maxA[k] = std::max<double>(maxA[k], std::abs(acc)), maxJ[k] = std::max<double>(maxJ[k], std::abs(jerk)), maxTurn[k] = std::max<double>(maxTurn[k], turn);
            maxStep = std::max<double>(maxStep, step), maxHead = std::max<double>(maxHead, s.head.y), maxApex = std::max<double>(maxApex, s.head.y);
        }
        pv = s.head, ph = s.heading, pa = acc, pacePrev = speed;
        if (n % 3 == 0) {   // the body
            const worm::Pose p = s.pose();
            Vec3 sp[worm::kSpinePoints];
            for (int i = 0; i < worm::kSpinePoints; ++i) sp[i] = Vec3{p.point[i].x, p.point[i].y, p.point[i].z} * kWormScale;
            if (haveSpine)
                for (int i = 0; i < worm::kSpinePoints; ++i) {
                    const double m = length(sp[i] - prevSpine[i]) / (3.0 * dt);
                    if (m > maxSpine) maxSpine = m, spineWhenFast = s.time;
                }
            for (int i = 0; i < worm::kSpinePoints; ++i) prevSpine[i] = sp[i];
            haveSpine = true;
            for (int i = 0; i + 16 < worm::kSpinePoints; i += 2) {   // the bend: the circle through three points of the body, 87 m apart
                const Vec3 A = sp[i], B = sp[i + 8], C = sp[i + 16];
                const float ab = length(B - A), bc = length(C - B), ca = length(A - C), ar = length(cross(B - A, C - A)) * 0.5f;
                if (ar > 1e-3f) {
                    const double R = ab * bc * ca / (4.0 * ar);
                    if (R < minBend) minBend = R, spineWhenBend = s.time;
                }
            }
            for (int i = 0; i < worm::kSpinePoints; i += 3)
                for (int j = i + 70; j < worm::kSpinePoints; j += 3) {   // (70 steps is 380 m along the body)
                    const double d = length(sp[i] - sp[j]);
                    if (d < minApart) minApart = d, spineWhenApart = s.time;
                }
            if (f) std::fprintf(f, "%.2f,%d,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.3f,%.3f\n", static_cast<double>(s.time), a, static_cast<double>(s.head.x), static_cast<double>(s.head.y), static_cast<double>(s.head.z), static_cast<double>(speed),
                                static_cast<double>(Scene::yawOf(s.heading) / kDegree), static_cast<double>(Scene::pitchOf(s.heading) / kDegree), static_cast<double>(acc), static_cast<double>(radius > 1e8f ? 0.0f : radius));
        }
        if (n % 150 == 0) logMessage("sim t %.0f act %d head %.0f %.0f %.0f pace %.1f isle %.1f", static_cast<double>(s.time), a, static_cast<double>(s.head.x), static_cast<double>(s.head.y), static_cast<double>(s.head.z), static_cast<double>(s.pace), static_cast<double>(s.isleAt.y));
    }
    restErr = length(s.head - s.restHead);
    const double tilt = std::acos(clampf(s.isleY.y, -1.0f, 1.0f)) / kDegree;
    logMessage("sim done: act %d, head %.3f m from where it sleeps, island %.2f deg off level, island foot %.2f m, cooldown %.0f s", static_cast<int>(s.act), restErr, tilt, static_cast<double>(s.isleAt.y), static_cast<double>(s.coolDown));
    static const char* names[6] = {"peace", "stir", "rise", "strike", "drag", "home"};
    for (int k = 1; k < 6; ++k)
        logMessage("sim %-6s tightest turn %.0f m (%.1f head widths), most turn rate %.3f rad/s, accel up to %.1f m/s2, jerk up to %.1f m/s3", names[k], minR[k], minR[k] / s.headDia(), maxTurn[k], maxA[k], maxJ[k]);
    logMessage("sim head: highest %.0f m, largest step %.2f m a tick; body: tightest bend %.0f m (%.1f head widths) at %.1f s, nearest non-neighbours %.0f m (head %.0f m wide) at %.1f s, fastest part %.1f m/s at %.1f s",
               maxApex, maxStep, minBend, minBend / s.headDia(), spineWhenBend, minApart, static_cast<double>(s.headDia()), spineWhenApart, maxSpine, spineWhenFast);
    if (f) std::fclose(f);
}
void World::showcase(float jaw) {   // (development) the worm lying straight in the air, head to -z, jaws as asked, still
    Scene& s = p_->s;
    s.frozen = true;
    s.act = Act::Strike;
    s.head = {0.0f, 90.0f, 0.0f}, s.heading = {0.0f, 0.0f, -1.0f}, s.crown = {0.0f, 1.0f, 0.0f};
    s.trail.clear();
    for (float z = 6.0f; z < 700.0f; z += 6.0f) s.trail.push_back({0.0f, 90.0f, z});
    s.jaw = jaw;
    s.pace = 0.0f;
}
void World::worksCost() const {
    double ms = 0.0, boxes = 0.0;
    p_->s.ship.sample(3000, ms, boxes);
    logMessage("works: 3000 cells in %.1f ms (%.1f us each), %.1f boxes a cell, %zu fixed boxes", ms, ms * 1000.0 / 3000.0, boxes, p_->s.ship.boxes());
}

void World::dumpWorm(const char* path) const {   // (development) the worm's own mesh, straight, for measuring against a reference
    const worm::Build& w = p_->s.beast;
    if (std::FILE* o = std::fopen(path, "w")) {
        std::fprintf(o, "%g %g %g\n", static_cast<double>(w.radius), static_cast<double>(w.headLength), static_cast<double>(w.length));
        static Mat4 j[worm::kJoints];
        worm::joints(w, p_->s.jaw, 0.0f, j);
        for (const worm::Vertex& v : w.vertices) {
            const Mat4& m = j[std::min<std::uint32_t>((v.kind >> 8) & 255u, worm::kJoints - 1)];
            const Vec3 q{m.m[0] * v.at.x + m.m[4] * v.at.y + m.m[8] * v.at.z + m.m[12], m.m[1] * v.at.x + m.m[5] * v.at.y + m.m[9] * v.at.z + m.m[13], m.m[2] * v.at.x + m.m[6] * v.at.y + m.m[10] * v.at.z + m.m[14]};
            std::fprintf(o, "%g %g %g %u %u\n", static_cast<double>(q.x), static_cast<double>(q.y), static_cast<double>(q.z), v.kind & 255u, (v.kind >> 8) & 255u);
        }
        std::fclose(o);
    }
}
void World::restScene(int mode) {   // 0 the worm alone, 1 with the grid at the water's level, 2 only what stands out of the water
    const bool waterLine = mode == 1;   // (development) the worm as it lies at rest, alone; the slab is the water's surface: whatever shows above it shows above the lake
    Scene& s = p_->s;
    s.studio = true;
    s.studioDetect = mode == 2;
    s.frozen = true;
    s.act = Act::Peace;
    s.rest();
    s.plane.boxes.clear();
    if (waterLine)   // (a grid of lines at the water's level, every 10 m, the 50 m ones brighter: no surface, so that all of the worm shows, above and below)
        for (int k = -40; k <= 40; ++k) {
            const float at = static_cast<float>(k) * 10.0f, w = k % 5 == 0 ? 0.5f : 0.2f;
            const std::uint32_t col = k % 5 == 0 ? 0xff40c0ffu : 0xffc0c0c0u;
            s.plane.boxes.push_back({{0.0f, -w * 0.5f, at}, {800.0f, 0.0f, 0.0f}, {0.0f, w, 0.0f}, {0.0f, 0.0f, w}, col, 4.0f, 0.0f});
            s.plane.boxes.push_back({{at, -w * 0.5f, 0.0f}, {w, 0.0f, 0.0f}, {0.0f, w, 0.0f}, {0.0f, 0.0f, 800.0f}, col, 4.0f, 0.0f});
        }
    s.plane.uploaded = -1;
}
void World::studio() {   // (development) nothing but the worm over a plane
    Scene& s = p_->s;
    s.studio = true;
    s.plane.boxes.clear();
    s.plane.boxes.push_back({{0.0f, -1.0f, 0.0f}, {1200.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1200.0f}, 0xff030303u, 4.0f, 0.0f});
    s.plane.uploaded = -1;
    for (Vec3& t : s.trail) t.y = 62.0f;
    s.head.y = 62.0f;
}
Vec3 World::cameraAt() const { return p_->s.player.at; }
Basis World::cameraBasis() const { return basisFromYawPitch(p_->s.player.yaw, p_->s.player.pitch); }
float World::cameraFov() const { return p_->s.player.fov; }
float World::duckHeading() const { return p_->duck.heading; }
Vec3 World::duckAt() const { return p_->duck.pos; }
void World::putDuck(float x, float z, float heading) {
    p_->duck.pos = {x, 0.0f, z};
    p_->duck.heading = heading;
    p_->camStarted = false;
}
float World::speed() const { return p_->mode == Mode::Duck ? p_->duck.speed : length(p_->go); }
void World::slower() { p_->flySpeed = clampf(p_->flySpeed / 1.5f, 10.0f, 2500.0f); }
void World::nextTwoHours() { p_->s.nextTwoHours(); }
void World::setHour(float hour) { p_->s.hour = p_->s.hourFrom = p_->s.hourGoal = hour, p_->s.hourT = 1.0f, p_->s.celestial(); }
void World::faster() { p_->flySpeed = clampf(p_->flySpeed * 1.5f, 10.0f, 2500.0f); }
void World::log() const {
    const Impl& m = *p_;
    std::printf("island: mode %d shot %d (%s) t %.1f act %d camera %.0f %.0f %.0f duck %.1f %.1f %.1f speed %.1f wander %.0f m\n", static_cast<int>(m.mode), m.shot, kShots[m.shot].name, static_cast<double>(m.shotT), static_cast<int>(m.s.act),
                static_cast<double>(m.s.player.at.x), static_cast<double>(m.s.player.at.y), static_cast<double>(m.s.player.at.z), static_cast<double>(m.duck.pos.x), static_cast<double>(m.duck.pos.y), static_cast<double>(m.duck.pos.z),
                static_cast<double>(m.duck.speed), static_cast<double>(m.wander.gone));
}

void World::advance(float dtAll, const Input& in, float times) {
    Impl& m = *p_;
    Scene& s = m.s;
    if (in.touched) m.idleFor = 0.0f;
    else m.idleFor += dtAll;
    // time in steps no longer than a thirtieth of a second
    const int steps = std::max(1, static_cast<int>(std::ceil(dtAll * 30.0f)));
    const float dt = dtAll / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) {
        // the dark, and what it covers
        if (m.leaving) {
            m.ease -= dt / kFade;
            if (m.ease <= 0.0f) {
                m.ease = 0.0f, m.leaving = false, m.mode = m.after, m.held = -1;
                if (m.mode == Mode::Film) {   // the film goes on with the next shot
                    m.enter((m.shot + 1) % kShotCount);
                }
            }
        } else m.ease = std::min(1.0f, m.ease + dt / kFade);
        // the camera
        if (m.mode == Mode::Film) {
            m.shotT += dt;
            if (m.shot == 2) m.wander.step(dt, s.ship, 24.0f);
            if (m.shotT >= kShots[m.shot].len) {
                if (m.held >= 0) m.enter(m.shot);
                else m.enter((m.shot + 1) % kShotCount);
            }
            m.r.lampLevel = 1.0f;
            Pose view = m.shotPose(m.shot, m.shotT, dt);
            m.wormView(view, dt);
            m.apply(view);
        } else if (m.mode == Mode::Duck) {
            const bool touch = in.touched;
            m.duckIdle = touch ? 0.0f : m.duckIdle + dt;
            const bool autopilot = m.duckIdle > 30.0f;
            m.duckControlled = !autopilot;
            if (!autopilot) m.duck.heading = std::remainder(m.duck.heading + in.lookX * 0.0030f, kTau);   // (the duck points where the mouse turns it; the camera stays behind)
            m.swim(dt, clampf(in.move.z, -1.0f, 1.0f), clampf(in.move.x, -1.0f, 1.0f), in.fast, autopilot);
            m.followDuck(dt, in);
            if (std::getenv("MC_WORMCAM")) { Pose v; m.wormView(v, dt); if (m.wormCam) m.apply(v); }   // (development: the worm's own camera, with the duck driven)
            m.r.lampLevel = 0.22f;
        } else {
            m.fly(dt, in, times);
            if (m.idleFor > 30.0f && !m.leaving) m.leaving = true, m.after = Mode::Film;
        }
        if (m.mode != Mode::Duck) {   // the duck, left to itself, goes round the island
            m.duckControlled = false;
            m.swim(dt, 0.0f, 0.0f, false, true);
        }
        // the worm goes for the duck only when somebody is at its helm
        const bool alone = m.mode != Mode::Duck || !m.duckControlled;
        if (!alone) m.visiting = false, m.visitSeen = false;
        else if (!m.visiting) {
            if (s.act == Act::Peace && s.coolDown <= 0.0f) m.visitIn -= dt;
            if (m.visitIn <= 0.0f) m.visiting = true, m.visitSeen = false, m.visitFor = 0.0f;
        } else {
            m.visitFor += dt;
            if (s.act != Act::Peace) m.visitSeen = true;
            if ((m.visitSeen && s.act == Act::Peace) || m.visitFor > 90.0f) m.visiting = false, m.visitIn = m.visitSeen ? s.rng.range(100.0f, 150.0f) : 45.0f;   // (the worm having had it, or it never came)
        }
        s.lureOn = (m.mode == Mode::Duck && m.duckControlled) || (alone && m.visiting);
        if (!s.lureCarried) s.lure = m.duck.pos + Vec3{0.0f, 0.1f, 0.0f};
        s.advance(dt);
        if (m.mode == Mode::Duck || m.s.duckShow) {   // the water has moved on with the scene's step: the duck rides it, and the camera keeps above it
            m.duck.pos.y = lakeHeight(s, m.duck.pos.x, m.duck.pos.z) + 0.012f;
            if (m.mode == Mode::Duck) s.player.at.y = std::max(s.player.at.y, lakeHeight(s, s.player.at.x, s.player.at.z) + 0.14f);
        }
        if (s.lureCarried) m.duck.pos = s.lure, m.duck.speed = 0.0f;
        m.stream(6);
    }
    m.duckModel();
    s.duckShow = length(m.duck.pos - s.player.at) < 600.0f;
    if (std::getenv("MC_DUCKTRACE")) logMessage("duck t %.2f act %d duck y %.2f lake@duck %.2f cam y %.2f lake@cam %.2f dist %.2f hit0 %.1f", static_cast<double>(s.time), static_cast<int>(s.act), static_cast<double>(m.duck.pos.y), static_cast<double>(lakeHeight(s, m.duck.pos.x, m.duck.pos.z)), static_cast<double>(s.player.at.y), static_cast<double>(lakeHeight(s, s.player.at.x, s.player.at.z)), static_cast<double>(length(m.duck.pos - s.player.at)), static_cast<double>(s.hits[0].w));   // (development)
    m.uploadWake();
}

void World::dolly(float wheel) { p_->chaseFar = clampf(p_->chaseFar * std::exp(-0.18f * wheel), 1.0f, 40.0f); }

Eye World::eye(float aspect, float zoom) const {
    const Impl& m = *p_;
    Eye e;
    const float tanY = std::tan(m.s.player.fov * kPi / 360.0f) / std::max(zoom, 0.1f);
    e.basis = basisFromYawPitch(m.s.player.yaw, m.s.player.pitch);
    e.at = m.s.player.at;
    e.left = -tanY * aspect, e.right = tanY * aspect, e.down = -tanY, e.up = tanY;
    return e;
}

void World::draw(const Eye& eye, int w, int h, unsigned framebuffer, float fade) {
    Impl& m = *p_;
    Eye e = eye;
    if (m.s.shake > 0.001f) {   // (at the duck's helm hardly at all: the sea sickness)
        const float k = m.mode == Mode::Duck ? 0.04f : 1.6f;
        const Vec3 jolt = Vec3{std::sin(m.s.time * 37.0f), std::sin(m.s.time * 29.0f + 2.0f), std::sin(m.s.time * 31.0f + 4.0f)} * (m.s.shake * k);
        e.at += jolt, e.head += jolt;
    }
    m.r.draw(m.s, e, w, h, framebuffer, fade);
}

}  // namespace island
