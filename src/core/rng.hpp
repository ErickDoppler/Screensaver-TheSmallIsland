// Deterministic randomness.
//
// The city is streamed: a block is generated when it comes into view and
// thrown away when it leaves, and it has to come back identical. So nothing
// pulls from a single global stream. Every generator is seeded by hashing its
// own identity - the world seed mixed with a chunk coordinate, a lot index, a
// purpose tag - and the same identity always produces the same city.
//
// Spec 133: "The same seed must reproduce the same city."
#pragma once

#include <cstdint>

#include "core/mathx.hpp"

namespace mc {

// ------------------------------------------------------------------ hash --

// A 64-bit mixer (splitmix64's finaliser). Strong enough that neighbouring
// coordinates give uncorrelated streams, which is the whole point here.
inline std::uint64_t mix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

inline std::uint64_t hashCombine(std::uint64_t seed, std::uint64_t value) {
    return mix64(seed ^ (value * 0x9E3779B97F4A7C15ull));
}

inline std::uint64_t hashCoord(std::uint64_t seed, std::int32_t x, std::int32_t y) {
    std::uint64_t k = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) ^
                      static_cast<std::uint32_t>(y);
    return hashCombine(seed, k);
}

inline std::uint64_t hashCoord(std::uint64_t seed, std::int32_t x, std::int32_t y, std::int32_t z) {
    return hashCombine(hashCoord(seed, x, y), static_cast<std::uint32_t>(z));
}

// A four-character tag, so the same chunk can seed unrelated streams that
// never shadow one another: hashTag(s, "ROAD") against hashTag(s, "BLDG").
constexpr std::uint64_t tag(const char (&s)[5]) {
    return (static_cast<std::uint64_t>(static_cast<unsigned char>(s[0])) << 24) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(s[1])) << 16) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(s[2])) << 8) |
           static_cast<std::uint64_t>(static_cast<unsigned char>(s[3]));
}

// A 0..1 value straight from a hash, with no generator object: handy inside
// tight loops that need one number and nothing more.
inline float hashUnit(std::uint64_t h) {
    return static_cast<float>(mix64(h) >> 40) * (1.0f / 16777216.0f);
}

// ------------------------------------------------------------------- rng --

// PCG-XSH-RR 64/32: small, fast, and good enough that a city generated from
// it shows no structure the eye can pick out.
class Rng {
public:
    Rng() : state_(0x853C49E6748FEA9Bull), inc_(0xDA3E39CB94B95BDBull) {}
    explicit Rng(std::uint64_t seed, std::uint64_t stream = 1) { reseed(seed, stream); }

    void reseed(std::uint64_t seed, std::uint64_t stream = 1) {
        state_ = 0;
        inc_ = (stream << 1u) | 1u;
        next();
        state_ += mix64(seed);
        next();
    }

    std::uint32_t next() {
        std::uint64_t old = state_;
        state_ = old * 6364136223846793005ull + inc_;
        std::uint32_t xorshifted = static_cast<std::uint32_t>(((old >> 18u) ^ old) >> 27u);
        std::uint32_t rot = static_cast<std::uint32_t>(old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((~rot + 1u) & 31u));
    }

    // Unbiased in [0, bound). Rejects the short tail rather than taking a
    // modulo, which would skew the low values - visible as a bias towards
    // one building type over a whole district.
    std::uint32_t below(std::uint32_t bound) {
        if (bound <= 1) return 0;
        std::uint32_t threshold = (~bound + 1u) % bound;
        for (;;) {
            std::uint32_t r = next();
            if (r >= threshold) return r % bound;
        }
    }

    int range(int lo, int hiInclusive) {
        if (hiInclusive <= lo) return lo;
        return lo + static_cast<int>(below(static_cast<std::uint32_t>(hiInclusive - lo + 1)));
    }

    float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float lo, float hi) { return lo + (hi - lo) * unit(); }
    float signedUnit() { return unit() * 2.0f - 1.0f; }

    bool chance(float probability) { return unit() < probability; }

    // A value biased towards the middle of its range (the sum of two uniforms).
    // Heights and widths look more natural with a hump than flat.
    float bell(float lo, float hi) { return lo + (hi - lo) * 0.5f * (unit() + unit()); }

    // Biased towards `lo`: exponent > 1 pushes down, < 1 pushes up. Most
    // buildings should be short and a few very tall, which is this with ~2.5.
    float skewed(float lo, float hi, float exponent) {
        return lo + (hi - lo) * std::pow(unit(), exponent);
    }

    Vec2 insideUnitCircle() {
        float a = unit() * kTau;
        float r = std::sqrt(unit());
        return {std::cos(a) * r, std::sin(a) * r};
    }

    // Picks an index from a weight table. Weights need not be normalised; a
    // table that is all zeroes gives index 0.
    int pick(const float* weights, int count) {
        float total = 0.0f;
        for (int i = 0; i < count; ++i) total += weights[i] > 0.0f ? weights[i] : 0.0f;
        if (total <= 0.0f) return 0;
        float r = unit() * total;
        for (int i = 0; i < count; ++i) {
            float w = weights[i] > 0.0f ? weights[i] : 0.0f;
            if (r < w) return i;
            r -= w;
        }
        return count - 1;
    }

private:
    std::uint64_t state_;
    std::uint64_t inc_;
};

}  // namespace mc
