// The landscape noise of Screensaver-Mriya (src/terrain.c, shaders/terrain_fn.glsl), carried over: hash value noise with its slope worked out
// analytically, fbm built on it, the slope-damped "eroded" mountain, and the warped-noise river field. Header-only, thread-safe, nothing to set up.
//
// A river there is the zero line of a warped noise, not a drawn line: so it is smooth at every scale, and it wanders the way water does. Here the zero
// line is found, one point at a time, along a corridor (traceRiver in ground.cpp), because the radioactive river and its tunnel need a path to be
// built on.
#pragma once

#include <cmath>
#include <cstdint>

namespace mc::landnoise {

struct V2 {
    float x, y;
};

inline std::uint32_t seed32(std::uint64_t s) { return static_cast<std::uint32_t>(s ^ (s >> 32)); }

inline std::uint32_t hash(std::int32_t x, std::int32_t y, std::uint32_t seed) {
    std::uint32_t h = (static_cast<std::uint32_t>(x) * 0x27d4eb2du) ^ (static_cast<std::uint32_t>(y) * 0x165667b1u) ^ seed;
    h = (h ^ (h >> 15)) * 0x85ebca6bu;
    h = (h ^ (h >> 13)) * 0xc2b2ae35u;
    return h ^ (h >> 16);
}

inline float lattice(std::int32_t x, std::int32_t y, std::uint32_t s) {
    return static_cast<float>(hash(x, y, s) >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

inline V2 rot(V2 p) { return {0.8f * p.x - 0.6f * p.y, 0.6f * p.x + 0.8f * p.y}; }

// Value, d/dx, d/dy.
inline void noised(V2 p, std::uint32_t s, float out[3]) {
    const float ixf = std::floor(p.x), iyf = std::floor(p.y);
    const float fx = p.x - ixf, fy = p.y - iyf;
    const float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
    const float uy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
    const float dux = 30.0f * fx * fx * (fx * (fx - 2.0f) + 1.0f);
    const float duy = 30.0f * fy * fy * (fy * (fy - 2.0f) + 1.0f);
    const auto ix = static_cast<std::int32_t>(ixf), iy = static_cast<std::int32_t>(iyf);
    const float a = lattice(ix, iy, s), b = lattice(ix + 1, iy, s), c = lattice(ix, iy + 1, s), d = lattice(ix + 1, iy + 1, s);
    const float k1 = b - a, k2 = c - a, k3 = a - b - c + d;
    out[0] = a + k1 * ux + k2 * uy + k3 * ux * uy;
    out[1] = dux * (k1 + k3 * uy);
    out[2] = duy * (k2 + k3 * ux);
}

inline float noise(V2 p, std::uint32_t s) {
    float n[3];
    noised(p, s, n);
    return n[0];
}

inline float fbm(V2 p, int octaves, std::uint32_t s) {
    float sum = 0.0f, amp = 0.5f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * noise(p, s + static_cast<std::uint32_t>(i) * 7919u);
        p = rot(p);
        p.x *= 2.03f;
        p.y *= 2.03f;
        amp *= 0.5f;
    }
    return sum;
}

// An octave counts fully down to `minWave` metres and not at all under it.
inline float octaveWeight(float wave, float minWave) {
    const float w = wave / minWave - 1.0f;
    return w < 0.0f ? 0.0f : (w > 1.0f ? 1.0f : w);
}

// The mountain: fbm whose octaves are damped where the slope so far is steep, so the ridges and valleys read as eroded, not as noise. About [0, 1].
inline float mountain(V2 p, float scaleMetres, std::uint32_t s, float minWave) {
    float sum = 0.0f, amp = 0.5f, wave = scaleMetres, dx = 0.0f, dy = 0.0f;
    for (int i = 0; i < 11; ++i) {
        const float w = octaveWeight(wave, minWave);
        if (w <= 0.0f) break;
        float n[3];
        noised(p, s + static_cast<std::uint32_t>(i) * 104729u, n);
        const float r = 1.0f - std::fabs(n[0]);
        // The fold's slope, its sign eased across the crest (a hard flip makes a step along every crest).
        const float sg = -n[0] / (std::fabs(n[0]) + 0.08f);
        dx += sg * n[1] * amp;
        dy += sg * n[2] * amp;
        sum += w * amp * r * r / (1.0f + (dx * dx + dy * dy) * 1.4f);
        p = rot(p);
        p.x *= 2.0f;
        p.y *= 2.0f;
        wave *= 0.5f;
        amp *= 0.5f;
    }
    return sum;
}

// The river field: Mriya's warped noise (the warp is what makes the bends), with two finer scales on it for the meanders of a river that is already
// following a valley. Its zero line is the middle of the river.
inline float riverField(float x, float z, std::uint32_t seed) {
    V2 q{x / 6000.0f, z / 6000.0f};
    const float wx = fbm({q.x * 1.7f + 3.1f, q.y * 1.7f + 3.1f}, 3, seed + 61u);
    const float wz = fbm({q.x * 1.7f + 9.2f, q.y * 1.7f + 9.2f}, 3, seed + 62u);
    q.x += 0.55f * wx;
    q.y += 0.55f * wz;
    const float coarse = noise(q, seed + 63u);
    const float middle = 0.35f * noise({q.x * 3.3f + 5.0f, q.y * 3.3f + 5.0f}, seed + 64u);
    const float fine = 0.12f * noise({x / 700.0f + 11.0f, z / 700.0f + 11.0f}, seed + 65u);
    return coarse + middle + fine;
}

}  // namespace mc::landnoise
