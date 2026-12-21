// The capital ship's geometry: armour, works, inner world, and collision with all of it.
#include "capital.hpp"
#include "core/log.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <cmath>

using namespace mc;

namespace capital {
namespace {

constexpr float kQuarter = kPi * 0.25f;
struct Face { Vec3 n, u, v; };
const Face kFaces[6] = {{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},  {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
                        {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},  {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};

Vec3 cubeDir(int f, float a, float b) { return normalize(kFaces[f].n + kFaces[f].u * std::tan(a * kQuarter) + kFaces[f].v * std::tan(b * kQuarter)); }

// A place on the sphere: which way is out, and two ways along it.
struct Spot {
    Vec3 n, t1, t2;
    float w1, w2;   // the angle it spans, each way
};
Spot spot(int f, int i, int j, int across) {
    const float step = 2.0f / static_cast<float>(across), a = -1.0f + step * (static_cast<float>(i) + 0.5f), b = -1.0f + step * (static_cast<float>(j) + 0.5f);
    Spot s;
    s.n = cubeDir(f, a, b);
    const Vec3 e = cubeDir(f, a + step * 0.5f, b) - cubeDir(f, a - step * 0.5f, b), g = cubeDir(f, a, b + step * 0.5f) - cubeDir(f, a, b - step * 0.5f);
    s.w1 = length(e);
    s.w2 = length(g);
    s.t1 = normalize(e - s.n * dot(e, s.n));
    s.t2 = normalize(cross(s.n, s.t1));
    return s;
}

std::uint32_t tone(Rng& rng, Vec3 c, float vary = 0.18f) {
    const float k = 1.0f + rng.range(-vary, vary);
    return packRGBA(c * k);
}
const Vec3 kArmourC{0.125f, 0.12f, 0.115f}, kRust{0.19f, 0.085f, 0.04f}, kSteel{0.095f, 0.105f, 0.115f}, kDark{0.045f, 0.045f, 0.052f}, kStone{0.24f, 0.245f, 0.24f},
    kOchre{0.55f, 0.36f, 0.05f}, kWhitish{0.42f, 0.42f, 0.40f};

// The box's half reach along a unit way.
float reach(const Box& b, Vec3 e) { return 0.5f * (std::abs(dot(b.ax, e)) + std::abs(dot(b.ay, e)) + std::abs(dot(b.az, e))); }

Box beam(Vec3 a, Vec3 b, float thick, std::uint32_t c, Mat m, float soft);
// Do two boxes touch (within `pad` metres)? Separating axes.
bool touch(const Box& a, const Box& b, float pad) {
    const Vec3 ea[3] = {a.ax, a.ay, a.az}, eb[3] = {b.ax, b.ay, b.az};
    Vec3 ua[3], ub[3];
    float ha[3], hb[3];
    for (int i = 0; i < 3; ++i) {
        ha[i] = 0.5f * length(ea[i]), hb[i] = 0.5f * length(eb[i]);
        ua[i] = ha[i] > 1e-5f ? ea[i] / (2.0f * ha[i]) : Vec3{1, 0, 0};
        ub[i] = hb[i] > 1e-5f ? eb[i] / (2.0f * hb[i]) : Vec3{1, 0, 0};
    }
    const Vec3 d = b.o - a.o;
    if (length(d) > ha[0] + ha[1] + ha[2] + hb[0] + hb[1] + hb[2] + pad) return false;
    auto apart = [&](Vec3 l) {
        const float len = length(l);
        if (len < 1e-4f) return false;
        l = l / len;
        float ra = 0.0f, rb = 0.0f;
        for (int i = 0; i < 3; ++i) ra += ha[i] * std::abs(dot(ua[i], l)), rb += hb[i] * std::abs(dot(ub[i], l));
        return std::abs(dot(d, l)) > ra + rb + pad;
    };
    for (int i = 0; i < 3; ++i)
        if (apart(ua[i]) || apart(ub[i])) return false;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (apart(cross(ua[i], ub[j]))) return false;
    return true;
}
// Nothing hangs in the air: what is not joined, through other boxes, to something that holds it is tied to what does, with rebar and wire;
// and out of the broken concrete the rebar stands in bunches.
template <class Held, class Ground>
void unhang(std::vector<Box>& v, Held held, Ground ground, Vec3 up, std::uint32_t rebar) {
    if (v.empty()) return;
    Rng rr(hashCombine(0x5245424Eu, static_cast<std::uint64_t>(std::abs(v.front().o.x * 37.0f + v.front().o.y * 11.0f + v.front().o.z * 5.0f) * 16.0f)));
    const std::size_t n = v.size();
    std::vector<int> root(n);
    for (std::size_t i = 0; i < n; ++i) root[i] = static_cast<int>(i);
    auto find = [&](int x) {
        while (root[static_cast<std::size_t>(x)] != x) x = root[static_cast<std::size_t>(x)] = root[static_cast<std::size_t>(root[static_cast<std::size_t>(x)])];
        return x;
    };
    std::vector<char> grounded(n, 0);
    for (std::size_t i = 0; i < n; ++i) grounded[i] = held(v[i]) ? 1 : 0;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j)
            if (touch(v[i], v[j], 0.5f)) {
                const int a = find(static_cast<int>(i)), b = find(static_cast<int>(j));
                if (a != b) root[static_cast<std::size_t>(a)] = b;
            }
    std::vector<char> good(n, 0);
    for (std::size_t i = 0; i < n; ++i)
        if (grounded[i]) good[static_cast<std::size_t>(find(static_cast<int>(i)))] = 1;
    // each loose piece, once: tied by its nearest box to the nearest thing that holds, or down to the ground itself
    std::vector<char> tied(n, 0);
    std::vector<Box> more;
    for (std::size_t i = 0; i < n; ++i) {
        const auto ri = static_cast<std::size_t>(find(static_cast<int>(i)));
        if (good[ri] || tied[ri]) continue;
        tied[ri] = 1;
        std::size_t bi = i, bj = n;
        float best = 1e30f;
        for (std::size_t a = 0; a < n; ++a) {
            if (static_cast<std::size_t>(find(static_cast<int>(a))) != ri) continue;
            for (std::size_t b = 0; b < n; ++b) {
                if (!good[static_cast<std::size_t>(find(static_cast<int>(b)))]) continue;
                const float d = length(v[a].o - v[b].o);
                if (d < best) best = d, bi = a, bj = b;
            }
        }
        // (the piece's own box that is lowest is the one that hangs from the wire)
        const Vec3 from = v[bi].o, down = ground(from);
        const bool toBox = bj < n && best < length(from - down) + 40.0f;
        const Vec3 to = toBox ? v[bj].o : down;
        // (thick enough to be drawn from far, and to look as if they hold: thicker the further they reach and the bigger what hangs from them)
        float biggest = 0.0f;
        for (std::size_t a = 0; a < n; ++a)
            if (static_cast<std::size_t>(find(static_cast<int>(a))) == ri) biggest = std::max(biggest, std::max({length(v[a].ax), length(v[a].ay), length(v[a].az)}));
        const float thick = std::clamp(0.7f + 0.035f * best + 0.08f * biggest, 1.0f, 3.5f);
        const int strands = best > 60.0f || biggest > 12.0f ? 3 : 2;
        for (int q = 0; q < strands; ++q) {
            const Vec3 side{rr.signedUnit() * reach(v[bi], {1, 0, 0}) * 0.5f, rr.signedUnit() * reach(v[bi], {0, 1, 0}) * 0.5f, rr.signedUnit() * reach(v[bi], {0, 0, 1}) * 0.5f};
            more.push_back(beam(from + side, to + side * 0.3f, thick * rr.range(0.8f, 1.2f), q == 0 ? rebar : tone(rr, kDark), kMetal, 1.0f));
        }
    }
    std::vector<Box> all;
    all.reserve(n + more.size() + 16);
    all = v;
    // rebar out of the concrete
    for (std::size_t i = 0; i < n; ++i) {
        const Box& b = v[i];
        if (b.mat != static_cast<float>(kConcrete) && b.mat != static_cast<float>(kFloor)) continue;
        if (std::min({length(b.ax), length(b.ay), length(b.az)}) < 2.0f || !rr.chance(0.35f)) continue;
        const int bunch = rr.range(2, 5);
        for (int q = 0; q < bunch; ++q) {
            // out of the top or an end, bending away as it goes
            const Vec3 e[3] = {b.ax, b.ay, b.az};
            const int axis = rr.range(0, 2);
            const float sgn = rr.chance(0.5f) ? 1.0f : -1.0f;
            Vec3 at = b.o + e[axis] * (0.5f * sgn);
            for (int k2 = 0; k2 < 3; ++k2)
                if (k2 != axis) at += e[k2] * rr.range(-0.4f, 0.4f);
            const Vec3 d = normalize(e[axis] * sgn + Vec3{rr.signedUnit(), rr.signedUnit(), rr.signedUnit()} * 0.35f);
            const float len = rr.range(2.0f, 9.0f);
            more.push_back(beam(at - d * 0.6f, at + d * len, rr.range(0.18f, 0.45f), rebar, kMetal, 1.0f));
            if (rr.chance(0.4f)) more.push_back(beam(at + d * len, at + d * (len + rr.range(1.5f, 4.0f)) + normalize(Vec3{rr.signedUnit(), rr.signedUnit(), rr.signedUnit()}) * 2.0f, 0.2f, rebar, kMetal, 1.0f));
        }
    }
    (void)up;
    v.insert(v.end(), more.begin(), more.end());
}
// The great ways in are kept clear: does the box stand in one of them, or in the ring passage round the waterline's inside?
bool inPassage(const Box& b) {
    const float r = length(b.o);
    if (r < 4300.0f) return false;
    for (int k = 0; k < kHalls; ++k) {
        const Vec3 d = hallDir(k);
        if (dot(b.o, d) < 3000.0f) continue;
        const Vec3 side = normalize(cross(d, {0, 1, 0})), up = cross(side, d), q = b.o - d * dot(b.o, d);
        if (std::abs(dot(q, side)) < kHallHalfW + reach(b, side) - 1.0f && std::abs(dot(q, up)) < kHallHalfH + reach(b, up) - 1.0f) return true;
    }
    const float flat = std::hypot(b.o.x, b.o.z);
    if (flat > 1.0f) {
        const Vec3 out{b.o.x / flat, 0.0f, b.o.z / flat};
        if (std::abs(b.o.y - 75.0f) < 32.0f + reach(b, {0, 1, 0}) - 1.0f && std::abs(flat - 4740.0f) < 40.0f + reach(b, out) - 1.0f) return true;
    }
    return false;
}

Box box(Vec3 o, Vec3 x, Vec3 y, Vec3 z, float sx, float sy, float sz, std::uint32_t c, Mat m, float soft = 0.0f) {
    return {o, x * sx, y * sy, z * sz, c, static_cast<float>(m), soft};
}
// A beam from a to b.
Box beam(Vec3 a, Vec3 b, float thick, std::uint32_t c, Mat m, float soft = 0.0f) {
    const Vec3 d = b - a;
    const float len = length(d);
    const Vec3 y = len > 1e-3f ? d / len : Vec3{0, 1, 0};
    const Vec3 x = normalize(cross(y, std::abs(y.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
    return box((a + b) * 0.5f, x, y, cross(x, y), thick, len, thick, c, m, soft);
}
std::uint64_t bucket(int x, int y, int z) {
    return (static_cast<std::uint64_t>(x + 512) << 40) | (static_cast<std::uint64_t>(y + 512) << 20) | static_cast<std::uint64_t>(z + 512);
}
constexpr float kBucket = 100.0f;

}  // namespace

Vec3 hallDir(int k) {
    const float a = kTau * (static_cast<float>(k) + 0.5f) / kHalls, lat = 3.3f * kDegree;
    return {std::sin(a) * std::cos(lat), std::sin(lat), std::cos(a) * std::cos(lat)};
}
Vec3 hallColour(int k) {
    static const Vec3 c[kHalls] = {{1.0f, 0.25f, 0.1f}, {1.0f, 0.65f, 0.1f}, {0.9f, 0.95f, 0.2f}, {0.2f, 1.0f, 0.3f},
                                   {0.1f, 0.95f, 0.9f}, {0.2f, 0.45f, 1.0f}, {0.65f, 0.3f, 1.0f}, {1.0f, 0.95f, 0.9f}};
    return c[k % kHalls];
}

bool Ship::breached(Vec3 d, float wider) const {
    for (const Breach& b : breaches) {
        if (!b.open) continue;
        const float c = dot(d, b.dir);
        if (c < std::cos(b.angle * 1.4f + wider)) continue;
        const float phi = std::atan2(dot(d, b.v), dot(d, b.u));
        if (std::acos(clampf(c, -1.0f, 1.0f)) < b.angle * b.rim(phi) + wider) return true;
    }
    return false;
}

bool Ship::lit(Vec3 p) const {
    const float R = 4992.0f, b = dot(p, kSun), c = dot(p, p) - R * R;
    if (c > 0.0f) return true;
    return breached(normalize(p + kSun * (-b + std::sqrt(b * b - c))));
}

void Ship::sample(int n, double& ms, double& boxesPerCell) const {
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t total = 0;
    Chunk c;
    for (int q = 0; q < n; ++q) {
        const std::uint32_t h = static_cast<std::uint32_t>(q) * 2654435761u;
        cell(static_cast<int>(h % 6), static_cast<int>((h >> 3) % kAcross), static_cast<int>((h >> 11) % kAcross), static_cast<int>((h >> 19) % kDecks), c);
        total += c.boxes.size();
    }
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    boxesPerCell = static_cast<double>(total) / n;
}

std::size_t Ship::boxes() const {
    std::size_t n = 0;
    for (const Chunk& c : fixed) n += c.boxes.size();
    return n;
}

void Ship::add(const Box& b) {
    const int f = [&] {
        const Vec3 p = b.o;
        const float x = std::abs(p.x), y = std::abs(p.y), z = std::abs(p.z);
        if (x >= y && x >= z) return p.x > 0 ? 0 : 1;
        if (z >= y) return p.z > 0 ? 2 : 3;
        return p.y > 0 ? 4 : 5;
    }();
    const float d = std::max(dot(b.o, kFaces[f].n), 1.0f);
    const int i = std::clamp(static_cast<int>((std::atan(dot(b.o, kFaces[f].u) / d) / kQuarter + 1.0f) * 2.5f), 0, 4);
    const int j = std::clamp(static_cast<int>((std::atan(dot(b.o, kFaces[f].v) / d) / kQuarter + 1.0f) * 2.5f), 0, 4);
    const int shell = length(b.o) > 4800.0f ? 0 : 1;   // the outside and the inside apart, so each can be passed over
    fixed[static_cast<std::size_t>((((shell * 6) + f) * 5 + i) * 5 + j)].boxes.push_back(b);
}

void Ship::build(bool damaged) {
    breaches.clear();
    auto breach = [&](Vec3 d, float degrees, float turn) {
        Breach b;
        b.dir = normalize(d);
        b.u = normalize(cross(b.dir, std::abs(b.dir.y) < 0.95f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
        b.v = cross(b.dir, b.u);
        b.angle = degrees * kDegree;
        b.turn = turn;
        {   // (its own form: every hole is torn differently, whatever its size; the same every time the ship is made)
            Rng r(hashCombine(0x42524348u, static_cast<std::uint64_t>(breaches.size())));
            b.elong = r.range(0.0f, 0.32f), b.a1 = r.range(0.08f, 0.26f), b.a2 = r.range(0.05f, 0.17f), b.f1 = static_cast<float>(static_cast<int>(r.range(3.0f, 8.0f)));
        }
        breaches.push_back(b);
    };
    breach(kSun + Vec3{0.02f, 0.0f, -0.03f}, 17.0f, 0.7f);    // the great one: its light is on the island
    breach({-0.55f, 0.75f, -0.20f}, 9.0f, 2.1f);
    breach({0.10f, 0.62f, -0.78f}, 7.5f, 4.0f);
    breach({0.72f, 0.66f, 0.05f}, 4.0f, 1.3f);
    breach({-0.20f, 0.93f, 0.55f}, 3.2f, 5.0f);
    breach({-0.70f, 0.52f, 0.48f}, 2.8f, 0.2f);
    breach({0.35f, 0.45f, 0.82f}, 3.5f, 3.3f);
    breach({-0.05f, 0.99f, -0.12f}, 5.0f, 2.8f);
    breach({-0.42f, 0.68f, -0.60f}, 7.0f, 1.9f);               // the worm's, shut until it strikes
    breaches.back().open = false;

    fixed.assign(2 * 6 * 25, {});
    cells.clear();
    streamedAt_ = {1e9f, 0.0f, 0.0f};
    armour();
    inner();
    for (std::size_t i = 0; i + 1 < breaches.size(); ++i) wreckage(breaches[i], static_cast<int>(i));
    if (damaged) damage();
    else index();
    works();
}

// The works are built whole, once, at the start, and stay: nothing is made, or dropped, while the camera goes through them. Nine million boxes: they go
// to the card packed, and the boxes themselves are not kept - what is to touch them makes the few cells near it again (they come out the same every time).
void Ship::rework(std::uint32_t key, Chunk& c) const {
    const int k = static_cast<int>(key % kDecks), J = static_cast<int>(key / kDecks % (kAcross / kBlock)), I = static_cast<int>(key / kDecks / (kAcross / kBlock) % (kAcross / kBlock)),
              f = static_cast<int>(key / kDecks / (kAcross / kBlock) / (kAcross / kBlock));
    c.boxes.clear();
    c.key = key;
    Chunk t;
    for (int i = I * kBlock; i < (I + 1) * kBlock; ++i)
        for (int j = J * kBlock; j < (J + 1) * kBlock; ++j) {
            cell(f, i, j, k, t);
            c.boxes.insert(c.boxes.end(), t.boxes.begin(), t.boxes.end());
        }
}

namespace {
std::uint16_t toHalf(float v) {
    std::uint32_t x;
    std::memcpy(&x, &v, 4);
    const std::uint32_t sign = (x >> 16) & 0x8000u;
    int e = static_cast<int>((x >> 23) & 0xFFu) - 127 + 15;
    std::uint32_t m = x & 0x7FFFFFu;
    if (e <= 0) return static_cast<std::uint16_t>(sign);   // (smaller than a half can say: nothing)
    if (e >= 31) return static_cast<std::uint16_t>(sign | 0x7BFFu);
    m += 0x1000u;   // (rounded)
    if (m & 0x800000u) m = 0, ++e;
    if (e >= 31) return static_cast<std::uint16_t>(sign | 0x7BFFu);
    return static_cast<std::uint16_t>(sign | (static_cast<std::uint32_t>(e) << 10) | (m >> 13));
}
// How big a box looks: its middle measure (a long thin beam is as thin as it is, not as long).
float seenSize(const Box& b) {
    float a = length(b.ax), c = length(b.ay), d = length(b.az);
    if (a > c) std::swap(a, c);
    if (c > d) std::swap(c, d);
    if (a > c) std::swap(a, c);
    return c;
}
}  // namespace

namespace {
// How far a set of boxes reaches.
void bounds(const std::vector<Box>& boxes, Vec3& centre, float& radius) {
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const Box& b : boxes) {
        const Vec3 h{reach(b, {1, 0, 0}), reach(b, {0, 1, 0}), reach(b, {0, 0, 1})};
        lo = minv(lo, b.o - h), hi = maxv(hi, b.o + h);
    }
    if (!boxes.empty()) centre = (lo + hi) * 0.5f, radius = length(hi - lo) * 0.5f;
}
}  // namespace

// A region's boxes, made again, largest first, into what the card keeps.
void Ship::packRegion(Region& r) const {
    std::vector<Box> all;
    Chunk t;
    for (const std::uint32_t key : r.keys) {
        rework(key, t);
        all.insert(all.end(), t.boxes.begin(), t.boxes.end());
    }
    std::vector<std::pair<float, std::uint32_t>> order;
    order.reserve(all.size());
    for (std::uint32_t k = 0; k < all.size(); ++k) order.push_back({seenSize(all[k]), k});
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    r.gpu.clear();
    r.gpu.reserve(order.size());
    for (int l = 0; l < kLods; ++l) r.lod[l] = 0;
    for (const auto& [size, k] : order) {
        const Box& b = all[k];
        Packed q{};
        q.o[0] = b.o.x, q.o[1] = b.o.y, q.o[2] = b.o.z;
        q.colour = b.colour;
        const Vec3* e[3] = {&b.ax, &b.ay, &b.az};
        std::uint16_t* to[3] = {q.ax, q.ay, q.az};
        for (int a = 0; a < 3; ++a) to[a][0] = toHalf(e[a]->x), to[a][1] = toHalf(e[a]->y), to[a][2] = toHalf(e[a]->z);
        q.mat = static_cast<std::uint8_t>(b.mat);
        r.gpu.push_back(q);
        for (int l = 0; l < kLods; ++l)
            if (size >= kLodSize[l]) ++r.lod[l];
    }
    r.count = static_cast<int>(r.gpu.size());
}

void Ship::works() {
    const auto t0 = std::chrono::steady_clock::now();
    cells.clear();
    where_.clear();
    regions.clear();
    touched_.clear();
    if (std::getenv("MC_NOWORKS")) {   // (development: the ship without its works, to measure)
        ++worksMade;
        return;
    }
    constexpr int blocks = kAcross / kBlock, per = 3, side = (blocks + per - 1) / per;
    regions.assign(static_cast<std::size_t>(6 * side * side * kDecks), {});   // (a region: six cells by six, one deck: small enough to be skipped whole)
    for (int f = 0; f < 6; ++f)
        for (int I = 0; I < blocks; ++I)
            for (int J = 0; J < blocks; ++J)
                for (int k = 0; k < kDecks; ++k)
                    regions[static_cast<std::size_t>(((f * side + I / per) * side + J / per) * kDecks + k)].keys.push_back(static_cast<std::uint32_t>(((f * blocks + I) * blocks + J) * kDecks + k));
    // every region on its own thread's turn: its cells made, measured, and its boxes packed
    std::vector<std::vector<std::pair<std::uint32_t, Chunk>>> found(regions.size());
    const int threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
    std::vector<std::thread> crew;
    for (int t = 0; t < threads; ++t)
        crew.emplace_back([&, t] {
            Chunk c;
            for (std::size_t ri = static_cast<std::size_t>(t); ri < regions.size(); ri += static_cast<std::size_t>(threads)) {
                Region& r = regions[ri];
                Vec3 blo{1e9f, 1e9f, 1e9f}, bhi{-1e9f, -1e9f, -1e9f};
                for (const std::uint32_t key : r.keys) {
                    rework(key, c);
                    if (c.boxes.empty()) continue;
                    for (const Box& b : c.boxes) {
                        const Vec3 h{reach(b, {1, 0, 0}), reach(b, {0, 1, 0}), reach(b, {0, 0, 1})};
                        blo = minv(blo, b.o - h), bhi = maxv(bhi, b.o + h);
                    }
                    Chunk m;
                    m.key = key;
                    bounds(c.boxes, m.centre, m.radius);
                    found[ri].push_back({key, std::move(m)});
                }
                packRegion(r);
                Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
                for (const auto& [key, m] : found[ri]) lo = minv(lo, m.centre - Vec3{m.radius, m.radius, m.radius}), hi = maxv(hi, m.centre + Vec3{m.radius, m.radius, m.radius});
                if (!found[ri].empty()) r.centre = (lo + hi) * 0.5f, r.radius = length(hi - lo) * 0.5f, r.lo = blo, r.hi = bhi;
            }
        });
    for (std::thread& t : crew) t.join();
    std::size_t boxesAll = 0;
    for (std::size_t ri = 0; ri < regions.size(); ++ri) {
        boxesAll += static_cast<std::size_t>(regions[ri].count);
        for (auto& [key, m] : found[ri]) cells.emplace(key, std::move(m));
    }
    std::erase_if(regions, [](const Region& r) { return r.count == 0; });
    for (const auto& [key, c] : cells) {
        const float rr = c.radius + 30.0f;
        for (int x = static_cast<int>(std::floor((c.centre.x - rr) / kBucket)); x <= static_cast<int>(std::floor((c.centre.x + rr) / kBucket)); ++x)
            for (int y = static_cast<int>(std::floor((c.centre.y - rr) / kBucket)); y <= static_cast<int>(std::floor((c.centre.y + rr) / kBucket)); ++y)
                for (int z = static_cast<int>(std::floor((c.centre.z - rr) / kBucket)); z <= static_cast<int>(std::floor((c.centre.z + rr) / kBucket)); ++z) where_[bucket(x, y, z)].push_back(&c);
    }
    ++worksMade;
    {
        std::size_t at[kLods] = {};
        for (const Region& r : regions)
            for (int l = 0; l < kLods; ++l) at[l] += static_cast<std::size_t>(r.lod[l]);
        logMessage("works: boxes at least 64/32/16/8/4/2/1/0 m: %zu %zu %zu %zu %zu %zu %zu %zu", at[0], at[1], at[2], at[3], at[4], at[5], at[6], at[7]);
    }
    logMessage("works: %zu cells, %zu boxes, %zu regions, made in %.0f ms on %d threads", cells.size(), boxesAll, regions.size(),
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), threads);
}

const std::vector<Box>& Ship::solidOf(const Chunk& c) const {
    if (!c.boxes.empty()) return c.boxes;
    auto found = touched_.find(c.key);
    if (found != touched_.end()) return found->second;
    if (touched_.size() > 3000) touched_.clear();
    Chunk t;
    rework(c.key, t);
    ++reworked_;
    return touched_.emplace(c.key, std::move(t.boxes)).first->second;
}

void Ship::damage() {
    Breach& b = breaches.back();
    if (b.open) return;
    b.open = true;
    for (Chunk& c : fixed) {
        const std::size_t before = c.boxes.size();
        std::erase_if(c.boxes, [&](const Box& x) { return length(x.o) > 4400.0f && breached(normalize(x.o), 0.004f) && x.o.y > 0.0f; });
        if (c.boxes.size() != before) c.uploaded = -1;
    }
    wreckage(b, 8);
    touched_.clear();
    for (Region& r : regions)   // (only the regions under the new hole are made again; they lose boxes, never gain them)
        if (breached(normalize(r.centre), 0.03f + r.radius / kDeep)) {
            packRegion(r);
            r.dirty = true;
        }
    index();
}

void Ship::armour() {
    Rng rng(hashCombine(0x43415053u, tag("ARMR")));
    constexpr int across = 36;
    // Stretches stripped to the frame: the plates off, the lattice that held them, and dark behind it.
    struct Open {
        Vec3 d;
        float cos;
    };
    std::vector<Open> open;
    while (open.size() < 34) {
        const float y = rng.range(0.03f, 0.9f), a = kTau * rng.unit(), r = std::sqrt(1.0f - y * y);
        const Vec3 d{r * std::sin(a), y, r * std::cos(a)};
        if (!breached(d, 0.09f)) open.push_back({d, std::cos(rng.range(0.03f, 0.075f))});
    }
    // what stands behind a plate that is gone: beams, and a dark floor forty metres down
    auto behind = [&](Vec3 d, Vec3 t1, Vec3 t2, float w1, float w2) {
        const Box back = box(d * 4952.0f, t1, d, t2, w1 * 1.02f, 4.0f, w2 * 1.02f, tone(rng, kDark * 0.55f), kMetal);
        if (inPassage(back)) return;
        add(back);
        for (const float k : {-0.34f, 0.0f, 0.34f}) {
            add(box(d * 4978.0f + t1 * (k * w1), t1, d, t2, 7.0f, 14.0f, w2, tone(rng, kRust * 1.5f), kScrap));
            if (rng.chance(0.7f)) add(box(d * 4968.0f + t2 * (k * w2), t1, d, t2, w1, 9.0f, 5.0f, tone(rng, kSteel * 2.0f), kMetal));
        }
        if (rng.chance(0.5f)) add(box(d * 4966.0f + t1 * rng.range(-0.25f, 0.25f) * w1 + t2 * rng.range(-0.25f, 0.25f) * w2, t1, d, t2, rng.range(20.0f, 60.0f), rng.range(12.0f, 30.0f), rng.range(20.0f, 50.0f), tone(rng, kRust), kScrap));
    };
    for (int f = 0; f < 6; ++f)
        for (int i = 0; i < across; ++i)
            for (int j = 0; j < across; ++j) {
                const Spot s = spot(f, i, j, across);
                if (s.n.y < -0.93f) continue;
                const bool rim = breached(s.n, 0.07f);   // (a plate on a hole's rim is cut small, so that the rim is not a staircase of plates two hundred metres wide)
                const int parts = rim ? 6 : rng.chance(0.22f) ? 2 : 1;
                for (int a = 0; a < parts; ++a)
                    for (int c = 0; c < parts; ++c) {
                        const float w1 = s.w1 * kOuter / static_cast<float>(parts), w2 = s.w2 * kOuter / static_cast<float>(parts);
                        const Vec3 d = normalize(s.n + s.t1 * (s.w1 * ((static_cast<float>(a) + 0.5f) / static_cast<float>(parts) - 0.5f))
                                                 + s.t2 * (s.w2 * ((static_cast<float>(c) + 0.5f) / static_cast<float>(parts) - 0.5f)));
                        if (breached(d)) continue;
                        const bool nearTear = breached(d, 0.035f);
                        if (nearTear && rng.chance(0.35f)) continue;
                        const Vec3 t1 = normalize(s.t1 - d * dot(s.t1, d)), t2 = cross(d, t1);
                        bool stripped = rng.chance(0.012f) && d.y > 0.02f;
                        for (const Open& o : open) stripped = stripped || dot(o.d, d) > o.cos;
                        if (stripped) {
                            behind(d, t1, t2, w1, w2);
                            continue;
                        }
                        const float lift = rng.range(-2.0f, 3.0f) + (rng.chance(0.08f) ? rng.range(4.0f, 14.0f) : 0.0f);
                        const Vec3 paint = rng.chance(0.16f) ? kRust : rng.chance(0.2f) ? kSteel : kArmourC;
                        const Box b = box(d * (kOuter - 5.0f + lift), t1, d, t2, w1 * 1.012f - 1.5f, kArmour, w2 * 1.012f - 1.5f, tone(rng, paint), kHull);
                        if (inPassage(b)) continue;
                        add(b);
                    }
            }
    // Reinforcement rings and the great ribs, proud of the plates.
    auto arc = [&](Vec3 d0, Vec3 d1, float wide, float proud, std::uint32_t c) {
        const Vec3 d = normalize(d0 + d1);
        if (breached(d, 0.01f) || rng.chance(0.05f)) return;
        Vec3 t = d1 - d0;
        const float len = length(t) * kOuter;
        t = normalize(t - d * dot(t, d));
        const Box b = box(d * (kOuter + proud * 0.5f - 2.0f), t, d, cross(t, d), len * 1.02f, proud + 4.0f, wide, c, kHull);
        if (!inPassage(b)) add(b);
    };
    auto at = [](float lat, float lon) { return Vec3{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)}; };
    for (const float latDeg : {-34.0f, -1.2f, 6.8f, 27.0f, 52.0f, 71.0f}) {
        const float lat = latDeg * kDegree;
        const int n = static_cast<int>(200.0f * std::cos(lat));
        for (int i = 0; i < n; ++i) arc(at(lat, kTau * static_cast<float>(i) / n), at(lat, kTau * static_cast<float>(i + 1) / n), std::abs(latDeg) < 10.0f ? 80.0f : 170.0f, std::abs(latDeg) < 10.0f ? 40.0f : 46.0f, tone(rng, kSteel));
    }
    for (int m = 0; m < 14; ++m) {
        const float lon = kTau * static_cast<float>(m) / 14.0f + 0.11f;
        for (int i = 0; i < 90; ++i) {
            const float a = (-40.0f + 116.0f * static_cast<float>(i) / 90.0f) * kDegree, b = (-40.0f + 116.0f * static_cast<float>(i + 1) / 90.0f) * kDegree;
            arc(at(a, lon), at(b, lon), 110.0f, 40.0f, tone(rng, kArmourC * 0.85f));
        }
    }
    // What stands on it: machinery, doors, docking rings, mounts of weapons and eyes, old marks.
    auto somewhere = [&](float low, float high, Vec3& d, Vec3& t1, Vec3& t2) {
        for (;;) {
            const float y = rng.range(low, high), a = kTau * rng.unit(), r = std::sqrt(1.0f - y * y);
            d = {r * std::sin(a), y, r * std::cos(a)};
            if (!breached(d, 0.04f)) break;
        }
        t1 = normalize(cross({0, 1, 0}, d));
        t2 = cross(d, t1);
    };
    Vec3 d, t1, t2;
    for (int k = 0; k < 420; ++k) {   // machinery housings
        somewhere(-0.5f, 0.96f, d, t1, t2);
        const float w = rng.range(40.0f, 200.0f), l = rng.range(30.0f, 140.0f), h = rng.range(14.0f, 60.0f);
        const Vec3 foot = d * kOuter;
        const Box main = box(foot + d * (h * 0.5f), t1, d, t2, w, h, l, tone(rng, kSteel), kMetal);
        if (inPassage(main)) continue;
        add(main);
        for (int e = 0; e < 3; ++e)
            add(box(foot + d * (h + 4.0f) + t1 * rng.range(-w, w) * 0.35f + t2 * rng.range(-l, l) * 0.35f, t1, d, t2, rng.range(8.0f, 26.0f), rng.range(6.0f, 16.0f), rng.range(8.0f, 26.0f), tone(rng, kRust), kScrap));
        add(beam(foot + t1 * (w * 0.55f) + d * 3.0f, foot + t1 * (w * 0.55f + rng.range(40.0f, 160.0f)) + d * 3.0f, 7.0f, tone(rng, kRust), kScrap));
    }
    for (int k = 0; k < 90; ++k) {   // access doors: a frame and, mostly, the leaf still in it
        somewhere(0.01f, 0.9f, d, t1, t2);
        const float w = rng.range(50.0f, 90.0f), h = rng.range(70.0f, 120.0f);
        const Vec3 c = d * (kOuter + 4.0f);
        const std::uint32_t f = tone(rng, kSteel);
        for (const float side : {-1.0f, 1.0f}) {
            add(box(c + t1 * (side * w * 0.56f), t1, d, t2, w * 0.14f, 10.0f, h * 1.2f, f, kMetal));
            add(box(c + t2 * (side * h * 0.56f), t1, d, t2, w * 1.26f, 10.0f, h * 0.14f, f, kMetal));
        }
        if (rng.chance(0.7f)) add(box(d * (kOuter + 1.0f), t1, d, t2, w * 0.96f, 6.0f, h * 0.96f, tone(rng, kDark), kHull));
        for (int e = -2; e <= 2; ++e) add(box(c + d * 6.0f + t1 * (static_cast<float>(e) * w * 0.2f) - t2 * (h * 0.56f), t1, d, t2, w * 0.09f, 3.0f, h * 0.12f, tone(rng, kOchre), kPaint));
    }
    for (int k = 0; k < 14; ++k) {   // docking rings
        somewhere(-0.15f, 0.85f, d, t1, t2);
        const float R = rng.range(70.0f, 170.0f);
        for (int e = 0; e < 16; ++e) {
            if (rng.chance(0.12f)) continue;
            const float a = kTau * static_cast<float>(e) / 16.0f;
            const Vec3 out = t1 * std::cos(a) + t2 * std::sin(a), tang = t1 * -std::sin(a) + t2 * std::cos(a);
            add(box(d * (kOuter + 16.0f) + out * R, tang, d, cross(tang, d), R * 0.40f, 36.0f, R * 0.16f, tone(rng, kSteel), kMetal));
        }
    }
    for (int k = 0; k < 60; ++k) {   // weapon and sensor mounts, most of them broken
        somewhere(-0.1f, 0.93f, d, t1, t2);
        const Vec3 foot = d * kOuter;
        add(box(foot + d * 14.0f, t1, d, t2, 60.0f, 28.0f, 60.0f, tone(rng, kSteel), kMetal));
        add(box(foot + d * 38.0f, t1, d, t2, 38.0f, 22.0f, 46.0f, tone(rng, kArmourC), kHull));
        const Vec3 aim = normalize(d * rng.range(0.3f, 1.0f) + t1 * rng.range(-1.0f, 1.0f) + t2 * rng.range(-1.0f, 1.0f));
        const float len = rng.range(70.0f, 240.0f) * (rng.chance(0.6f) ? 0.45f : 1.0f);
        for (const float side : {-9.0f, 9.0f}) add(beam(foot + d * 40.0f + t1 * side, foot + d * 40.0f + t1 * side + aim * len, 6.0f, tone(rng, kRust * 0.7f), kScrap));
    }
    for (int k = 0; k < 26; ++k) {   // the remnants of marks: bars of faded paint across a plate
        somewhere(0.12f, 0.75f, d, t1, t2);
        const int bars = rng.range(3, 6);
        for (int e = 0; e < bars; ++e)
            add(box(d * (kOuter + 3.6f) + t1 * (static_cast<float>(e) * 24.0f), t1, d, t2, rng.range(8.0f, 17.0f), 2.0f, rng.range(40.0f, 95.0f), tone(rng, rng.chance(0.5f) ? kOchre * 0.7f : kWhitish * 0.6f), kPaint));
    }
    // The ways in: a great frame at the armour, ribs all along, lamps of its own colour, the landmark of that way.
    for (int k = 0; k < kHalls; ++k) {
        const Vec3 dir = hallDir(k), side = normalize(cross(dir, {0, 1, 0})), up = cross(side, dir);
        const Vec3 lamp = hallColour(k);
        for (float r = 4500.0f; r <= 5030.0f; r += 66.25f) {
            const bool mouth = r > 4990.0f;
            const float W = kHallHalfW + (mouth ? 14.0f : 5.0f), H = kHallHalfH + (mouth ? 14.0f : 5.0f), t = mouth ? 26.0f : 8.0f, deep = mouth ? 30.0f : 9.0f;
            const Vec3 c = dir * r;
            const std::uint32_t col = tone(rng, mouth ? kSteel : kRust * 0.8f);
            for (const float s : {-1.0f, 1.0f}) {
                add(box(c + side * (s * (W + t * 0.5f)), side, up, dir, t, 2.0f * H + t, deep, col, kMetal));
                add(box(c + up * (s * (H + t * 0.5f)), side, up, dir, 2.0f * W + 2.0f * t, t, deep, col, kMetal));
                for (const float v : {-0.6f, 0.6f})
                    if (mouth || rng.chance(0.75f))
                        add(box(c + side * (s * (W - 1.0f)) + up * (v * H), side, up, dir, 1.6f, 3.0f, mouth ? 14.0f : 7.0f, packRGBA(lamp), kLamp, 1.0f));
            }
        }
        for (const float s : {-1.0f, 1.0f})   // two runs of rail along the floor
            add(beam(dir * 4495.0f + up * -(kHallHalfH + 2.0f) + side * (s * 22.0f), dir * 4985.0f + up * -(kHallHalfH + 2.0f) + side * (s * 22.0f), 4.0f, tone(rng, kRust), kScrap));
    }
}

void Ship::inner() {
    Rng rng(hashCombine(0x43415053u, tag("INNR")));
    auto put = [&](const Box& b) {
        if (!inPassage(b)) add(b);
    };
    // The inner wall: great panels, a third of them taken.
    constexpr int across = 34;
    for (int f = 0; f < 6; ++f)
        for (int i = 0; i < across; ++i)
            for (int j = 0; j < across; ++j) {
                const Spot s = spot(f, i, j, across);
                const int parts = breached(s.n, 0.06f) ? 6 : 1;   // (a panel on a hole's rim is cut small: the rim is not a staircase of panels two hundred metres wide)
                for (int a = 0; a < parts; ++a)
                    for (int c = 0; c < parts; ++c) {
                        const Vec3 d = normalize(s.n + s.t1 * (s.w1 * ((static_cast<float>(a) + 0.5f) / static_cast<float>(parts) - 0.5f)) + s.t2 * (s.w2 * ((static_cast<float>(c) + 0.5f) / static_cast<float>(parts) - 0.5f)));
                        if (breached(d, 0.01f)) continue;
                        if (s.n.y > -0.45f && rng.chance(s.n.y > 0.05f ? 0.14f : 0.42f)) continue;   // (the bottom, under the lake, is whole: no hole in it)
                        const Vec3 t1 = normalize(s.t1 - d * dot(s.t1, d)), t2 = cross(d, t1);
                        put(box(d * (kWall + 3.0f), t1, d, t2, s.w1 * kWall * 0.985f / static_cast<float>(parts), 6.0f, s.w2 * kWall * 0.985f / static_cast<float>(parts),
                                tone(rng, rng.chance(0.15f) ? kRust * 0.35f : kStone * 0.27f, 0.08f), rng.chance(0.5f) ? kConcrete : kFloor));
                    }
            }
    auto at = [](float lat, float lon) { return Vec3{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)}; };
    // The great ribs from pole to pole, and the decks round, that the world inside was hung on.
    for (int m = 0; m < 20; ++m) {
        const float lon = kTau * static_cast<float>(m) / 20.0f;
        for (int i = 0; i < 96; ++i) {
            const float a = (-30.0f + 116.0f * static_cast<float>(i) / 96.0f) * kDegree, b = (-30.0f + 116.0f * static_cast<float>(i + 1) / 96.0f) * kDegree;
            const Vec3 p = at(a, lon), q = at(b, lon), d = normalize(p + q), t = normalize(q - p);
            if (breached(d)) continue;
            put(box(d * (kWall - 75.0f), t, d, cross(t, d), length(q - p) * kWall * 1.02f, 150.0f, 70.0f, tone(rng, kStone * 1.55f, 0.08f), kConcrete));
            put(box(d * (kWall - 156.0f), t, d, cross(t, d), length(q - p) * kWall * 1.02f, 14.0f, 118.0f, tone(rng, kStone * 0.6f, 0.08f), kMetal));
        }
    }
    for (const float latDeg : {-7.0f, -0.45f, 0.75f, 9.0f, 21.0f, 34.0f, 48.0f, 63.0f, 77.0f}) {
        const float lat = latDeg * kDegree;
        const int n = static_cast<int>(300.0f * std::cos(lat)) + 12;
        for (int i = 0; i < n; ++i) {
            const Vec3 p = at(lat, kTau * static_cast<float>(i) / n), q = at(lat, kTau * static_cast<float>(i + 1) / n), d = normalize(p + q), t = normalize(q - p);
            if (breached(d) || rng.chance(0.07f)) continue;
            const Vec3 up = normalize(cross(t, d));
            const Vec3 north = up.y < 0.0f ? up * -1.0f : up;
            const float wide = latDeg < 1.0f ? 70.0f : rng.range(100.0f, 170.0f), len = length(q - p) * kWall * 1.04f;
            put(box(d * (kWall - wide * 0.5f), t, d, north, len, wide, 16.0f, tone(rng, kStone * 1.25f, 0.1f), kFloor));
            if (rng.chance(0.7f)) put(box(d * (kWall - wide) + north * 9.0f, t, d, north, len, 2.5f, 9.0f, tone(rng, kRust), kScrap));
            if (i % 3 == 0) put(beam(d * (kWall - wide * 0.85f) - north * 4.0f, d * kWall - north * 60.0f, 7.0f, tone(rng, kSteel), kMetal));
            if (rng.chance(0.10f)) put(box(d * (kWall - wide - 0.8f) + north * 2.0f, t, d, north, 9.0f, 1.0f, 2.0f, packRGBA(Vec3{1.0f, 0.55f, 0.2f}), kLamp, 1.0f));
        }
    }
    // The ruined city on the wall: up is toward the middle.
    constexpr int plots = 31;
    for (int f = 0; f < 6; ++f)
        for (int i = 0; i < plots; ++i)
            for (int j = 0; j < plots; ++j) {
                Spot s = spot(f, i, j, plots);
                Rng r(hashCoord(0x4349u, f, i, j));
                if (s.n.y < -0.20f || r.chance(0.34f)) continue;
                const Vec3 n = normalize(s.n + s.t1 * r.range(-0.006f, 0.006f) + s.t2 * r.range(-0.006f, 0.006f));
                if (breached(n, 0.015f)) continue;
                // (its own north, so that its floors run level round the ship)
                Vec3 e = cross({0, 1, 0}, n);
                e = length(e) > 0.05f ? normalize(e) : s.t1;
                const Vec3 up = n * -1.0f, north = cross(e, up);
                const Vec3 foot = n * kWall;
                const auto placed = put;
                std::vector<Box> mine;
                auto put = [&](const Box& b) { mine.push_back(b); };   // (kept apart until it is known what holds what)
                auto part = [&](float x, float y, float z, float sx, float sy, float sz, std::uint32_t c, Mat m) {   // y: from the wall inward, its base
                    put(box(foot + e * x + up * (y + sy * 0.5f) + north * z, e, up, north, sx, sy, sz, c, m));
                };
                const float kind = r.unit();
                const std::uint32_t c = tone(r, r.chance(0.25f) ? kRust * 1.3f : kStone * 1.45f, 0.22f);
                if (kind < 0.36f) {   // blocks with their windows
                    const int n2 = r.range(1, 3);
                    for (int k = 0; k < n2; ++k) {
                        const float w = r.range(24.0f, 60.0f), h = r.range(30.0f, 100.0f), d = r.range(18.0f, 44.0f), x = static_cast<float>(k) * 56.0f - 50.0f, z = r.range(-25.0f, 25.0f);
                        part(x, 0.0f, z, w, h * 0.8f, d, c, kConcrete);
                        part(x + r.range(-0.2f, 0.2f) * w, h * 0.8f, z, w * r.range(0.3f, 0.7f), h * 0.2f, d * 0.8f, c, kConcrete);
                        for (int q = 0; q < 3; ++q) part(x + r.range(-0.4f, 0.4f) * w, h * 0.8f, z + r.range(-0.4f, 0.4f) * d, 1.6f, r.range(6.0f, 22.0f), 1.6f, tone(r, kRust), kScrap);
                    }
                } else if (kind < 0.62f) {   // the bare frame of one: floors and posts
                    const float w = r.range(36.0f, 90.0f), d = r.range(28.0f, 60.0f), h = r.range(36.0f, 130.0f);
                    const int floors = static_cast<int>(h / 9.0f);
                    for (int k = 1; k <= floors; ++k) {
                        const float torn = static_cast<float>(k) / static_cast<float>(floors);
                        if (r.chance(torn * 0.3f)) continue;
                        const float cut = r.chance(torn * 0.6f) ? r.range(0.35f, 0.8f) : 1.0f;
                        part(-w * (1.0f - cut) * 0.5f, static_cast<float>(k) * 9.0f, 0.0f, w * cut, 1.2f, d, c, kFloor);
                    }
                    for (int a = 0; a <= 3; ++a)
                        for (const float z : {-0.48f, 0.0f, 0.48f}) part((static_cast<float>(a) / 3.0f - 0.5f) * w * 0.96f, 0.0f, z * d, 2.4f, h * r.range(0.55f, 1.05f), 2.4f, c, kConcrete);
                } else if (kind < 0.74f) {   // works: tanks, pipes, a stack
                    for (int k = 0; k < 4; ++k) {
                        const float x = r.range(-60.0f, 60.0f), z = r.range(-45.0f, 45.0f), w = r.range(16.0f, 34.0f), h = r.range(18.0f, 50.0f);
                        const std::uint32_t tc = tone(r, kRust);
                        part(x, 0.0f, z, w, h, w * 0.42f, tc, kScrap);
                        part(x, 0.0f, z, w * 0.42f, h, w, tc, kScrap);
                        part(x, 0.0f, z, w * 0.72f, h * 1.02f, w * 0.72f, tc, kScrap);
                        put(beam(foot + e * x + north * z + up * (h * 0.7f), foot + e * r.range(-60.0f, 60.0f) + north * r.range(-45.0f, 45.0f) + up * (h * 0.7f), 4.0f, tone(r, kSteel), kMetal));
                    }
                    part(0.0f, 0.0f, 0.0f, 9.0f, r.range(70.0f, 130.0f), 9.0f, tone(r, kDark), kMetal);
                } else if (kind < 0.84f) {   // a skeletal tower, braced
                    const float w = r.range(14.0f, 30.0f), h = r.range(90.0f, 240.0f);
                    const std::uint32_t tc = tone(r, kSteel);
                    for (const float x : {-0.5f, 0.5f})
                        for (const float z : {-0.5f, 0.5f}) part(x * w, 0.0f, z * w, 2.2f, h, 2.2f, tc, kMetal);
                    for (float y = 0.0f; y < h - w; y += w)
                        for (const float z : {-0.5f, 0.5f}) {
                            put(beam(foot + e * (-0.5f * w) + north * (z * w) + up * y, foot + e * (0.5f * w) + north * (z * w) + up * (y + w), 1.2f, tc, kMetal));
                            put(beam(foot + e * (-0.5f * w) + north * (z * w) + up * (y + w), foot + e * (0.5f * w) + north * (z * w) + up * (y + w), 1.4f, tc, kMetal));
                        }
                    part(0.0f, h, 0.0f, w * 1.7f, 4.0f, w * 1.7f, tc, kFloor);
                } else if (kind < 0.91f) {   // shelves held out on struts, with huts on them
                    const float w = r.range(60.0f, 140.0f), h = r.range(30.0f, 90.0f);
                    part(0.0f, h, 0.0f, w, 4.0f, r.range(40.0f, 80.0f), c, kFloor);
                    for (const float x : {-0.4f, 0.4f}) put(beam(foot + e * (x * w), foot + e * (x * w * 0.6f) + up * h, 5.0f, tone(r, kSteel), kMetal));
                    for (int k = 0; k < 5; ++k) part(r.range(-0.4f, 0.4f) * w, h + 4.0f, r.range(-18.0f, 18.0f), r.range(7.0f, 18.0f), r.range(4.0f, 14.0f), r.range(7.0f, 16.0f), tone(r, r.chance(0.5f) ? kRust : kWhitish * 0.6f), kScrap);
                } else {   // one of the great ones
                    const float w = r.range(70.0f, 150.0f), h = r.range(260.0f, 640.0f);
                    part(0.0f, 0.0f, 0.0f, w, h * 0.5f, w * 0.6f, c, kConcrete);
                    part(0.0f, h * 0.5f, 0.0f, w * 0.7f, h * 0.3f, w * 0.45f, c, kConcrete);
                    part(w * 0.12f, h * 0.8f, 0.0f, w * 0.28f, h * 0.2f, w * 0.3f, c, kConcrete);
                    for (int k = 1; k < 9; ++k) part(0.0f, h * 0.055f * static_cast<float>(k), 0.0f, w * 1.12f, 2.0f, w * 0.7f, tone(r, kStone * 0.5f), kFloor);
                }
                if (r.chance(0.07f)) part(0.0f, r.range(8.0f, 40.0f), r.range(-30.0f, 30.0f), 3.0f, 1.2f, 3.0f, packRGBA(Vec3{0.25f, 0.8f, 1.0f}), kLamp);
                unhang(mine, [&](const Box& b) { return dot(b.o - foot, up) - reach(b, up) < 0.7f; },   // standing on the wall
                       [&](Vec3 p) { return p - up * dot(p - foot, up); }, up, tone(r, kRust * 1.2f));
                for (const Box& b : mine) placed(b);
            }
    // What stands in the lake is broken and leaning: the great supports' stumps, snapped at different heights and tipped by what fell on them.
    // The lake is far deeper than anything is seen to go: the worm lives in it.
    constexpr float kBottom = -120.0f;
    for (int k = 0; k < 13; ++k) {
        const float a = kTau * rng.unit(), rr = rng.range(1100.0f, 3600.0f), w = rng.range(40.0f, 110.0f), top = rng.range(-6.0f, 150.0f);
        const Vec3 base{std::sin(a) * rr, kBottom, std::cos(a) * rr};
        const float lean = rng.range(0.10f, 0.42f), toward = kTau * rng.unit();
        const Vec3 y = normalize(Vec3{std::cos(toward) * lean, 1.0f, std::sin(toward) * lean});
        const Vec3 x = normalize(cross(y, {std::sin(a), 0.0f, std::cos(a)})), z = cross(x, y);
        const float len = (top - kBottom) / y.y;
        auto along = [&](float height) { return base + y * ((height - kBottom) / y.y); };
        const std::uint32_t c = tone(rng, kStone * 0.7f);
        add(box(base + y * (len * 0.5f), x, y, z, w, len, w * 0.75f, c, kConcrete));
        for (int q = 0; q < 6; ++q) {   // the broken top: jagged lumps, and one side sheared away
            const Vec3 o = along(top) + x * (rng.range(-0.4f, 0.4f) * w) + z * (rng.range(-0.3f, 0.3f) * w);
            const Vec3 tx = normalize(x + y * rng.range(-0.5f, 0.5f) + z * rng.range(-0.4f, 0.4f)), ty = normalize(y + x * rng.range(-0.6f, 0.6f)), tz = cross(tx, ty);
            add(box(o + y * 6.0f, tx, normalize(ty - tx * dot(ty, tx)), tz, rng.range(6.0f, 30.0f), rng.range(8.0f, 46.0f), rng.range(6.0f, 24.0f), c, kConcrete));
        }
        for (float h = top - 24.0f; h > -40.0f; h -= 26.0f) add(box(along(h), x, y, z, w * 1.22f, 3.0f, w * 0.95f, tone(rng, kRust * 0.8f), kFloor));
        for (int q = 0; q < 8; ++q) {   // rebar, bent over
            const Vec3 r0 = along(top) + x * (rng.range(-0.4f, 0.4f) * w) + z * (rng.range(-0.3f, 0.3f) * w);
            add(beam(r0, r0 + Vec3{rng.range(-14.0f, 14.0f), rng.range(10.0f, 34.0f), rng.range(-14.0f, 14.0f)}, 1.2f, tone(rng, kRust), kScrap, 1.0f));
        }
        for (int q = 0; q < 5; ++q) {   // what lies round its foot: it was knocked over
            const float s = kTau * rng.unit(), d = rng.range(0.7f, 2.2f) * w;
            const Vec3 o = base + Vec3{std::cos(s) * d, rng.range(110.0f, 124.0f), std::sin(s) * d};   // (at the waterline: the lake is deep, and what lies on its bottom is not to be seen)
            const Vec3 ty = normalize(Vec3{rng.range(-0.8f, 0.8f), 1.0f, rng.range(-0.8f, 0.8f)}), tx = normalize(cross(ty, {0.3f, 0.0f, 1.0f}));
            add(box(o, tx, ty, cross(tx, ty), rng.range(20.0f, 70.0f), rng.range(6.0f, 22.0f), rng.range(20.0f, 60.0f), tone(rng, kStone * 0.6f), kConcrete));
        }
    }
}

// Round a hole: ribs sticking into the air, plates hanging from them, cables; and below, what came down, caught on the wall by the water.
void Ship::wreckage(const Breach& b, int seed) {
    Rng rng(hashCombine(static_cast<std::uint64_t>(seed) + 91u, tag("TEAR")));
    const float round_ = kTau * b.angle;
    const int teeth = std::max(8, static_cast<int>(round_ * 4900.0f / 130.0f));
    auto edge = [&](float phi, float in) {
        const float a = b.angle * b.rim(phi) * in;
        return normalize(b.dir * std::cos(a) + (b.u * std::cos(phi) + b.v * std::sin(phi)) * std::sin(a));
    };
    for (int k = 0; k < teeth; ++k) {
        const float phi = kTau * (static_cast<float>(k) + rng.range(-0.3f, 0.3f)) / static_cast<float>(teeth);
        for (const float r : {4988.0f, 4740.0f, 4500.0f}) {
            if (rng.chance(0.25f)) continue;
            const Vec3 from = edge(phi, 1.04f) * r, toward = edge(phi, rng.range(0.62f, 0.93f)) * (r - rng.range(0.0f, 90.0f));
            const std::uint32_t c = tone(rng, rng.chance(0.5f) ? kRust : kSteel);
            add(beam(from, toward, rng.range(9.0f, 24.0f), c, kMetal));
            const Vec3 d = normalize(toward);
            if (rng.chance(0.4f)) {   // a plate still holding by one edge
                const Vec3 t1 = normalize(cross(d, b.u)), sag = normalize(d * 0.6f - Vec3{0.0f, 1.0f, 0.0f} + t1 * rng.range(-0.3f, 0.3f));
                const Vec3 across = normalize(cross(sag, t1)), side = cross(across, sag);
                const float h = rng.range(50.0f, 150.0f);
                add(box(toward + sag * (h * 0.5f), side, sag, across, rng.range(30.0f, 100.0f), h, 7.0f, tone(rng, kArmourC), kHull));
            }
            if (rng.chance(0.6f)) {
                const float len = rng.range(40.0f, 260.0f);
                add(beam(toward, toward + Vec3{rng.range(-25.0f, 25.0f), -len, rng.range(-25.0f, 25.0f)}, 1.6f, tone(rng, kDark), kMetal, 1.0f));
            }
        }
    }
    // What fell: under the hole, it lies against the wall where the water begins.
    const float lon = std::atan2(b.dir.x, b.dir.z);
    const int n = static_cast<int>(b.angle * 110.0f) + 3;
    for (int k = 0; k < n; ++k) {
        const float a = lon + rng.range(-1.0f, 1.0f) * b.angle * 1.6f, out = kWall - rng.range(30.0f, 420.0f);
        const Vec3 p{std::sin(a) * out, rng.range(-3.0f, 1.0f), std::cos(a) * out};
        const Vec3 up = normalize(Vec3{rng.range(-0.12f, 0.12f), 1.0f, rng.range(-0.12f, 0.12f)});
        const Vec3 x = normalize(cross(up, {std::sin(a * 3.7f), 0.0f, std::cos(a * 3.7f)})), z = cross(x, up);
        add(box(p, x, up, z, rng.range(60.0f, 190.0f), rng.range(7.0f, 14.0f), rng.range(50.0f, 160.0f), tone(rng, rng.chance(0.3f) ? kRust : kArmourC), kHull));
        for (int q = 0; q < 3; ++q)
            add(beam(p + x * rng.range(-60.0f, 60.0f), p + x * rng.range(-90.0f, 90.0f) + up * rng.range(10.0f, 70.0f) + z * rng.range(-70.0f, 70.0f), rng.range(3.0f, 9.0f), tone(rng, kRust), kScrap));
    }
}

// ---- the works, cell by cell ---------------------------------------------------------------------------------------------------------------------

void Ship::cell(int f, int i, int j, int k, Chunk& out) const {
    out.boxes.clear();
    const Spot s = spot(f, i, j, kAcross);
    const float r0 = kDeep + kDeck * static_cast<float>(k), rc = r0 + kDeck * 0.5f;
    out.centre = s.n * rc;
    out.radius = 90.0f;
    if (breached(s.n, 0.006f)) return;
    Rng rng(hashCoord(hashCombine(0x574Bu, static_cast<std::uint64_t>(k)), f, i, j));
    const float w1 = s.w1 * rc, w2 = s.w2 * rc, h = kDeck;
    auto put = [&](const Box& b) {
        if (!inPassage(b)) out.boxes.push_back(b);
    };
    // (local: x along t1, y from the deck outward, z along t2)
    auto at = [&](float x, float y, float z) { return s.n * (r0 + y) + s.t1 * (x * (r0 + y) / rc) + s.t2 * (z * (r0 + y) / rc); };
    auto slab = [&](float x, float y, float z, float sx, float sy, float sz, std::uint32_t c, Mat m, float soft = 0.0f) {
        put(box(at(x, y, z), s.t1, s.n, s.t2, sx, sy, sz, c, m, soft));
    };
    // Hangars: two cells by two, one great room of them.
    const bool hangar = hashUnit(hashCoord(hashCombine(0x48414Eu, static_cast<std::uint64_t>(k)), f, i / 2, j / 2)) < 0.07f;
    const float stripped = hashUnit(hashCoord(0x535452u, f * 31 + i / 7, j / 7, k / 3));   // whole quarters picked clean, others left nearly whole
    const std::uint32_t conc = tone(rng, rng.chance(0.3f) ? kRust * 0.9f : kStone * 0.66f, 0.2f), steel = tone(rng, kSteel), rust = tone(rng, kRust);

    // The deck under it.
    if (k > 0) {
        const float u = rng.unit();
        if (u < 0.58f - stripped * 0.1f) slab(0, 0, 0, w1 * 1.01f, 3.0f, w2 * 1.01f, conc, kFloor);
        else if (u < 0.80f) {   // a shaft through it
            const float hw = rng.range(14.0f, 22.0f);
            for (const float side : {-1.0f, 1.0f}) {
                slab(side * (hw + (w1 * 0.5f - hw) * 0.5f), 0, 0, w1 * 0.5f - hw, 3.0f, w2 * 1.01f, conc, kFloor);
                slab(0, 0, side * (hw + (w2 * 0.5f - hw) * 0.5f), 2.0f * hw, 3.0f, w2 * 0.5f - hw, conc, kFloor);
            }
        } else {   // gone: the beams only, over the void
            for (const float z : {-0.30f, 0.30f}) slab(0, -1.0f, z * w2, w1 * 1.01f, 3.0f, 2.5f, steel, kMetal);
            for (const float x : {-0.30f, 0.30f}) slab(x * w1, -1.5f, 0, 2.5f, 2.0f, w2 * 1.01f, rust, kMetal);
        }
    }
    // The walls on its two far sides (its neighbours own the others): a wide way through, or nothing, seldom shut.
    for (int side = 0; side < 2; ++side) {
        const bool alongX = side == 1;   // the wall runs along t1
        const float len = alongX ? w1 : w2, off = (alongX ? w2 : w1) * 0.5f;
        auto wall = [&](float from, float to, float y0, float y1, std::uint32_t c, Mat m) {
            if (to - from < 1.0f || y1 - y0 < 1.0f) return;
            const float mid = (from + to) * 0.5f - len * 0.5f, y = (y0 + y1) * 0.5f;
            if (alongX) slab(mid, y, off, to - from, y1 - y0, 3.0f, c, m);
            else slab(off, y, mid, 3.0f, y1 - y0, to - from, c, m);
        };
        const int n = alongX ? j : i;
        if (hangar && (n % 2) == 0) continue;   // (inside the hangar)
        const float u = rng.unit();
        if (u < 0.26f + stripped * 0.3f) {   // taken: the frame's foot and head left
            if (rng.chance(0.5f)) wall(0, len, h - 6.0f, h, steel, kMetal);
        } else if (u < 0.92f) {   // a doorway, 28 to 44 wide and 26 to 34 high
            const float wide = rng.range(28.0f, 44.0f), high = rng.range(26.0f, 34.0f), at0 = rng.range(5.0f, len - wide - 5.0f);
            const Mat m = rng.chance(0.4f) ? kHull : kConcrete;
            wall(0, at0, 0, h, conc, m);
            wall(at0 + wide, len, 0, h, conc, m);
            wall(at0, at0 + wide, high, h, conc, m);
        } else wall(0, len * rng.range(0.55f, 1.0f), 0, h, conc, kConcrete);   // collapsed or whole
    }
    // The posts at its corner, and ribs.
    if (!hangar || ((i % 2) == 1 && (j % 2) == 1)) {
        const float tall = rng.chance(0.15f) ? rng.range(0.2f, 0.6f) : 1.0f;
        slab(w1 * 0.5f, h * tall * 0.5f, w2 * 0.5f, 6.5f, h * tall, 6.5f, steel, kMetal);
    }
    if (rng.chance(0.3f)) put(beam(at(-w1 * 0.5f, 2.0f, w2 * 0.47f), at(w1 * 0.5f, h - 2.0f, w2 * 0.47f), 2.2f, rust, kMetal));
    // What is in it.
    const float what = rng.unit();
    if (hangar) {
        if (what < 0.5f) {   // cradles for craft long gone, and a gantry
            for (const float x : {-0.25f, 0.25f})
                for (const float z : {-0.2f, 0.2f}) slab(x * w1, 3.0f, z * w2, 6.0f, 6.0f, 12.0f, rust, kScrap);
            slab(0, h - 8.0f, 0, w1, 2.5f, 3.0f, tone(rng, kOchre * 0.6f), kPaint);
            slab(rng.range(-20.0f, 20.0f), h - 14.0f, 0, 5.0f, 8.0f, 6.0f, steel, kMetal);
        }
    } else if (what < 0.10f) {   // rooms: storage and quarters, 20 to 40 across, open at the front
        const int rooms = rng.range(2, 3);
        const float rw = w1 / static_cast<float>(rooms), deep = rng.range(10.0f, 20.0f), high = rng.range(10.0f, 20.0f), z = -w2 * 0.5f + 3.0f;
        slab(0, high, z + deep * 0.5f, w1, 1.2f, deep, conc, kFloor);
        for (int q = 0; q <= rooms; ++q) slab(-w1 * 0.5f + rw * static_cast<float>(q), high * 0.5f, z + deep * 0.5f, 1.2f, high, deep, conc, kConcrete);
        for (int q = 0; q < rooms; ++q)
            if (rng.chance(0.5f)) slab(-w1 * 0.5f + rw * (static_cast<float>(q) + 0.5f), 3.5f, z + 3.0f, rng.range(3.0f, 8.0f), rng.range(2.0f, 5.0f), 3.0f, rust, kScrap);
    } else if (what < 0.17f) {   // machinery mounts, emptied: plinths, stubs, open channels
        for (int q = 0; q < 4; ++q) {
            const float x = rng.range(-0.3f, 0.3f) * w1, z = rng.range(-0.3f, 0.3f) * w2;
            slab(x, 2.5f, z, 10.0f, 2.5f, 8.0f, steel, kMetal);
            for (const float b : {-3.5f, 3.5f}) slab(x + b, 5.0f, z, 0.8f, rng.range(1.5f, 4.0f), 0.8f, rust, kScrap);
        }
        for (const float z : {-0.12f, 0.12f}) slab(0, 2.0f, z * w2, w1 * 0.8f, 1.0f, 1.6f, tone(rng, kDark), kMetal);
    } else if (what < 0.24f) {   // the scavengers' leavings: heaps of scrap, a cart, cutting gear
        const float x = rng.range(-0.25f, 0.25f) * w1, z = rng.range(-0.25f, 0.25f) * w2;
        for (int q = 0; q < 16; ++q) {
            const Vec3 p = at(x + rng.range(-9.0f, 9.0f), 2.0f + rng.range(0.0f, 3.5f), z + rng.range(-9.0f, 9.0f));
            const Vec3 d = normalize(Vec3{rng.signedUnit(), rng.signedUnit(), rng.signedUnit()});
            put(beam(p - d * 3.0f, p + d * 3.0f, rng.range(0.5f, 2.4f), rng.chance(0.5f) ? rust : steel, kScrap));
        }
        slab(x + 14.0f, 3.2f, z, 7.0f, 2.2f, 4.0f, tone(rng, kOchre * 0.5f), kPaint);
    } else if (what < 0.29f) {   // shelters knocked together, with a light still burning
        const float x = rng.range(-0.25f, 0.25f) * w1, z = rng.range(-0.25f, 0.25f) * w2;
        for (int q = 0; q < 4; ++q) {
            const float qx = x + rng.range(-16.0f, 16.0f), qz = z + rng.range(-16.0f, 16.0f), qh = rng.range(3.0f, 6.0f);
            slab(qx, 1.5f + qh * 0.5f, qz, rng.range(5.0f, 10.0f), qh, rng.range(5.0f, 9.0f), tone(rng, rng.chance(0.5f) ? kRust * 1.4f : kWhitish * 0.5f), kScrap);
        }
        if (rng.chance(0.4f)) slab(x, 8.0f, z, 1.4f, 1.4f, 1.4f, packRGBA(Vec3{1.0f, 0.6f, 0.25f}), kLamp, 1.0f);
    } else if (what < 0.34f) {   // a temporary bridge and ladders
        const float y = rng.range(12.0f, 24.0f), z = rng.range(-0.3f, 0.3f) * w2;
        slab(0, y, z, w1, 1.0f, 4.0f, rust, kScrap);
        for (const float rail : {-2.2f, 2.2f}) slab(0, y + 1.8f, z + rail, w1, 0.3f, 0.3f, steel, kMetal, 1.0f);
        const float lx = rng.range(-0.3f, 0.3f) * w1;
        for (const float rail : {-1.0f, 1.0f}) put(beam(at(lx + rail, 1.0f, z + 6.0f), at(lx + rail, y, z + 2.0f), 0.3f, rust, kScrap, 1.0f));
    } else if (what < 0.42f) {   // pipes and hanging cable
        for (int q = 0; q < 3; ++q) slab(0, h - 4.0f - 2.6f * static_cast<float>(q), rng.range(-0.4f, 0.4f) * w2, w1, 1.8f, 1.8f, q == 1 ? rust : steel, kMetal);
        for (int q = 0; q < 5; ++q) {
            const Vec3 p = at(rng.range(-0.4f, 0.4f) * w1, h - 3.0f, rng.range(-0.4f, 0.4f) * w2);
            put(beam(p, p - s.n * rng.range(8.0f, 30.0f) + s.t1 * rng.range(-4.0f, 4.0f), 0.5f, tone(rng, kDark), kMetal, 1.0f));
        }
    }
    if (rng.chance(0.05f)) slab(w1 * 0.5f - 4.0f, h * 0.55f, w2 * 0.5f - 4.0f, 1.2f, 2.6f, 1.2f, packRGBA(rng.chance(0.5f) ? Vec3{1.0f, 0.5f, 0.15f} : Vec3{0.3f, 0.75f, 1.0f}), kLamp, 1.0f);
    // Whatever is held by nothing: on the deck, hung from the one above, or reaching the next cell (whose own walls and posts hold it).
    unhang(out.boxes, [&](const Box& b) {
        const float low = dot(b.o - s.n * r0, s.n) - reach(b, s.n), high = low + 2.0f * reach(b, s.n);
        const float x = dot(b.o - s.n * rc, s.t1), z = dot(b.o - s.n * rc, s.t2);
        return low < 1.2f || high > h - 1.0f || std::abs(x) + reach(b, s.t1) > w1 * 0.5f - 0.5f || std::abs(z) + reach(b, s.t2) > w2 * 0.5f - 0.5f;
    }, [&](Vec3 p) { return p - s.n * (dot(p - s.n * r0, s.n) - 1.0f); }, s.n, tone(rng, kRust * 1.3f));
}

int Ship::stream(Vec3, int, std::vector<Chunk>&) { return 0; }   // (the works are made once, at the start)

// ---- collision -----------------------------------------------------------------------------------------------------------------------------------

void Ship::index() {
    solid_.clear();
    for (const Chunk& c : fixed)
        for (const Box& b : c.boxes) {
            if (b.soft > 0.0f) continue;
            const Vec3 half{reach(b, {1, 0, 0}), reach(b, {0, 1, 0}), reach(b, {0, 0, 1})};
            const Vec3 lo = b.o - half, hi = b.o + half;
            for (int x = static_cast<int>(std::floor(lo.x / kBucket)); x <= static_cast<int>(std::floor(hi.x / kBucket)); ++x)
                for (int y = static_cast<int>(std::floor(std::max(lo.y, -600.0f) / kBucket)); y <= static_cast<int>(std::floor(hi.y / kBucket)); ++y)
                    for (int z = static_cast<int>(std::floor(lo.z / kBucket)); z <= static_cast<int>(std::floor(hi.z / kBucket)); ++z) solid_[bucket(x, y, z)].push_back(&b);
        }
}

namespace {
bool pushOut(const Box& b, Vec3& p, float r) {
    const float lx = length(b.ax), ly = length(b.ay), lz = length(b.az);
    if (lx <= 0.0f || ly <= 0.0f || lz <= 0.0f) return false;
    const Vec3 ex = b.ax / lx, ey = b.ay / ly, ez = b.az / lz, d = p - b.o;
    const Vec3 q{dot(d, ex), dot(d, ey), dot(d, ez)}, h{lx * 0.5f, ly * 0.5f, lz * 0.5f};
    if (std::abs(q.x) >= h.x + r || std::abs(q.y) >= h.y + r || std::abs(q.z) >= h.z + r) return false;
    const Vec3 n{clampf(q.x, -h.x, h.x), clampf(q.y, -h.y, h.y), clampf(q.z, -h.z, h.z)}, o = q - n;
    const float dist = length(o);
    Vec3 move;
    if (dist > 1e-4f) {
        if (dist >= r) return false;
        move = o * ((r - dist) / dist);
    } else {   // inside: out by the nearest face
        const float gx = h.x - std::abs(q.x), gy = h.y - std::abs(q.y), gz = h.z - std::abs(q.z);
        if (gx <= gy && gx <= gz) move = {(q.x < 0 ? -1.0f : 1.0f) * (gx + r), 0, 0};
        else if (gy <= gz) move = {0, (q.y < 0 ? -1.0f : 1.0f) * (gy + r), 0};
        else move = {0, 0, (q.z < 0 ? -1.0f : 1.0f) * (gz + r)};
    }
    p += ex * move.x + ey * move.y + ez * move.z;
    return true;
}
}  // namespace

bool Ship::collide(Vec3& p, float r) const {
    bool hit = false;
    for (int round_ = 0; round_ < 3; ++round_) {
        bool any = false;
        const auto found = solid_.find(bucket(static_cast<int>(std::floor(p.x / kBucket)), static_cast<int>(std::floor(p.y / kBucket)), static_cast<int>(std::floor(p.z / kBucket))));
        if (found != solid_.end())
            for (const Box* b : found->second) any |= pushOut(*b, p, r);
        // (a box just over the bucket's edge)
        for (const Vec3 o : {Vec3{r, 0, 0}, Vec3{-r, 0, 0}, Vec3{0, r, 0}, Vec3{0, -r, 0}, Vec3{0, 0, r}, Vec3{0, 0, -r}}) {
            const Vec3 q = p + o;
            const auto near_ = solid_.find(bucket(static_cast<int>(std::floor(q.x / kBucket)), static_cast<int>(std::floor(q.y / kBucket)), static_cast<int>(std::floor(q.z / kBucket))));
            if (near_ != solid_.end() && near_ != found)
                for (const Box* b : near_->second) any |= pushOut(*b, p, r);
        }
        const auto near_ = where_.find(bucket(static_cast<int>(std::floor(p.x / kBucket)), static_cast<int>(std::floor(p.y / kBucket)), static_cast<int>(std::floor(p.z / kBucket))));
        if (near_ != where_.end())
            for (const Chunk* c : near_->second) {
                if (length(c->centre - p) > c->radius + r) continue;
                for (const Box& b : solidOf(*c))
                    if (b.soft <= 0.0f) any |= pushOut(b, p, r);
            }
        hit |= any;
        if (!any) break;
    }
    return hit;
}

}  // namespace capital
