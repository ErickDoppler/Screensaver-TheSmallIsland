// The giant worms of the radioactive sea (docs/RADIOACTIVE-SEA.md, stage 3): an old species, alive, that has grown machines into itself. 120 km long and
// two thick, plated like a ship, lamps down its sides, a jaw that opens in two halves, arms under it.
//
// A worm is three things:
//   Build   its body, straight, in its own measures: z metres along it from the base of the head (the head lies in front, at negative z, the tail at
//           +length), x to its right and y up from its middle line. Made once from its seed, never again.
//   Track   the way it swims: up out of the sea, over and down, a line through space as long as it lives. The body lies on it: what the head has passed
//           the rest passes after it, in the same place. It is worked out from the seed, so a worm is where the clock says it is.
//   Pose    where it lies now: points of the track, evenly along the body, for the vertex shader to bend the straight body by (shaders/worm_skin.glsl).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "core/mathx.hpp"
#include "core/rng.hpp"

namespace mc::world::worm {

constexpr float kSpeed = 200.0f / 3.6f;   // metres a second
constexpr int kSpinePoints = 330;   // (the body is 29500 long now - twenty more sections than the seven it had - and the spine keeps its slice of about ninety)
constexpr int kJoints = 8;                // 0 the body, 1 and 2 the halves of the lower jaw, 3 to 6 the arms, 7 the middle of the throat floor

enum Part : std::uint32_t { kArmour, kUnder, kBelly, kHorn, kTooth, kLamp, kFlesh, kMachine, kEye, kFurnace };

struct Vertex {
    Vec3 at, normal;
    Vec2 uv;               // metres round it and along it
    std::uint32_t kind;    // bytes: part, joint, how deep it lies between plates (0..255), a number of its own
};

// Where water runs off it: the lips of the plates and the jaws.
struct Drip {
    Vec3 at, normal;
    float size;            // metres across
    float own;             // 0..1, its own number
    float joint = 0.0f;    // what it hangs on
};

struct Look {
    Vec3 dark, light;      // the armour's colours
    Vec3 sheen;            // what it turns at a glancing look
    Vec3 lamp, seam;       // the lamps, and the light in the cracks and the lines
    float scales = 1.0f;   // how scaly and how much of a machine
    float lines = 1.0f;
    float rust = 0.5f;
    const char* name = "";
};

struct Build {
    std::uint32_t seed = 0;
    float length = 120000.0f, radius = 1000.0f;
    float headLength = 4600.0f;
    Look look;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Drip> drips;
    std::vector<float> lips;        // how far back each ring of plates ends
    Vec3 eye, eyeOut;               // its great right eye, and the way it looks
};
// `detail` 1 is the one seen from close by; 0.5 has half the points each way.
Build build(std::uint32_t seed, float length = 120000.0f, float radius = 1000.0f, float detail = 1.0f);

// One time it comes out: metres along its track.
struct Leap {
    double from = 0.0, rise = 0.0, fall = 0.0, to = 0.0;   // the deep before it, up through the surface, down through it, the deep after it
    float cot = 0.0f;                                      // how slanting it comes up: the cotangent of its slope there
    float top = -1e9f;                                     // metres over the sea
};

class Track {
public:
    Track(std::uint32_t seed, float scale, Vec3 origin = {0.0f, 0.0f, 0.0f});   // 1 for the full-grown; the sea's level is y = 0
    Vec3 at(double u);     // `u` metres along it
    Vec3 way(double u);    // which way it goes there
    Leap leap(double u);   // the one `u` is in
    // It does not swim farther than about `metres` from `home` before it bends back (0: it swims where it likes).
    void leash(float metres, Vec3 home) { leash_ = metres, home_ = home; }
    // Where it will not go: it turns away well before it gets there. A giant needs depth.
    void shallows(std::function<bool(Vec3)> where) { shallow_ = std::move(where); }

private:
    void grow(double u);
    void arc(bool up);
    static constexpr float kStep = 250.0f;
    std::uint32_t seed_;
    float scale_;
    int arcs_ = 0;
    float heading_ = 0.0f, leash_ = 0.0f;
    std::function<bool(Vec3)> shallow_;
    Vec3 home_{0.0f, 0.0f, 0.0f};
    std::vector<Vec3> points_;
    std::vector<Leap> leaps_;
};

struct Frame {
    Vec3 middle, right, up, back;   // back: to the tail
};
Frame frame(Track& track, double u);
// A place in the body's own measures, in the world, with the head's base at `u`.
Vec3 onBody(Track& track, double u, Vec3 local);

struct Pose {
    Vec4 point[kSpinePoints];   // and the seconds since it came out of the water (below nothing: until it does)
    Vec4 up[kSpinePoints];      // and the cotangent of the slope it came out at
    float step = 0.0f;          // metres of body between two of them
};
// With the head's base at `u`.
Pose pose(const Build& b, Track& track, double u);

// Where it goes through the sea's surface, is about to, or has just been.
struct Contact {
    Vec3 at{0.0f, 0.0f, 0.0f}, way{0.0f, 1.0f, 0.0f};
    float z = 0.0f, radius = 0.0f;   // what of it is there now: how far back, how thick (0 nothing)
    float growth = 0.0f;             // how fast that gets thicker, m/s: what the water has to make way for
    float age = 0.0f;                // seconds since the snout touched; before it does, below 0
    float lip = 0.0f;                // 0..1: the edge of a ring of plates goes through
    float boil = 0.0f, dome = 0.0f;  // bubbles, and how far the water is lifted
    float foam = 0.0f, patch = 0.0f; // how white, how far out
    bool up = false;
};
void contacts(const Build& b, Track& track, double u, std::vector<Contact>& out);   // (adds to `out`)
float radiusAt(const Build& b, double z);

// How far its jaw is open, 0..1, by where it is: shut through the water both ways.
float jawAt(const Build& b, Track& track, double u);

// The water thrown up: each drop or puff flies on its own from where it was born, worked out in the shader, so only new ones are ever written.
class Spray {
public:
    struct Drop {
        Vec3 at{0.0f, -1e6f, 0.0f};
        float born = -1e6f;
        Vec3 go{0.0f, 0.0f, 0.0f};
        float size = 0.0f;
        float fall = 50.0f, life = 0.0f, own = 0.0f, spare = 0.0f;   // the speed it cannot fall faster than
    };
    explicit Spray(std::size_t most) : drops(most) {}
    void clear() { drops.assign(drops.size(), Drop{}); }
    void emit(const std::vector<Contact>& contacts, float radius, float time, float dt);
    std::vector<Drop> drops;

private:
    Rng rng_{77u};
    std::size_t next_ = 0;
    float owed_ = 0.0f;
};

// The joints' turns, column by column, in the body's own measures: how far the jaw is open (0..1) and what the arms do at `time`.
void joints(const Build& b, float jaw, float time, Mat4 out[kJoints]);

}  // namespace mc::world::worm
