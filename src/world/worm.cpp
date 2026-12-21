#include "world/worm.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

#include "core/rng.hpp"
#include "world/landnoise.hpp"

namespace mc::world::worm {
namespace {

using landnoise::fbm;

float table(const std::vector<Vec2>& t, float x) {
    if (x <= t.front().x) return t.front().y;
    for (std::size_t i = 1; i < t.size(); ++i)
        if (x <= t[i].x) return lerp(t[i - 1].y, t[i].y, smoothstep(0.0f, 1.0f, (x - t[i - 1].x) / (t[i].x - t[i - 1].x)) * 0.5f + 0.5f * (x - t[i - 1].x) / (t[i].x - t[i - 1].x));
    return t.back().y;
}

std::uint32_t kindOf(Part part, int joint, float deep, float own) {
    auto b = [](float v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return static_cast<std::uint32_t>(part) | (static_cast<std::uint32_t>(joint) << 8) | (b(deep) << 16) | (b(own) << 24);
}

float girthOf(float length, float radius, float z) {   // along it
    return radius * table({{0.0f, 0.86f}, {0.03f, 0.90f}, {0.10f, 1.0f}, {0.45f, 1.0f}, {0.70f, 0.82f}, {0.88f, 0.50f}, {0.97f, 0.20f}, {1.0f, 0.05f}}, z / length);
}

struct Maker {
    Build& b;
    float detail;
    std::uint32_t s;
    float R;

    float unit(std::uint32_t a, std::uint32_t c = 0, std::uint32_t d = 0) const { return hashUnit(hashCoord(s, static_cast<std::int32_t>(a), static_cast<std::int32_t>(c), static_cast<std::int32_t>(d))); }
    int many(int n, int least) const { return std::max(least, static_cast<int>(static_cast<float>(n) * detail + 0.5f)); }

    struct Point {
        Vec3 at;
        Vec2 uv;
        std::uint32_t kind;
    };
    // A sheet of nu x nv points, its normals from the points themselves; closed round u if asked. `out` a point inside it, for the side the normals are on.
    void sheet(int nu, int nv, bool round, const std::function<Point(int, int)>& f, const std::function<Vec3(int, int)>& inside, bool onSurface = false) {
        const auto first = static_cast<std::uint32_t>(b.vertices.size());
        std::vector<Point> p(static_cast<std::size_t>(nu) * static_cast<std::size_t>(nv));
        auto at = [&](int i, int j) -> const Point& { return p[static_cast<std::size_t>(j) * static_cast<std::size_t>(nu) + static_cast<std::size_t>(i)]; };
        for (int j = 0; j < nv; ++j)
            for (int i = 0; i < nu; ++i) p[static_cast<std::size_t>(j) * static_cast<std::size_t>(nu) + static_cast<std::size_t>(i)] = f(i, j);
        if (onSurface) {   // (the pattern is laid along the surface itself, from the middle column and the first row: not by the numbers of the grid, which stretch it down steep walls)
            const auto idx = [&](int i, int j) { return static_cast<std::size_t>(j) * static_cast<std::size_t>(nu) + static_cast<std::size_t>(i); };
            std::vector<Vec2> uv(p.size());
            const int mid = nu / 2;
            for (int j = 0; j < nv; ++j) {
                float acc = 0.0f;
                uv[idx(mid, j)].x = 0.0f;
                for (int i = mid + 1; i < nu; ++i) uv[idx(i, j)].x = acc += length(p[idx(i, j)].at - p[idx(i - 1, j)].at);
                acc = 0.0f;
                for (int i = mid - 1; i >= 0; --i) uv[idx(i, j)].x = acc -= length(p[idx(i, j)].at - p[idx(i + 1, j)].at);
            }
            for (int i = 0; i < nu; ++i) {
                float acc = 0.0f;
                uv[idx(i, 0)].y = 0.0f;
                for (int j = 1; j < nv; ++j) uv[idx(i, j)].y = acc += length(p[idx(i, j)].at - p[idx(i, j - 1)].at);
            }
            for (std::size_t k = 0; k < p.size(); ++k) p[k].uv = uv[k];
        }
        // (a closed one's last column lies on its first, with the pattern's coordinate run on)
        const int wrap = nu - 1;
        for (int j = 0; j < nv; ++j) {
            for (int i = 0; i < nu; ++i) {
                const int l = i > 0 ? i - 1 : (round ? wrap - 1 : 0), r = i + 1 < nu ? i + 1 : (round ? 1 : nu - 1);
                const int u = std::max(j - 1, 0), d = std::min(j + 1, nv - 1);
                Vec3 n = cross(at(r, j).at - at(l, j).at, at(i, d).at - at(i, u).at);
                const float len = length(n);
                const Vec3 out = at(i, j).at - inside(i, j);
                n = len > 1e-4f ? n * (1.0f / len) : normalize(out);
                if (dot(n, out) < 0.0f) n = n * -1.0f;
                b.vertices.push_back({at(i, j).at, n, at(i, j).uv, at(i, j).kind});
            }
        }
        for (int j = 0; j + 1 < nv; ++j) {
            for (int i = 0; i + 1 < nu; ++i) {
                const std::uint32_t a = first + static_cast<std::uint32_t>(j * nu + i), c = a + static_cast<std::uint32_t>(nu);
                b.indices.insert(b.indices.end(), {a, c, a + 1, a + 1, c, c + 1});
            }
        }
    }

    static void basis(Vec3 d, Vec3& x, Vec3& y) {
        x = normalize(cross(std::abs(d.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f}, d));
        y = cross(d, x);
    }

    // A horn: from `at` along `dir`, bending by `bend` (added to the direction over its length), `wide` metres thick at its root and `flat` times that
    // across the bend. Ringed like one.
    void horn(Vec3 at, Vec3 dir, Vec3 bend, float len, float wide, float flat, Part part, int joint, float own, int rings = 9, float tip = 0.02f, float sink = 0.0f) {
        // (a horn with a bend is a row of straight pieces: enough of them that the bend is a curve and not a kink; and `sink` of its length goes down into what it stands on, so that
        // its root is never in the open: it starts that far back along its own way, and is that much thicker there, so that it is `wide` where it comes out)
        if (sink > 0.0f) {
            const float t0 = sink / (len + sink);
            at = at - normalize(dir) * sink, len += sink, wide /= std::pow(1.0f - t0, 0.8f);
        }
        const int nu = many(11, 6) + 1, nv = many(std::max(rings, std::min(90, static_cast<int>(len / R * 70.0f))), 4) + 1;
        std::vector<Vec3> line(static_cast<std::size_t>(nv)), way(static_cast<std::size_t>(nv));
        Vec3 p = at;
        for (int j = 0; j < nv; ++j) {
            const float t = static_cast<float>(j) / static_cast<float>(nv - 1);
            way[static_cast<std::size_t>(j)] = normalize(normalize(dir) + bend * t);
            line[static_cast<std::size_t>(j)] = p;
            p = p + way[static_cast<std::size_t>(j)] * (len / static_cast<float>(nv - 1));
        }
        Vec3 side = cross(normalize(dir), bend);
        if (length(side) < 1e-3f) {
            Vec3 y;
            basis(normalize(dir), side, y);
        }
        side = normalize(side);
        sheet(nu, nv, true, [&](int i, int j) {
            const float t = static_cast<float>(j) / static_cast<float>(nv - 1), a = kTau * static_cast<float>(i) / static_cast<float>(nu - 1);
            const Vec3 d = way[static_cast<std::size_t>(j)], x = normalize(side - d * dot(side, d)), y = cross(d, x);
            const float r = wide * 0.5f * (tip + (1.0f - tip) * std::pow(1.0f - t, 0.8f)) * (1.0f + 0.05f * std::sin(t * 40.0f + own * 9.0f));
            return Point{line[static_cast<std::size_t>(j)] + x * (std::cos(a) * r * flat) + y * (std::sin(a) * r), {a * r, t * len}, kindOf(part, joint, 1.0f - smoothstep(0.0f, 0.25f, t), own)};
        }, [&](int, int j) { return line[static_cast<std::size_t>(j)]; });
    }

    // A lamp: a lens in a collar.
    void lamp(Vec3 at, Vec3 n, float r, Part part, int joint, float own, bool collar = true) {
        Vec3 x, y;
        basis(n, x, y);
        const int nu = many(part == kEye ? 48 : 20, 8) + 1;
        if (collar) {
            static constexpr float ring[6][2] = {{1.75f, -0.75f}, {1.58f, 0.04f}, {1.36f, 0.20f}, {1.14f, 0.20f}, {1.03f, 0.12f}, {0.98f, -0.1f}};   // (a low lid: the skin runs up into it)
            sheet(nu, 6, true, [&](int i, int j) {
                const float a = kTau * static_cast<float>(i) / static_cast<float>(nu - 1);
                return Point{at + (x * std::cos(a) + y * std::sin(a)) * (r * ring[j][0]) + n * (r * ring[j][1]), {a * r, r * ring[j][1]}, kindOf(part == kEye ? kArmour : kMachine, joint, part == kEye ? 0.25f : 0.2f, own)};   // (an eye's lid is of the same skin as the rest)
            }, [&](int i, int) {
                const float a = kTau * static_cast<float>(i) / static_cast<float>(nu - 1);
                return at + (x * std::cos(a) + y * std::sin(a)) * (r * 1.27f) - n * (r * 0.1f);
            });
        }
        const int nv = many(part == kEye ? 10 : 5, 3);
        sheet(nu, nv, true, [&](int i, int j) {
            const float a = kTau * static_cast<float>(i) / static_cast<float>(nu - 1), t = static_cast<float>(j) / static_cast<float>(nv - 1) * 0.5f * kPi;
            return Point{at + (x * std::cos(a) + y * std::sin(a)) * (r * std::cos(t)) + n * (r * 0.38f * std::sin(t)), {std::cos(a) * std::cos(t), std::sin(a) * std::cos(t)}, kindOf(part, joint, 0.0f, own)};
        }, [&](int, int) { return at - n * r; });
    }

    // A limb's piece: a tube from a to c with a swelling at each end.
    void limb(Vec3 a, Vec3 c, float ra, float rc, int joint, float own) {
        const Vec3 d = normalize(c - a);
        Vec3 x, y;
        basis(d, x, y);
        const float len = length(c - a);
        static constexpr float shape[9][2] = {{-0.03f, 0.45f}, {0.02f, 1.25f}, {0.10f, 1.30f}, {0.14f, 0.85f}, {0.45f, 1.0f}, {0.80f, 0.78f}, {0.86f, 1.22f}, {0.97f, 1.20f}, {1.03f, 0.4f}};
        const int nu = many(8, 6) + 1;
        sheet(nu, 9, true, [&](int i, int j) {
            const float an = kTau * (static_cast<float>(i) + 0.5f) / static_cast<float>(nu - 1), r = lerp(ra, rc, shape[j][0]) * shape[j][1];
            return Point{a + d * (len * shape[j][0]) + x * (std::cos(an) * r) + y * (std::sin(an) * r * 0.8f), {an * r, len * shape[j][0]}, kindOf(kMachine, joint, j == 3 || j == 5 ? 0.6f : 0.0f, own)};
        }, [&](int, int j) { return a + d * (len * std::clamp(shape[j][0], 0.05f, 0.95f)); });
    }

    // ---- the body ----
    static constexpr int kSoft = 8;   // (worm_skin.glsl: a joint that is no joint)
    float swell_ = 0.0f;              // how much wider than the body what is being built stands, at the head
    float girth(float z) const { return girthOf(b.length, R, z); }
    Vec3 around(float a, float z, float off) const {   // the angle from its back, to its right
        const float r = girth(z) * (1.0f + off) * (1.0f + swell_ * (1.0f - smoothstep(0.07f * b.headLength, 0.19f * b.headLength, z))), c = std::cos(a);
        return {std::sin(a) * r * 1.05f, c * r * (c > 0.0f ? 0.97f : 0.86f), z};
    }

    void body() {
        const int scutes = 8 + static_cast<int>(unit(1) * 4.0f);
        const float pointed = 0.06f + 0.22f * unit(2), tall = 0.75f + 0.6f * unit(3), longest = 1150.0f + 800.0f * unit(4);
        const float spineTall = 0.40f + 0.80f * unit(5), lampRow = 0.95f + 0.35f * unit(6), hooks = unit(7);
        float z = -0.18f * R;
        int seg = 0;
        while (z < b.length * 0.985f) {
            const float g = girth(std::max(z, 0.0f)) / R, at = static_cast<float>(seg);
            // (no two of a length: a slow drift and a jump)
            const float len = longest * (R / 1000.0f) * (0.30f + 0.70f * g) * (1.0f + 0.45f * fbm({at / 5.0f, 2.5f}, 2, s + 5u) + 0.30f * (unit(10, static_cast<std::uint32_t>(seg)) - 0.5f));
            plate(seg, z, len, scutes, pointed, tall);
            furniture(seg, z, len, spineTall, lampRow, hooks);
            b.lips.push_back(z + len);
            z += len * 0.86f;
            ++seg;
        }
        // The end of it: a fluke of blades.
        for (int k = 0; k < 7; ++k) {
            const float a = (static_cast<float>(k) - 3.0f) * 0.42f;
            for (const float sgn : {-1.0f, 1.0f})
                horn({sgn * 0.02f * R, 0.0f, b.length * (0.955f + 0.004f * static_cast<float>(k))}, {sgn * std::cos(a * 0.6f) * 0.8f, std::sin(a) * 0.5f, 1.0f}, {sgn * -0.3f, 0.0f, 0.9f},
                     R * (1.6f - 0.12f * std::abs(static_cast<float>(k) - 3.0f)), R * 0.17f, 0.25f, kHorn, 0, unit(11, static_cast<std::uint32_t>(k)));
        }
    }

    // One ring of plates. It starts under the lip of the one before it, swells, and ends in a lip of its own that stands over the next.
    void plate(int seg, float z0, float len, int scutes, float pointed, float tall, int joint = 0) {
        static constexpr float run[11][3] = {   // along it, how far out, how deep between the plates
            {-0.10f, -0.085f, 1.0f}, {0.00f, -0.04f, 0.9f}, {0.07f, 0.004f, 0.35f}, {0.25f, 0.028f, 0.0f}, {0.48f, 0.075f, 0.0f}, {0.70f, 0.130f, 0.0f},
            {0.87f, 0.182f, 0.0f},   {0.965f, 0.200f, 0.0f}, {1.01f, 0.160f, 0.1f}, {0.985f, 0.085f, 0.7f}, {0.86f, -0.05f, 1.0f}};
        const int nu = many(160, 40) + 1;
        const std::uint32_t q = static_cast<std::uint32_t>(seg);
        auto scuteOf = [&](float a, float& within) {   // which plate of the ring, and how far across it (0..1)
            const float shift = (seg % 2 ? 0.5f : 0.0f) + 0.35f * (unit(20, q) - 0.5f);
            const float f = a / kTau * static_cast<float>(scutes) + shift + 0.16f * std::sin(a * 3.0f + at01(q) * 6.0f);
            within = f - std::floor(f);
            return static_cast<std::uint32_t>(static_cast<int>(std::floor(f)) + 2 * scutes) % static_cast<std::uint32_t>(scutes);
        };
        const float uvAlong = z0;
        struct Row { float a, z, off, deep; Part part; float own; };
        std::vector<float> arcs(static_cast<std::size_t>(nu) * 11, -1.0f);
        auto row = [&](int i, int j) {
            const float round = kTau * static_cast<float>(i) / static_cast<float>(nu - 1) - kPi, a = i == nu - 1 ? -kPi : round;   // (from under the belly, round it)
            float within = 0.0f;
            const std::uint32_t k = scuteOf(a + (0.10f * fbm({a * 1.5f, (z0 + len * run[j][0]) / (0.45f * R)}, 2, s + 17u)) * smoothstep(0.0f, 0.4f, kPi - std::abs(a)), within);
            const float under = smoothstep(2.0f, 2.45f, std::abs(std::remainder(a, kTau)));   // 1 on the belly
            const float own = unit(21, q, k);
            const bool broken = own < 0.05f;
            const float edge = std::min(within, 1.0f - within);
            const float groove = 1.0f - smoothstep(0.0f, 0.07f, edge);
            float high = tall * (0.7f + 0.75f * own) * (1.0f - 0.62f * under) * (broken ? 0.4f : 1.0f);
            float lip = 1.0f + (pointed * (1.0f - std::abs(2.0f * within - 1.0f)) + 0.12f * (unit(22, q, k) - 0.5f) + 0.05f * fbm({a * 9.0f, at01(q) * 50.0f}, 3, s + 8u)) * (1.0f - 0.85f * under);
            if (broken) lip -= 0.16f + 0.1f * fbm({a * 14.0f, at01(q) * 90.0f}, 2, s + 9u);
            const float t = run[j][0];
            const float along = t > 0.1f ? t * lerp(1.0f, lip, smoothstep(0.2f, 0.9f, t)) : t;
            float off = run[j][1] > 0.0f ? run[j][1] * high : run[j][1];
            if (j >= 2 && j <= 9) off -= 0.055f * groove * (1.0f - 0.5f * under);
            const float z = z0 + len * along;
            if (j >= 2 && j <= 8) off += 0.030f * fbm({a * 3.0f, z / (0.6f * R)}, 5, s + 10u);
            const float deep = std::max(run[j][2], 0.75f * groove * (j >= 2 && j <= 8 ? 1.0f : 0.0f));
            const Part part = j <= 1 || j >= 9 ? kUnder : (under > 0.5f ? kBelly : kArmour);
            return Row{a, z, off, deep, part, own};
        };
        // The texture runs along the surface itself, not along its shadow on the axis: the walls of a plate stand steep, and a texture laid by the length only would be
        // drawn out into streaks down them (and round the body, by the angle only, where the body is wider than R).
        sheet(nu, 11, true, [&](int i, int j) {
            const Row r = row(i, j);
            const Vec3 p = around(r.a, std::clamp(r.z, 0.0f, b.length), r.off);
            const float round = kTau * static_cast<float>(i) / static_cast<float>(nu - 1) - kPi;
            if (arcs[static_cast<std::size_t>(i) * 11] < 0.0f) {   // (the column's length along the surface, once)
                float sum = 0.0f;
                Row prev = row(i, 0);
                Vec3 before = around(prev.a, std::clamp(prev.z, 0.0f, b.length), prev.off);
                arcs[static_cast<std::size_t>(i) * 11] = 0.0f;
                for (int jj = 1; jj < 11; ++jj) {
                    const Row q2 = row(i, jj);
                    const Vec3 at = around(q2.a, std::clamp(q2.z, 0.0f, b.length), q2.off);
                    sum += length(Vec3{at.x - before.x, at.y - before.y, q2.z - prev.z});
                    arcs[static_cast<std::size_t>(i) * 11 + static_cast<std::size_t>(jj)] = sum;
                    before = at;
                    prev = q2;
                }
            }
            const float arc = arcs[static_cast<std::size_t>(i) * 11 + static_cast<std::size_t>(j)];
            return Point{{p.x, p.y, r.z}, {round * std::max(std::hypot(p.x, p.y), 0.3f * R), uvAlong + arc}, kindOf(r.part, joint, r.deep, r.own)};
        }, [&](int, int j) { return Vec3{0.0f, 0.0f, z0 + len * (j >= 8 ? 0.7f : run[j][0])}; });
        // Water leaves it at the lip, most at the points of the plates.
        const int streams = many(22, 8);
        for (int i = 0; i < streams; ++i) {
            const float a = kTau * (static_cast<float>(i) + 0.8f * unit(23, q, static_cast<std::uint32_t>(i))) / static_cast<float>(streams);
            const float z = std::clamp(z0 + len * 0.98f, 0.0f, b.length);
            const Vec3 p = around(a, z, 0.17f * tall * (1.0f - 0.62f * smoothstep(2.0f, 2.45f, std::abs(std::remainder(a, kTau)))));
            b.drips.push_back({p, normalize(Vec3{p.x, p.y, 0.0f}), R * g0(z) * (0.07f + 0.20f * unit(24, q, static_cast<std::uint32_t>(i)) * unit(25, q, static_cast<std::uint32_t>(i))), unit(26, q, static_cast<std::uint32_t>(i))});
        }
    }
    float at01(std::uint32_t q) const { return unit(27, q); }
    float g0(float z) const { return girth(z) / R; }

    // What stands on the plates: blades down the back, hooks on the flanks, the lamps.
    void furniture(int seg, float z0, float len, float spineTall, float lampRow, float hooks) {
        const std::uint32_t q = static_cast<std::uint32_t>(seg);
        const float z = z0 + len * 0.5f, g = girth(std::clamp(z, 0.0f, b.length));
        if (z < 0.0f) return;
        const float near = table({{0.0f, 1.0f}, {0.06f, 1.25f}, {0.25f, 0.85f}, {0.6f, 0.5f}, {1.0f, 0.35f}}, z / b.length);
        const int blades = 1 + static_cast<int>(unit(30, q) * 2.6f);
        for (int k = 0; k < blades; ++k) {
            const float a = blades == 1 ? 0.10f * (unit(31, q) - 0.5f) : (static_cast<float>(k) / static_cast<float>(blades - 1) - 0.5f) * (0.34f + 0.3f * unit(32, q));
            const Vec3 p = around(a, z0 + len * (0.55f + 0.2f * unit(33, q, static_cast<std::uint32_t>(k))), 0.02f);
            const float tall = g * spineTall * near * (0.55f + 0.9f * unit(34, q, static_cast<std::uint32_t>(k)));
            horn(p, {std::sin(a) * 0.9f, std::cos(a), 0.75f}, {0.0f, -0.25f, 0.95f}, tall * 1.6f, tall * 0.55f, 0.30f, kHorn, 0, unit(35, q, static_cast<std::uint32_t>(k)), 9, 0.02f, tall * 0.9f);
        }
        for (const float sgn : {-1.0f, 1.0f}) {
            const std::uint32_t side = sgn > 0.0f ? 1u : 0u;
            if (unit(36, q, side) < 0.25f + 0.6f * hooks) {
                const float a = sgn * (1.45f + 0.5f * unit(37, q, side));
                const float size = g * (0.16f + 0.26f * unit(38, q, side)) * near;
                horn(around(a, z0 + len * 0.7f, 0.04f), {std::sin(a), std::cos(a) * 0.8f, 0.9f}, {0.0f, -0.5f, 0.8f}, size * 1.9f, size * 0.6f, 0.5f, kHorn, 0, unit(39, q, side), 9, 0.02f, size * 0.8f);
            }
            // The great lamps, one to a plate and here and there none; and the small ones that go with them.
            auto put = [&](float a, float t, float r, float own) {
                const float at = std::clamp(z0 + len * t, 0.0f, b.length);
                const float high = 0.05f + 0.06f * smoothstep(0.2f, 0.7f, t);
                const Vec3 p = around(a, at, high), e = around(a, at + 30.0f, high + 0.002f), f = around(a + 0.02f, at, high);
                Vec3 n = normalize(cross(f - p, e - p));
                if (dot(n, Vec3{p.x, p.y, 0.0f}) < 0.0f) n = n * -1.0f;
                lamp(p, n, r, kLamp, 0, own, r > 0.03f * R);
            };
            if (unit(40, q, side) > 0.10f) put(sgn * lampRow, 0.40f, g * (0.075f + 0.075f * unit(41, q, side) * unit(141, q, side)), unit(42, q, side));
            const int few = static_cast<int>(unit(43, q, side) * 5.0f);
            for (int k = 0; k < few; ++k) {
                const std::uint32_t id = side * 16u + static_cast<std::uint32_t>(k);
                put(sgn * (lampRow + 0.75f * (unit(44, q, id) - 0.35f)), 0.2f + 0.6f * unit(45, q, id), g * (0.012f + 0.022f * unit(46, q, id)), unit(47, q, id));
            }
            if (seg % 2 == 0 && unit(48, q, side) > 0.35f) put(sgn * 2.25f, 0.45f, g * 0.030f, unit(49, q, side));
        }
    }

    // ---- the head: in front of the body, z from 0 down to -headLength ----
    float mouthAt(float f) const { return R * table({{0.0f, -0.34f}, {0.30f, -0.30f}, {0.55f, -0.12f}, {0.80f, -0.16f}, {0.93f, -0.34f}, {1.0f, -0.62f}}, f); }
    // The skull's outside, `f` of the way to the snout, `a` -1..1 from the left corner of the mouth over the top to the right one.
    Vec3 skull(float f, float a, float* deep = nullptr) const {
        const float wide = R * table({{0.0f, 1.00f}, {0.12f, 1.26f}, {0.28f, 1.30f}, {0.50f, 1.00f}, {0.76f, 0.74f}, {0.90f, 0.58f}, {0.97f, 0.34f}, {1.0f, 0.0f}}, f);
        const float high = R * table({{0.0f, 0.95f}, {0.10f, 1.22f}, {0.28f, 1.18f}, {0.42f, 0.92f}, {0.70f, 0.66f}, {0.86f, 0.46f}, {0.95f, 0.12f}, {1.0f, -0.62f}}, f);
        const float an = a * 0.5f * kPi, c = std::cos(an), si = std::sin(an), m = mouthAt(f);
        const float px = std::copysign(std::pow(std::abs(si), 0.72f), si), py = std::pow(std::max(c, 0.0f), 0.80f);
        // Plates, each standing over the one behind it; a ridge over the eyes and one down the middle.
        const float rows = f * 5.2f + 0.9f * a * a + 0.16f * std::sin(a * 7.0f + at01(901)) + 0.10f * fbm({a * 4.0f, f * 3.0f}, 2, s + 13u), in = rows - std::floor(rows);
        float off = (0.17f * (1.0f - in) * smoothstep(0.0f, 0.07f, in) - 0.05f) * (1.0f - smoothstep(0.90f, 0.99f, f));
        const float brow = std::exp(-std::pow((std::abs(a) - 0.52f) / 0.10f, 2.0f)) * smoothstep(0.16f, 0.30f, f) * (1.0f - smoothstep(0.56f, 0.74f, f));
        const float hollow = std::exp(-std::pow((std::abs(a) - 0.74f) / 0.10f, 2.0f)) * smoothstep(0.26f, 0.36f, f) * (1.0f - smoothstep(0.54f, 0.66f, f));
        const float mid = std::exp(-std::pow(a / 0.07f, 2.0f)) * (1.0f - smoothstep(0.75f, 0.95f, f));
        const float cheek = std::exp(-std::pow((std::abs(a) - 0.86f) / 0.1f, 2.0f)) * std::exp(-std::pow((f - 0.16f) / 0.12f, 2.0f));
        const float column = std::abs(a) * 3.3f + 0.2f * std::floor(rows), across = std::abs(column - std::floor(column) - 0.5f) * 2.0f;
        const float groove = smoothstep(0.90f, 1.0f, across);
        off += 0.23f * brow - 0.20f * hollow + 0.12f * mid + 0.20f * cheek - 0.045f * groove;
        off *= 1.0f - smoothstep(0.93f, 1.0f, f);
        off += 0.045f * fbm({a * 4.0f + 3.0f, f * 10.0f}, 5, s + 14u) * (1.0f - smoothstep(0.93f, 1.0f, f));
        if (deep) *deep = std::max({0.8f * groove, 1.0f - smoothstep(0.0f, 0.06f, in), 0.5f * hollow});
        return {px * (wide + off * R), m + py * (high - m + off * R), -f * b.headLength};
    }
    Vec3 skullNormal(float f, float a) const {
        const Vec3 p = skull(f, a), e = skull(f + 0.012f, a), g = skull(f, a + 0.02f);
        Vec3 n = normalize(cross(g - p, e - p));
        if (dot(n, p - Vec3{0.0f, mouthAt(f), p.z}) < 0.0f) n = n * -1.0f;
        return n;
    }

    void head() {
        const float L = b.headLength;
        const int nv = many(150, 24), over = many(120, 24) + 1;
        sheet(over, nv, false, [&](int i, int j) {
            const float f = 1.0f - 1.06f * std::pow(1.0f - static_cast<float>(j) / static_cast<float>(nv - 1), 1.3f), a = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(over - 1);
            float deep = 0.0f;
            Vec3 p = skull(std::max(f, 0.0f), a, &deep);
            p.z = -f * L;
            return Point{p, {a * 1.7f * R, f * L}, kindOf(kArmour, 0, deep, unit(50, static_cast<std::uint32_t>(std::max(f, 0.0f) * 6.0f), static_cast<std::uint32_t>((a + 1.0f) * 3.3f)))};
        }, [&](int, int j) { const float f = std::clamp(1.0f - 1.06f * std::pow(1.0f - static_cast<float>(j) / static_cast<float>(nv - 1), 1.3f), 0.0f, 0.96f); return Vec3{0.0f, mouthAt(f), -f * L}; });
        // The roof of the mouth.
        const int inner = many(28, 10) + 1;
        sheet(inner, nv, false, [&](int i, int j) {
            const float f = static_cast<float>(j) / static_cast<float>(nv - 1), a = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(inner - 1);
            const Vec3 edge = skull(f, 1.0f);
            const float ribs = 0.02f * std::sin(f * 120.0f) * (1.0f - a * a);
            return Point{{edge.x * a * 0.995f, edge.y + R * (0.20f * (1.0f - a * a) * (1.0f - f) + ribs), edge.z}, {a * R, f * L}, kindOf(kFlesh, 0, 0.5f, 0.5f)};
        }, [&](int, int j) { const float f = static_cast<float>(j) / static_cast<float>(nv - 1); return Vec3{0.0f, R * 1.2f, -f * L}; });

        // The throat: a ring of fire with teeth round it, far back.
        for (int ring = 0; ring < 3; ++ring) {
            const float r = R * (0.60f - 0.13f * static_cast<float>(ring)), z = -L * (0.17f - 0.045f * static_cast<float>(ring));
            const int n = 20 - 3 * ring;
            for (int k = 0; k < n; ++k) {
                const float a = kTau * (static_cast<float>(k) + 0.5f * static_cast<float>(ring)) / static_cast<float>(n);
                const Vec3 out{std::cos(a), std::sin(a) * 0.62f, 0.0f};
                horn(out * r + Vec3{0.0f, -0.42f * R, z}, out * -0.6f + Vec3{0.0f, 0.0f, -0.8f}, out * -0.9f, R * 0.20f, R * 0.055f, 0.7f, kTooth, 0, unit(51, static_cast<std::uint32_t>(k), static_cast<std::uint32_t>(ring)), 5);
            }
        }
        const int tn = many(36, 12) + 1;
        sheet(tn, 9, true, [&](int i, int j) {
            const float a = kTau * static_cast<float>(i) / static_cast<float>(tn - 1), t = static_cast<float>(j) / 8.0f;
            const float r = R * lerp(0.74f, 0.06f, t) * (1.0f + 0.05f * std::sin(a * 9.0f));
            return Point{{std::cos(a) * r, -0.42f * R + std::sin(a) * r * 0.62f, -L * lerp(0.20f, -0.05f, t)}, {a * R, t}, kindOf(kFurnace, 0, 0.0f, t)};
        }, [&](int, int) { return Vec3{0.0f, -0.42f * R, L * 2.0f}; });

        teeth();
        jaws();
        bulkhead();
        ruff();
        // The eyes, in the hollow under the brow; no two the same, and the sides do not match. The lens on the forehead is no eye.
        for (const float sgn : {-1.0f, 1.0f}) {
            const std::uint32_t side = sgn > 0.0f ? 1u : 0u;
            static constexpr float spot[6][3] = {{0.40f, 0.735f, 0.145f}, {0.495f, 0.725f, 0.090f}, {0.335f, 0.79f, 0.062f}, {0.55f, 0.75f, 0.045f}, {0.45f, 0.82f, 0.038f}, {0.30f, 0.71f, 0.032f}};
            for (int k = 0; k < 6; ++k) {
                const auto id = side * 8u + static_cast<std::uint32_t>(k);
                if (k > 1 && unit(60, id) < 0.22f) continue;
                const float f = spot[k][0] + 0.02f * (unit(61, id) - 0.5f), a = sgn * (spot[k][1] + 0.03f * (unit(62, id) - 0.5f));
                if (k == 0 && sgn > 0.0f) b.eye = skull(f, a), b.eyeOut = skullNormal(f, a);
                // Set into the skin, not on it: the foot of the lid is under the surface so that the skin runs up into it, and the eye shows a little of its dome.
                const float re = R * spot[k][2] * (0.85f + 0.3f * unit(63, id));
                lamp(skull(f, a) - skullNormal(f, a) * (0.22f * re), skullNormal(f, a), re, kEye, 0, unit(64, id));
            }
        }
        lamp(skull(0.60f, 0.0f), skullNormal(0.60f, 0.0f), R * 0.095f, kLamp, 0, 0.97f);
        for (int k = 0; k < 9; ++k) {   // lights along the skull
            const float f = 0.08f + 0.085f * static_cast<float>(k);
            for (const float sgn : {-1.0f, 1.0f}) lamp(skull(f, sgn * 0.33f), skullNormal(f, sgn * 0.33f), R * (0.016f + 0.016f * unit(65, static_cast<std::uint32_t>(k))), kLamp, 0, unit(66, static_cast<std::uint32_t>(k)), false);
        }
        // The crown: horns swept back from behind the skull, the longest on top.
        const int crown = 9 + static_cast<int>(unit(70) * 7.0f);
        const float crownLong = 0.75f + 1.15f * unit(71), spread = 0.35f + 0.5f * unit(72);
        for (int k = 0; k < crown; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(crown - 1) * 2.0f - 1.0f, a = t * 0.96f;
            const Vec3 p = skull(0.07f + 0.04f * unit(73, static_cast<std::uint32_t>(k)), a);
            const Vec3 out = normalize(Vec3{p.x, p.y + 0.2f * R, 0.0f});
            const float len = R * crownLong * (1.15f - 0.5f * std::abs(t)) * (0.7f + 0.6f * unit(74, static_cast<std::uint32_t>(k)));
            const Vec3 dir = normalize(out * spread + Vec3{0.0f, 0.0f, 1.0f});
            const float wide = R * (0.17f + 0.10f * unit(76, static_cast<std::uint32_t>(k)));
            horn(p - out * (1.25f * wide) - dir * (0.20f * R), dir, out * (0.55f - 0.9f * unit(75)) + Vec3{0.0f, 0.15f, 0.3f}, len + 0.45f * R, wide, 0.62f, kHorn, 9, unit(77, static_cast<std::uint32_t>(k)), 14);   // (joint 9: fast to the head, not bent with the neck)
        }
        for (const float sgn : {-1.0f, 1.0f})   // the cheeks' spurs
            for (int k = 0; k < 3; ++k) {
                const float f = 0.10f + 0.10f * static_cast<float>(k);
                horn(skull(f, sgn * 0.93f), {sgn * 0.75f, -0.35f, 0.8f}, {sgn * 0.1f, 0.3f, 0.8f}, R * (0.55f - 0.11f * static_cast<float>(k)), R * 0.16f, 0.5f, kHorn, 0, unit(78, static_cast<std::uint32_t>(k)));
            }
        // (no arms: the grapplers are gone)
        // And water off the skull: its edge and its snout.
        for (int k = 0; k < 30; ++k) {
            const float f = 0.05f + 0.94f * unit(80, static_cast<std::uint32_t>(k)), sgn = k % 2 ? 1.0f : -1.0f;
            b.drips.push_back({skull(f, sgn * 0.98f), {sgn * 0.8f, -0.6f, 0.0f}, R * (0.05f + 0.13f * unit(81, static_cast<std::uint32_t>(k))), unit(82, static_cast<std::uint32_t>(k))});
        }
    }

    // The back of the head: from the skull's rim, all round, in to the neck and across it, behind the fire in the throat. Without it one looks in.
    void bulkhead() {
        const float L = b.headLength, m = mouthAt(0.0f), neck = girth(0.0f);
        const int nu = many(120, 24) + 1;
        auto rim = [&](float a) {   // a: -pi..pi from the top
            const float half = 0.5f * kPi;
            if (std::abs(a) <= half) {
                const Vec3 p = skull(0.0f, a / half);
                return Vec3{p.x, p.y, 0.058f * L};
            }
            const float an = std::abs(a) - half, side = a > 0.0f ? 1.0f : -1.0f;
            const Vec3 corner = skull(0.0f, side);
            return Vec3{corner.x * std::cos(an), m - (m + neck * 0.86f) * std::sin(an), 0.058f * L * std::cos(an)};
        };
        sheet(nu, 5, true, [&](int i, int j) {
            const float a = kTau * static_cast<float>(i) / static_cast<float>(nu - 1) - kPi;
            const Vec3 outer = rim(i == nu - 1 ? -kPi : a), inner{std::sin(a) * neck * 0.90f, std::cos(a) * neck * 0.80f, 0.07f * L};
            Vec3 p = j == 0 ? outer : j == 1 ? lerp(outer, inner, 0.5f) + Vec3{0.0f, 0.0f, 0.025f * L} : j == 2 ? inner : j == 3 ? inner * 0.5f + Vec3{0.0f, -0.20f * R, 0.04f * L} : Vec3{0.0f, -0.42f * R, 0.072f * L};
            return Point{p, {a * R, static_cast<float>(j) * 0.3f * R}, kindOf(j < 3 ? kUnder : kFlesh, 0, j == 0 ? 0.2f : 0.6f, 0.5f)};
        }, [&](int, int j) { return Vec3{0.0f, -0.3f * R, j < 3 ? -0.5f * R : -2.0f * R}; });
    }

    // Between the skull and the body: the body's own plates and spines, swollen to the skull's width and soft.
    void ruff() {
        const float L = b.headLength;
        swell_ = 0.24f;
        for (int k = 0; k < 3; ++k) {
            const float z0 = L * (0.012f + 0.052f * static_cast<float>(k)), len = L * 0.070f;
            plate(911 + k, z0, len, 9 + 2 * (k % 2), 0.24f, 0.90f - 0.15f * static_cast<float>(k), kSoft);
            const int n = 15 - 2 * k;
            for (int i = 0; i < n; ++i) {
                const auto id = static_cast<std::uint32_t>(i + 20 * k);
                const float a = kTau * (static_cast<float>(i) + 0.5f * static_cast<float>(k % 2) + 0.4f * (unit(201, id) - 0.5f)) / static_cast<float>(n) - kPi;
                const float high = std::max(std::cos(a), 0.0f), tall = R * (0.16f + 0.34f * high) * (0.6f + 0.8f * unit(202, id));
                horn(around(a, z0 + len * 0.75f, -0.14f), {std::sin(a) * 0.7f, std::cos(a) * 0.7f, 1.0f}, {0.0f, -0.15f, 0.9f}, tall * 1.5f + 0.2f * R, tall * 0.36f, 0.34f, kHorn, kSoft, unit(203, id), 7);
            }
        }
        swell_ = 0.0f;
    }

    void teeth() {
        const int n = 19;
        for (const float sgn : {-1.0f, 1.0f}) {
            for (int k = 0; k < n; ++k) {
                const auto id = static_cast<std::uint32_t>(k) + (sgn > 0.0f ? 64u : 0u);
                const float f = 0.20f + 0.62f * std::pow(static_cast<float>(k) / static_cast<float>(n - 1), 0.85f);
                const Vec3 p = skull(f, sgn * 0.995f);
                const bool fang = k % 5 == 3 || k == n - 2;
                const float len = R * (fang ? 0.62f : 0.20f + 0.18f * unit(90, id)) * (0.75f + 0.35f * f);
                // (rooted well inside: towards the snout the jaw's edge falls away, and a root that only sat on it would hang in the air)
                const float thick = skull(f, sgn * 0.80f).y - p.y, sink = std::min(len * 0.32f, std::max(0.55f * thick, 0.0f));   // (and never out through the top)
                // It comes out under the lip, a root's width in from the skull's side, and its root runs up and inwards: nowhere does that show outside.
                const Vec3 dir = normalize(Vec3{sgn * 0.16f, -1.0f, 0.12f});
                const float wide = (len + sink) * 0.25f, in = std::max(std::abs(p.x) - 1.15f * wide, 0.35f * std::abs(p.x));
                horn(Vec3{sgn * in, p.y, p.z} - dir * sink, dir, {sgn * -0.25f, 0.0f, 0.35f}, len + sink, wide, 0.75f, kTooth, 0, unit(91, id), 8);
            }
        }
    }

    // The lower jaw is two, side by side, each on a hinge of its own: shut they make one chin, open they part.
    void jaws() {
        const float L = b.headLength;
        for (int half = 0; half < 2; ++half) {
            const float sgn = half ? 1.0f : -1.0f;
            const int joint = 1 + half, nv = many(110, 16), nu = many(64, 14) + 1;
            auto hull = [&](float t, float c, float* deep) {   // c round it from the middle over the top, the outside and the keel back to the middle
                const float f = lerp(0.08f, 0.985f, t), e = std::max((t - 0.86f) / 0.14f, 0.0f), blunt = std::sqrt(std::max(1.0f - e * e, 0.0f));
                const float wide = R * table({{0.0f, 1.02f}, {0.15f, 1.22f}, {0.30f, 1.24f}, {0.50f, 0.98f}, {0.76f, 0.72f}, {1.0f, 0.60f}}, f) * blunt, top = mouthAt(f) - 0.008f * R;
                const float tall = R * table({{0.0f, 0.66f}, {0.25f, 0.72f}, {0.6f, 0.50f}, {0.88f, 0.42f}, {1.0f, 0.36f}}, t) * blunt;
                const float rows = t * 5.0f + 0.25f * c, in = rows - std::floor(rows);
                const float off = R * (1.0f - smoothstep(0.9f, 1.0f, t)) * (0.12f * (1.0f - in) * smoothstep(0.0f, 0.08f, in) + 0.03f * fbm({c * 6.0f, t * 12.0f}, 3, s + 15u));
                if (deep) *deep = 1.0f - smoothstep(0.0f, 0.07f, in);
                float x, y;
                if (c < 0.25f) x = wide * lerp(-0.025f, 1.0f, c * 4.0f), y = top - R * blunt * (0.16f * std::sin(c * 4.0f * kPi) * (1.0f - 0.6f * t) + 0.022f * std::sin(t * 130.0f + 3.0f * c) * std::sin(c * 4.0f * kPi));
                else if (c > 0.80f) {   // the side between the halves: up from the keel, ribbed, hollow behind the ribs
                    const float u = (c - 0.80f) / 0.20f, rib = std::pow(std::abs(std::sin(t * 46.0f + 1.5f * u)), 0.6f);
                    x = -0.025f * wide + R * blunt * (0.16f * std::sin(u * kPi) * (1.15f - rib));
                    y = top - tall * (1.0f - u);
                } else {
                    const float an = (c - 0.25f) / 0.55f * 0.5f * kPi;
                    x = -0.025f * wide + (1.025f * wide + off) * std::pow(std::cos(an), 0.65f);
                    y = top - (tall + off) * std::pow(std::sin(an), 0.8f);
                }
                return Vec3{sgn * x, y, -f * L};
            };
            for (int k = 0; k < 13; ++k) {   // a second row on the inner edge, hooked back
                const auto id = static_cast<std::uint32_t>(k + 70 * half);
                const Vec3 p = hull(0.10f + 0.70f * static_cast<float>(k) / 12.0f, 0.02f, nullptr);
                const float len = R * (0.14f + 0.14f * unit(193, id));
                horn({p.x + sgn * 0.03f * R, p.y - 0.03f * R, p.z}, {sgn * 0.15f, 1.0f, 0.2f}, {0.0f, 0.0f, 0.9f}, len, len * 0.32f, 0.7f, kTooth, joint, unit(194, id), 5);
            }
            sheet(nu, nv, true, [&](int i, int j) {
                const float t = static_cast<float>(j) / static_cast<float>(nv - 1), c = static_cast<float>(i) / static_cast<float>(nu - 1);
                float deep = 0.0f;
                const Vec3 p = c > 0.999f ? hull(t, 0.0f, nullptr) : hull(t, c, &deep);
                const bool in = c < 0.24f || c > 0.81f;
                return Point{p, {c * 2.2f * R, t * L}, kindOf(in ? kFlesh : kArmour, joint, in ? 0.5f : deep, unit(92, static_cast<std::uint32_t>(t * 5.0f), static_cast<std::uint32_t>(half)))};
            }, [&](int, int j) {
                const float t = static_cast<float>(j) / static_cast<float>(nv - 1);
                const Vec3 p = hull(t, 0.2f, nullptr), q = hull(t, 0.72f, nullptr);
                return (p + q) * 0.5f;
            });
            {   // the floor of the throat: from the neck's wall out to this jaw, and stretched as the jaws part
                const Vec3 foot{0.0f, -girth(0.0f) * 0.86f, 0.058f * L};
                for (const float face : {-1.0f, 1.0f}) {   // its underside, and in the mouth its top
                const std::size_t first = b.vertices.size();
                sheet(2, 14, false, [&](int i, int j) {   // two edges: drawn out flat between them
                    const float u = static_cast<float>(i), t = 0.34f * static_cast<float>(std::max(j - 1, 0)) / 12.0f;
                    const Vec3 edge = hull(t, 0.90f, nullptr), middle{0.0f, edge.y - R * (0.10f + 0.10f * std::sin(t / 0.34f * kPi)), edge.z};
                    const Vec3 p = (j == 0 ? foot + Vec3{sgn * u * 0.10f * R, 0.0f, 0.0f} : lerp(middle, edge, u)) + Vec3{0.0f, face * 0.012f * R, 0.0f};
                    return Point{p, {u * 2.4f * R, t * L}, kindOf(face < 0.0f ? kUnder : kFlesh, j == 0 ? 0 : i == 0 ? 7 : joint, 0.6f, 0.5f)};
                }, [&](int i, int j) {
                    const float t = 0.34f * static_cast<float>(std::max(j - 1, 0)) / 12.0f;
                    return Vec3{sgn * static_cast<float>(i) * 0.3f * R, hull(t, 0.90f, nullptr).y - face * 2.0f * R, -(0.08f + 0.905f * t) * L};
                });
                // (shut, it lies folded on end; its light is for how it lies pulled out flat)
                for (std::size_t v = first; v < b.vertices.size(); ++v) b.vertices[v].normal = normalize(Vec3{0.0f, face, 0.15f});
                }
            }
            {   // and closed at its hinge end: a rounded knuckle, plate over plate like the rest of it
                const Vec3 mid = (hull(0.0f, 0.2f, nullptr) + hull(0.0f, 0.72f, nullptr)) * 0.5f;
                const int rows = many(16, 7);
                sheet(nu, rows, true, [&](int i, int j) {
                    const float c = static_cast<float>(i) / static_cast<float>(nu - 1), t = static_cast<float>(j) / static_cast<float>(rows - 1);
                    const Vec3 edge = hull(0.0f, c > 0.999f ? 0.0f : c, nullptr);
                    const float step_ = t * 3.0f + 0.35f * std::sin(c * 6.0f * kTau), in = step_ - std::floor(step_);
                    const Vec3 flat_ = lerp(edge, mid, 1.0f - std::cos(t * 0.5f * kPi));
                    const Vec3 p = flat_ + normalize(flat_ - mid + Vec3{0.0f, 0.0f, 0.3f * R}) * (0.09f * R * in * (1.0f - t)) + Vec3{0.0f, 0.0f, 0.42f * R * std::sin(t * 0.5f * kPi)};
                    return Point{p, {c * 2.2f * R, t * 0.9f * R}, kindOf(kArmour, joint, 1.0f - smoothstep(0.0f, 0.18f, in), unit(92, static_cast<std::uint32_t>(step_), static_cast<std::uint32_t>(c * 7.0f)))};
                }, [&](int, int) { return mid + Vec3{0.0f, 0.0f, -R}; });
            }
            for (int k = 0; k < 16; ++k) {
                const auto id = static_cast<std::uint32_t>(k + 40 * half);
                const float t = 0.16f + 0.68f * static_cast<float>(k) / 15.0f;
                const Vec3 p = hull(t, 0.235f, nullptr);
                const float len = R * (k % 4 == 2 ? 0.50f : 0.18f + 0.15f * unit(93, id)) * (0.8f + 0.3f * t);
                horn({p.x * 0.90f, p.y - 0.02f * R, p.z}, {sgn * 0.10f, 1.0f, 0.10f}, {sgn * -0.2f, 0.0f, 0.35f}, len, len * 0.30f, 0.75f, kTooth, joint, unit(94, id), 6);
            }
            for (int k = 0; k < 12; ++k) {   // water off its lower edge
                const auto id = static_cast<std::uint32_t>(k + 20 * half);
                b.drips.push_back({hull(0.08f + 0.88f * unit(180, id), 0.55f, nullptr), {sgn * 0.6f, -0.8f, 0.0f}, R * (0.05f + 0.13f * unit(181, id)), unit(182, id), static_cast<float>(joint)});
            }
            for (int k = 0; k < 3; ++k) {   // barbels under the chin
                const auto id = static_cast<std::uint32_t>(k + 8 * half);
                const Vec3 p = hull(0.45f + 0.2f * static_cast<float>(k), 0.68f, nullptr);
                horn(p, {sgn * 0.35f, -1.0f, 0.5f}, {sgn * 0.3f, 0.35f, 1.6f}, R * (1.3f + 1.5f * unit(95, id)), R * 0.075f, 1.0f, kUnder, joint, unit(96, id), 16, 0.12f);
            }
            for (int k = 0; k < 4; ++k) {
                const Vec3 p = hull(0.2f + 0.2f * static_cast<float>(k), 0.43f, nullptr);
                lamp(p, normalize(Vec3{sgn, -0.35f, 0.0f}), R * 0.028f, kLamp, joint, unit(97, static_cast<std::uint32_t>(k), static_cast<std::uint32_t>(half)), false);
            }
        }
    }

    // Four arms under the jaw's hinge, folded along it: the machine in it. Each two long pieces and a claw of three.
    void arms() {
        const float L = b.headLength;
        for (int k = 0; k < 4; ++k) {
            const float sgn = k % 2 ? 1.0f : -1.0f, back = k < 2 ? 0.0f : 1.0f;
            const int joint = 3 + k;
            const float own = unit(98, static_cast<std::uint32_t>(k));
            const Vec3 root{sgn * R * (0.72f - 0.16f * back), -R * (0.72f + 0.10f * back), -L * (0.06f - 0.10f * back)};
            const Vec3 elbow = root + Vec3{sgn * R * 0.50f, -R * (0.80f + 0.1f * own), -R * (0.15f - 0.6f * back)};
            const Vec3 wrist = elbow + Vec3{sgn * R * -0.18f, -R * 0.18f, -R * (1.45f - 0.35f * back)};
            limb(root, elbow, R * 0.17f, R * 0.12f, joint, own);
            limb(elbow, wrist, R * 0.125f, R * 0.075f, joint, own);
            limb(lerp(root, elbow, 0.25f) + Vec3{0.0f, 0.0f, R * 0.17f}, lerp(root, elbow, 0.95f) + Vec3{0.0f, 0.0f, R * 0.14f}, R * 0.045f, R * 0.03f, joint, own);   // its ram
            lamp(elbow + Vec3{sgn * R * 0.12f, 0.0f, 0.0f}, {sgn, 0.0f, 0.0f}, R * 0.05f, kLamp, joint, own);
            for (int c = 0; c < 3; ++c) {
                const float a = kTau * static_cast<float>(c) / 3.0f + own;
                const Vec3 out{std::cos(a), std::sin(a), 0.0f};
                horn(wrist + out * (0.05f * R), out * 0.9f + Vec3{0.0f, 0.0f, -0.8f}, out * -1.5f + Vec3{0.0f, 0.0f, -0.6f}, R * 0.62f, R * 0.095f, 0.6f, kMachine, joint, own, 8);
            }
        }
    }
};

Look lookOf(std::uint32_t seed) {
    // The colours the species comes in.
    static const Look kinds[] = {
        {{0.010f, 0.013f, 0.019f}, {0.050f, 0.066f, 0.084f}, {0.05f, 0.30f, 0.45f}, {0.60f, 0.95f, 1.00f}, {0.08f, 0.60f, 1.00f}, 1.0f, 0.75f, 0.25f, "BLACK-BLUE"},
        {{0.020f, 0.009f, 0.030f}, {0.095f, 0.052f, 0.125f}, {0.42f, 0.12f, 0.60f}, {0.95f, 0.70f, 1.00f}, {0.62f, 0.22f, 1.00f}, 1.0f, 0.6f, 0.15f, "DEEP PURPLE"},
        {{0.012f, 0.020f, 0.012f}, {0.070f, 0.094f, 0.060f}, {0.20f, 0.55f, 0.22f}, {0.85f, 1.00f, 0.62f}, {0.25f, 1.00f, 0.45f}, 1.2f, 0.45f, 0.35f, "MUTED GREEN"},
        {{0.026f, 0.008f, 0.007f}, {0.130f, 0.042f, 0.030f}, {0.60f, 0.10f, 0.06f}, {1.00f, 0.62f, 0.32f}, {1.00f, 0.20f, 0.07f}, 0.9f, 0.8f, 0.45f, "DARK RED"},
        {{0.020f, 0.015f, 0.011f}, {0.110f, 0.074f, 0.048f}, {0.30f, 0.22f, 0.12f}, {0.55f, 0.95f, 1.00f}, {0.05f, 0.75f, 0.95f}, 0.7f, 1.0f, 0.95f, "BROWN-BLACK"},
        {{0.060f, 0.064f, 0.070f}, {0.200f, 0.210f, 0.225f}, {0.45f, 0.55f, 0.70f}, {1.00f, 0.97f, 0.88f}, {0.35f, 0.75f, 1.00f}, 0.6f, 1.2f, 0.30f, "GREY METAL"},
        {{0.008f, 0.016f, 0.020f}, {0.040f, 0.090f, 0.090f}, {0.85f, 0.35f, 0.95f}, {0.72f, 1.00f, 0.90f}, {0.15f, 0.95f, 0.80f}, 1.3f, 0.5f, 0.10f, "OIL SHEEN"},
    };
    constexpr std::uint32_t n = sizeof kinds / sizeof kinds[0];
    Look l = kinds[seed % n];
    auto vary = [&](Vec3& c, std::uint32_t k, float by) {
        c.x *= 1.0f + by * (hashUnit(hashCoord(seed, static_cast<std::int32_t>(k), 1)) - 0.5f);
        c.y *= 1.0f + by * (hashUnit(hashCoord(seed, static_cast<std::int32_t>(k), 2)) - 0.5f);
        c.z *= 1.0f + by * (hashUnit(hashCoord(seed, static_cast<std::int32_t>(k), 3)) - 0.5f);
    };
    vary(l.dark, 1, 0.5f);
    vary(l.light, 2, 0.5f);
    vary(l.lamp, 3, 0.25f);
    vary(l.seam, 4, 0.3f);
    return l;
}

}  // namespace

Build build(std::uint32_t seed, float length, float radius, float detail) {
    Build b;
    b.seed = seed;
    b.length = length;
    b.radius = radius;
    b.headLength = radius * 0.70f * (4.2f + 1.2f * hashUnit(hashCombine(seed, 77u)));   // (the skull, thirty per cent shorter)
    b.look = lookOf(seed);
    Maker m{b, detail, landnoise::seed32(hashCombine(seed, tag("WORM"))), radius};
    m.body();
    m.head();
    return b;
}

// ---- the way it swims ---------------------------------------------------------------------------------------------------------------------------

Track::Track(std::uint32_t seed, float scale, Vec3 origin) : seed_(landnoise::seed32(hashCombine(seed, tag("SWIM")))), scale_(scale) {
    heading_ = kTau * hashUnit(hashCombine(seed_, 1u));
    points_.push_back(origin + Vec3{0.0f, -7000.0f * scale, 0.0f});
}

// One arc after another, up and down in turn, each as steep as it is tall, with no corner between them: the slope is nothing at the top and at the bottom.
void Track::arc(bool up) {
    auto own = [&](std::uint32_t k) { return hashUnit(hashCoord(seed_, arcs_, static_cast<std::int32_t>(k))); };
    const float now = points_.back().y;
    // Most rises are the great ones, twelve to twenty kilometres; every third or so only lifts its back out.
    const float to = scale_ * (up ? (own(2) < 0.35f ? 1500.0f + 4500.0f * own(3) : 12000.0f + 8000.0f * own(3)) : -(5000.0f + 5000.0f * own(4)));
    const float tall = std::abs(to - now), steep = std::clamp(0.45f + tall / (scale_ * 21000.0f), 0.5f, 1.42f);
    float share = 0.0f;
    for (int i = 0; i < 64; ++i) share += std::sin(steep * std::sin(kPi * (static_cast<float>(i) + 0.5f) / 64.0f)) / 64.0f;
    const int n = std::max(8, static_cast<int>(tall / share / kStep));
    float turn = (own(5) - 0.5f) * (up ? 0.5f : 1.5f);
    if (leash_ > 0.0f) {
        const float dx = home_.x - points_.back().x, dz = home_.z - points_.back().z, away = std::hypot(dx, dz);
        if (away > leash_) {
            const float back = std::remainder(std::atan2(dx, -dz) - heading_, kTau);   // (heading 0 is toward -z)
            turn = lerp(turn, std::clamp(back, -1.0f, 1.0f), saturate((away - leash_) / leash_));
        }
    }
    Leap& l = leaps_.back();
    for (int i = 0; i < n; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
        const float slope = (up ? 1.0f : -1.0f) * steep * std::sin(kPi * t);
        heading_ += turn / static_cast<float>(n) * (1.0f - std::cos(kTau * t));
        if (shallow_) {   // land ahead: round, to whichever side is the deeper
            auto ahead = [&](float off) { return points_.back() + Vec3{std::sin(heading_ + off), 0.0f, -std::cos(heading_ + off)} * (12000.0f * scale_); };
            if (shallow_(ahead(0.0f))) heading_ += !shallow_(ahead(1.2f)) ? 0.06f : -0.06f;
        }
        const Vec3 p = points_.back(), q = p + Vec3{std::sin(heading_) * std::cos(slope), std::sin(slope), -std::cos(heading_) * std::cos(slope)} * kStep;
        if ((p.y <= 0.0f) != (q.y <= 0.0f)) {
            (up ? l.rise : l.fall) = (static_cast<double>(points_.size() - 1) + static_cast<double>(p.y / (p.y - q.y))) * static_cast<double>(kStep);
            if (up) l.cot = std::min(std::cos(slope) / std::max(std::sin(slope), 0.01f), 2.5f);
        }
        l.top = std::max(l.top, q.y);
        points_.push_back(q);
    }
    ++arcs_;
}

void Track::grow(double u) {
    while (leaps_.empty() || leaps_.back().to < u + 8.0 * static_cast<double>(kStep)) {
        leaps_.push_back({});
        leaps_.back().from = static_cast<double>(points_.size() - 1) * static_cast<double>(kStep);
        arc(true);
        arc(false);
        leaps_.back().to = static_cast<double>(points_.size() - 1) * static_cast<double>(kStep);
    }
}

Vec3 Track::at(double u) {
    if (u < 0.0) return points_[0] + Vec3{0.0f, static_cast<float>(u), 0.0f};   // (before its beginning: straight up from below)
    grow(u);
    const double f = u / static_cast<double>(kStep);
    const auto i = static_cast<std::size_t>(f);
    const float t = static_cast<float>(f - static_cast<double>(i));
    const Vec3 a = points_[i > 0 ? i - 1 : 0], b = points_[i], c = points_[i + 1], d = points_[std::min(i + 2, points_.size() - 1)];
    return (b * 2.0f + (c - a) * t + (a * 2.0f - b * 5.0f + c * 4.0f - d) * (t * t) + (b * 3.0f - a - c * 3.0f + d) * (t * t * t)) * 0.5f;
}

Vec3 Track::way(double u) { return normalize(at(u + 150.0) - at(u - 150.0)); }

Leap Track::leap(double u) {
    grow(u);
    for (std::size_t i = leaps_.size(); i-- > 0;)
        if (leaps_[i].from <= u) return leaps_[i];
    return leaps_.front();
}

// The body's frame where the track is at `u`: its back to the sky as near as it can be.
Frame frame(Track& track, double u) {
    Frame f;
    f.middle = track.at(u);
    const Vec3 t = track.way(u);
    f.up = normalize(Vec3{0.0f, 1.0f, 0.0f} - t * t.y);
    f.back = t * -1.0f;
    f.right = cross(f.up, f.back);
    return f;
}

Vec3 onBody(Track& track, double u, Vec3 local) {
    const Frame f = frame(track, u - static_cast<double>(std::max(local.z, 0.0f)));
    return f.middle + f.right * local.x + f.up * local.y + f.back * std::min(local.z, 0.0f);
}

Pose pose(const Build& b, Track& track, double u) {
    Pose p;
    p.step = b.length / static_cast<float>(kSpinePoints - 1);
    for (int i = 0; i < kSpinePoints; ++i) {
        const double at = u - static_cast<double>(p.step) * i;
        const Frame f = frame(track, at);
        const Leap l = track.leap(at);
        p.point[i] = {f.middle.x, f.middle.y, f.middle.z, static_cast<float>((at - l.rise) / static_cast<double>(kSpeed))};
        p.up[i] = {f.up.x, f.up.y, f.up.z, l.cot};
    }
    return p;
}

float radiusAt(const Build& b, double z) {
    if (z < 0.0) return b.radius * table({{0.0f, 1.12f}, {0.12f, 1.34f}, {0.30f, 1.34f}, {0.50f, 1.10f}, {0.76f, 0.84f}, {0.90f, 0.62f}, {1.0f, 0.06f}}, static_cast<float>(-z) / b.headLength);
    return 1.12f * girthOf(b.length, b.radius, static_cast<float>(z));
}

// The head is straight and reaches far in front of the track's point, so its snout's touch is worked out from where it really is, not from the track.
void contacts(const Build& b, Track& track, double u, std::vector<Contact>& out) {
    const double length = static_cast<double>(b.length), head = static_cast<double>(b.headLength), speed = static_cast<double>(kSpeed), R = static_cast<double>(b.radius);
    auto smooth = [](double a, double c, double x) { x = std::clamp((x - a) / (c - a), 0.0, 1.0); return x * x * (3.0 - 2.0 * x); };
    const Vec3 base = track.at(u), f = track.way(u), snout = base + f * b.headLength;
    const Leap now = track.leap(u);
    for (double at = std::max(u - length - 300.0 * speed, 0.0); at <= u + 1.0;) {
        const Leap l = track.leap(at);
        at = l.to + 1.0;
        for (int k = 0; k < 2; ++k) {
            const bool up = k == 0;
            const double e = up ? l.rise : l.fall;
            double z = u - e;
            Contact c;
            c.up = up;
            if (z < 0.0) {   // the head's
                if (l.from != now.from || (up ? f.y < 0.05f : f.y > -0.02f)) continue;
                if ((base.y > 0.0f) != (snout.y > 0.0f)) z = static_cast<double>(base.y / f.y);
                else {
                    if (!up || snout.y > 0.0f) continue;
                    const double wait = static_cast<double>(-snout.y / f.y) / speed;   // it comes: the water over it begins to boil
                    if (wait > 60.0) continue;
                    c.at = snout + f * static_cast<float>(wait * speed);
                    c.age = static_cast<float>(-wait);
                    c.boil = static_cast<float>(smooth(60.0, 4.0, wait));
                    c.dome = static_cast<float>(smooth(26.0, 0.0, wait));
                    c.way = f;
                    c.patch = static_cast<float>(R * (0.45 + 0.75 * static_cast<double>(c.boil)));
                    c.foam = 0.55f * c.boil;
                    out.push_back(c);
                    continue;
                }
                c.at = base + f * static_cast<float>(-z);
                c.way = f;
            } else {
                c.at = track.at(e);
                c.way = track.way(e);
            }
            c.z = static_cast<float>(z);
            const double age = (z + head) / speed, left = (z - length) / speed;
            c.age = static_cast<float>(std::max(age, 0.0));
            if (left > 300.0) continue;
            const double fade = left > 0.0 ? std::exp(-left / 80.0) : 1.0;
            c.radius = left > 0.0 ? 0.0f : radiusAt(b, z);
            c.growth = left > 0.0 ? 0.0f : static_cast<float>(speed * static_cast<double>(radiusAt(b, z + 20.0) - radiusAt(b, z - 20.0)) / 40.0);
            // A plate's lip, or the blades behind it, going through.
            if (z > 0.0 && left < 0.0 && !b.lips.empty()) {
                auto it = std::lower_bound(b.lips.begin(), b.lips.end(), c.z);
                float near = 1e9f;
                if (it != b.lips.end()) near = std::min(near, *it - c.z);
                if (it != b.lips.begin()) near = std::min(near, c.z - *std::prev(it));
                c.lip = std::exp(-std::pow(near / (2.0f * kSpeed), 2.0f));
            }
            const double hit = std::exp(-age / 45.0);
            c.boil = static_cast<float>((up ? std::exp(-age / 14.0) : 0.8 * smooth(0.0, 8.0, age) * std::exp(-age / 130.0)) * fade);
            c.dome = up ? static_cast<float>(std::exp(-age / 7.0)) : 0.0f;
            c.patch = static_cast<float>(std::min(std::max(up ? R * 1.2 : 0.0, static_cast<double>(c.radius) * 1.15) + 7.0 * age, 2.6 * R));
            c.foam = static_cast<float>((0.62 + 0.38 * hit * smooth(0.0, 5.0, age) + (up ? 0.0 : -0.62 * (1.0 - smooth(0.0, 4.0, age)))) * fade);
            out.push_back(c);
        }
    }
}

// Shut while it comes up, open once the whole head is well clear, and shut again before the snout is back at the water.
float jawAt(const Build& b, Track& track, double u) {
    const Leap l = track.leap(u);
    const double top = 0.5 * (l.rise + l.fall), head = static_cast<double>(b.headLength), slow = 24.0 * static_cast<double>(kSpeed);
    if (u <= l.rise || u >= l.fall) return 0.0f;
    const float open = static_cast<float>(std::clamp((u - l.rise - 0.35 * head) / slow, 0.0, 1.0));
    double a = top, c = l.fall;
    for (int i = 0; i < 18; ++i) {
        const double m = 0.5 * (a + c);
        (track.at(m).y + track.way(m).y * b.headLength > 0.0f ? a : c) = m;
    }
    const float shut = static_cast<float>(std::clamp((a - 10.0 * static_cast<double>(kSpeed) - u) / slow, 0.0, 1.0));
    const float x = std::min(open, shut), ease = x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f);
    return ease * (0.80f + 0.16f * std::sin(static_cast<float>((u - l.rise) / static_cast<double>(kSpeed)) * 0.11f));
}

// ---- what is thrown up where it goes through the surface -----------------------------------------------------------------------------------------

void Spray::emit(const std::vector<Contact>& contacts, float radius, float time, float dt) {
    const float R = radius, big = std::sqrt(R / 1000.0f);
    for (const Contact& c : contacts) {
        if (c.radius <= 0.0f && c.boil < 0.05f) continue;
        const float g = std::clamp(std::abs(c.growth) / 22.0f, 0.0f, 1.0f);
        const float many = (c.age < 0.0f ? 0.0f : 26.0f + (c.up ? 220.0f : 420.0f) * g + 190.0f * c.lip) + 34.0f * c.boil;
        owed_ += many * dt;
        Vec3 h{c.way.x, 0.0f, c.way.z};
        h = length(h) > 1e-3f ? normalize(h) : Vec3{1.0f, 0.0f, 0.0f};
        const Vec3 side{h.z, 0.0f, -h.x};
        const float ratio = std::min(1.0f / std::max(std::abs(c.way.y), 0.01f), 3.0f);
        for (; owed_ >= 1.0f; owed_ -= 1.0f) {
            Drop d;
            const float a = kTau * rng_.unit(), q = rng_.unit(), w = rng_.unit(), e = rng_.unit();
            const bool bubble = rng_.unit() * many < 34.0f * c.boil, mist = rng_.unit() < 0.35f;
            const Vec3 out = side * std::cos(a) + h * std::sin(a);
            // A crown: it goes up in tongues, high here and low there, that come and go.
            const float tongue = 0.45f + 1.5f * std::pow(std::clamp(0.5f + fbm({std::cos(a) * 2.6f + c.at.x * 0.01f, std::sin(a) * 2.6f + time * 0.09f}, 3, 91u), 0.0f, 1.0f), 1.8f);
            Vec3 at, go;
            float up;
            if (bubble) {   // a bubble bursting, anywhere in the patch
                const float r = c.patch * std::sqrt(e);
                at = c.at + out * std::max(r, c.radius);
                up = (9.0f + 26.0f * q * q) * big;
                go = out * (4.0f + 10.0f * w) * big;
                d.size = R * (0.05f + 0.09f * w);
            } else {
                at = c.at + side * (std::cos(a) * c.radius) + h * (std::sin(a) * c.radius * ratio);
                if (c.up) {   // carried up with the body, and pushed off it where it widens
                    const Vec3 with = c.way * (kSpeed * (0.35f + 0.65f * w) * (0.35f + 0.65f * g));
                    go = Vec3{with.x, 0.0f, with.z} + out * ((7.0f + 45.0f * q * g) * big);
                    up = with.y + (6.0f + 60.0f * q * q * g + 22.0f * c.lip * e) * big * tongue;
                } else {      // what it goes into has to get out of its way: up and out
                    const float s = (14.0f + kSpeed * (0.45f + 2.1f * q * q) * std::sqrt(g) + 40.0f * c.lip * q) * big * tongue;
                    go = out * (s * (0.25f + 0.5f * w)) + h * (kSpeed * 0.25f * g);
                    up = s * (0.7f + 0.5f * e);
                }
                d.size = std::max(c.radius, 0.35f * R) * (0.06f + 0.13f * w);
            }
            d.at = {at.x, 4.0f, at.z};
            d.go = {go.x, up, go.z};
            d.fall = 42.0f + 26.0f * e;
            d.life = 2.0f * up / 9.81f + 5.0f;
            if (mist) {
                d.go = d.go * 0.75f;
                d.fall = 7.0f + 8.0f * e;
                d.size *= 2.2f;
                d.life = 16.0f + 22.0f * w;
            }
            d.born = time - dt * rng_.unit();
            d.own = rng_.unit();
            drops[next_] = d;
            next_ = (next_ + 1) % drops.size();
        }
    }
}

void joints(const Build& b, float jaw, float time, Mat4 out[kJoints]) {
    auto about = [](Vec3 pivot, float x, float y, float z) {   // turned about x, then y, then z, round a point
        const float cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y), cz = std::cos(z), sz = std::sin(z);
        const float r[3][3] = {{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx}, {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx}, {-sy, cy * sx, cy * cx}};
        Mat4 m{};
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 3; ++k) m.m[c * 4 + k] = r[k][c];
        m.m[12] = pivot.x - (r[0][0] * pivot.x + r[0][1] * pivot.y + r[0][2] * pivot.z);
        m.m[13] = pivot.y - (r[1][0] * pivot.x + r[1][1] * pivot.y + r[1][2] * pivot.z);
        m.m[14] = pivot.z - (r[2][0] * pivot.x + r[2][1] * pivot.y + r[2][2] * pivot.z);
        m.m[15] = 1.0f;
        return m;
    };
    const float R = b.radius, L = b.headLength;
    out[0] = about({0.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 0.0f);
    const float open = std::clamp(jaw, 0.0f, 1.0f);
    for (int half = 0; half < 2; ++half) {
        const float sgn = half ? 1.0f : -1.0f;
        out[1 + half] = about({sgn * R * 0.55f, -R * 0.35f, -L * 0.09f}, -0.62f * open, sgn * -0.30f * open, sgn * 0.20f * open);
    }
    out[7] = about({0.0f, -R * 0.35f, -L * 0.09f}, -0.62f * open, 0.0f, 0.0f);   // drops with them, and stays between them
    for (int k = 0; k < 4; ++k) {
        const float sgn = k % 2 ? 1.0f : -1.0f, p = time * 0.07f + 1.9f * static_cast<float>(k);
        out[3 + k] = about({sgn * R * 0.65f, -R * 0.75f, -L * 0.04f}, 0.14f * std::sin(p) - 0.35f * open, sgn * -0.18f * open + 0.08f * std::sin(p * 1.7f), sgn * (0.10f + 0.10f * std::sin(p * 0.8f)));
    }
}

}  // namespace mc::world::worm
