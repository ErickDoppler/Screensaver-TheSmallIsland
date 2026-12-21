// CAPITAL SHIP - THE DROWNED WORLD: a 10 km sphere, half under the radioactive sea, hollow, lived in once on its inside, stripped by generations.
// Everything here is self-contained (core, gfx, the worm) so that it can leave for a screensaver of its own.
//
// The ship's centre is the origin and the sea's level is y = 0. Metres.
//   r 4990 .. 5000   the armour: plates, rings, ribs, doors, mounts          (made once)
//   r 4490 .. 4990   what is left of the works: decks, walls, shafts, halls  (made round the eye as it goes: cells of a cube-sphere grid)
//   r 4486           the inner wall, and on it the ruined world              (made once)
// Everything solid is an oriented box, drawn and collided with from the same numbers.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "core/mathx.hpp"
#include "core/rng.hpp"

namespace capital {

using mc::Vec3;

constexpr float kOuter = 5000.0f, kArmour = 10.0f, kWall = 4486.0f, kDeep = 4492.0f, kDeck = 44.0f;
constexpr int kDecks = 11, kAcross = 90, kBlock = 2;   // cells of the works: decks, and how many along a face of the cube
constexpr int kHalls = 8;                  // the great ways in
constexpr float kHallHalfW = 60.0f, kHallHalfH = 45.0f;

enum Mat : int { kHull, kMetal, kConcrete, kFloor, kLamp, kScrap, kPaint };

// A box: its centre and its three edges, whole.
struct Box {
    Vec3 o, ax, ay, az;
    std::uint32_t colour;
    float mat;
    float soft = 0.0f;   // 1: a cable or the like, passed through
};

// A hole torn in the upper hull: a cap round `dir`, its edge ragged.
struct Breach {
    Vec3 dir, u, v;
    float angle, turn;
    float elong = 0.0f, a1 = 0.22f, a2 = 0.14f, f1 = 5.0f;   // (the edge's form: how long the hole is across, and two lobes of its rim: each hole its own)
    bool open = true;
    float rim(float phi) const { return 1.0f + elong * std::cos(2.0f * (phi - turn)) + a1 * std::sin(f1 * phi + turn) + a2 * std::sin((2.0f * f1 + 1.0f) * phi + 2.0f * turn); }
};

// A box as the card keeps it, for the works (nine million of them): its middle exact, its edges in half floats.
struct Packed {
    float o[3];
    std::uint32_t colour;
    std::uint16_t ax[3], ay[3], az[3];
    std::uint8_t mat, pad;
};
static_assert(sizeof(Packed) == 36, "a packed box is 36 bytes");

// How small a box may be (its middle measure, metres) and still be drawn, by level; a cell's boxes are kept largest first, and lod[l] is how many of
// them are at least kLodSize[l]. The far draws only the first ones: what would be smaller than a pixel or two.
constexpr int kLods = 8;
constexpr float kLodSize[kLods] = {64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.0f};

struct Chunk {
    std::vector<Box> boxes;
    Vec3 centre{};
    float radius = 0.0f;
    unsigned vao = 0, vbo = 0;   // the viewer's
    int uploaded = -1;
    std::uint32_t key = 0;   // (the works' cells: their boxes are made again when something is to touch them)
};

// A stretch of the works, six cells by six, all its decks: one draw. Its boxes are kept on the card largest first, and lod[l] is how many of them are at
// least kLodSize[l]: the far draws only the first ones.
struct Region {
    Vec3 centre{};
    float radius = 0.0f;
    Vec3 lo{}, hi{};   // the box all of it lies in
    std::vector<std::uint32_t> keys;   // its cells
    std::vector<Packed> gpu;           // until it is on the card
    int lod[kLods] = {};
    int first = 0, capacity = 0, count = 0;
    unsigned vao = 0, vaoFar = 0, vbo = 0;
    bool dirty = false;
};

const Vec3 kSun = mc::normalize(Vec3{0.30f, 0.86f, 0.38f});
Vec3 hallDir(int k);
Vec3 hallColour(int k);

class Ship {
public:
    void build(bool damaged);
    void damage();   // the worm's: a new breach, plates gone, wreckage down
    bool breached(Vec3 dir, float wider = 0.0f) const;
    bool lit(Vec3 p) const;   // does the sun come to it through a breach
    // Makes the cells of the works near `eye`, at most `most` of them a call; forgets far ones into `dropped`. Returns how many are still wanted.
    int stream(Vec3 eye, int most, std::vector<Chunk>& dropped);
    // A ball of radius `r` pushed out of everything solid.
    bool collide(Vec3& p, float r) const;
    std::size_t boxes() const;
    void sample(int n, double& ms, double& boxesPerCell) const;   // (development) what a cell costs

    std::vector<Breach> breaches;
    std::vector<Chunk> fixed;
    std::unordered_map<std::uint32_t, Chunk> cells;
    std::vector<Region> regions;
    int worksMade = 0;   // counts every time the works are made anew

private:
    void add(const Box& b);        // to the fixed
    void armour();
    void inner();
    void wreckage(const Breach& b, int seed);
    void cell(int f, int i, int j, int k, Chunk& out) const;
    void works();                  // every cell of the works, once, at the start: grouped in blocks, and indexed for collision
    void rework(std::uint32_t key, Chunk& c) const;
    void packRegion(Region& r) const;
    std::unordered_map<std::uint64_t, std::vector<const Chunk*>> where_;
    void index();
    std::unordered_map<std::uint64_t, std::vector<const Box*>> solid_;
    mutable std::unordered_map<std::uint32_t, std::vector<Box>> touched_;   // cells made again for collision, a few thousand at most
    const std::vector<Box>& solidOf(const Chunk& c) const;
public:
    mutable std::size_t reworked_ = 0;   // (development) cells made again for collision
private:
    std::vector<std::pair<float, std::uint32_t>> wanted_;
    Vec3 streamedAt_{1e9f, 0.0f, 0.0f};
};

}  // namespace capital
