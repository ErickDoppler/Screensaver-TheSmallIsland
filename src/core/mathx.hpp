// Vectors, matrices and the handful of scalar helpers the whole engine shares.
//
// Conventions, chosen to match OpenGL and OpenXR so nothing has to be flipped
// at the boundary:
//   * right-handed, metres, +Y up;
//   * +X east, +Z south, so a camera at yaw 0 looks north along -Z;
//   * mat4 is column-major, m[column][row], as glUniformMatrix4fv expects;
//   * a Basis is orthonormal with x right, y up, z backward (-z forward).
#pragma once

#include <cmath>
#include <cstdint>

namespace mc {

inline constexpr float kPi     = 3.14159265358979323846f;
inline constexpr float kTau    = 6.28318530717958647692f;
inline constexpr float kDegree = kPi / 180.0f;

// ---------------------------------------------------------------- scalars --

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float saturate(float v) { return clampf(v, 0.0f, 1.0f); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float sign(float v) { return v < 0.0f ? -1.0f : 1.0f; }
inline float fract(float v) { return v - std::floor(v); }

inline float smoothstep(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Maps x from [a,b] onto [0,1], clamped. The inverse of lerp, with a guard
// for the degenerate range so callers need not check.
inline float remap01(float x, float a, float b) {
    return b - a > 1e-9f ? clampf((x - a) / (b - a), 0.0f, 1.0f) : 0.0f;
}

// Frame-rate independent exponential approach: `tau` is the time constant in
// seconds, so the result is the same whatever the frame took.
inline float approach(float current, float target, float tau, float dt) {
    if (tau <= 0.0f) return target;
    return current + (target - current) * (1.0f - std::exp(-dt / tau));
}

// The shortest signed difference between two angles, in (-pi, pi].
inline float angleDelta(float from, float to) {
    float d = std::fmod(to - from + kPi, kTau);
    if (d < 0.0f) d += kTau;
    return d - kPi;
}

// ---------------------------------------------------------------- vectors --

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit constexpr Vec3(float s) : x(s), y(s), z(s) {}
};

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    constexpr Vec4() = default;
    constexpr Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(Vec3 v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
};

constexpr Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
constexpr Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
constexpr Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
constexpr float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
constexpr float cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
inline float length(Vec2 a) { return std::sqrt(dot(a, a)); }
inline Vec2 normalize(Vec2 a) { float l = length(a); return l > 1e-12f ? a * (1.0f / l) : a; }
inline Vec2 lerp(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }
inline Vec2 rotate(Vec2 a, float radians) {
    float s = std::sin(radians), c = std::cos(radians);
    return {a.x * c - a.y * s, a.x * s + a.y * c};
}

constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
constexpr Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 operator*(float s, Vec3 a) { return a * s; }
constexpr Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr Vec3 operator/(Vec3 a, float s) { return a * (1.0f / s); }
inline Vec3& operator+=(Vec3& a, Vec3 b) { a = a + b; return a; }
inline Vec3& operator-=(Vec3& a, Vec3 b) { a = a - b; return a; }
inline Vec3& operator*=(Vec3& a, float s) { a = a * s; return a; }

constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline float distance(Vec3 a, Vec3 b) { return length(a - b); }
inline Vec3 normalize(Vec3 a) { float l = length(a); return l > 1e-12f ? a * (1.0f / l) : a; }
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline Vec3 minv(Vec3 a, Vec3 b) {
    return {a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z};
}
inline Vec3 maxv(Vec3 a, Vec3 b) {
    return {a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z};
}

// The horizontal part of a 3D point, as the city's plan-view maths wants it.
constexpr Vec2 xz(Vec3 v) { return {v.x, v.z}; }
constexpr Vec3 xzTo3(Vec2 v, float y = 0.0f) { return {v.x, y, v.y}; }

// ------------------------------------------------------------------ basis --

// An orthonormal frame: x right, y up, z backward. -z is forward, which is
// what OpenGL's view matrix and OpenXR's poses both assume.
struct Basis {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};

    Vec3 forward() const { return -z; }
    Vec3 apply(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
};

// Yaw about +Y, then pitch about the rotated +X. Yaw 0, pitch 0 looks along
// -Z; positive pitch looks up.
inline Basis basisFromYawPitch(float yaw, float pitch) {
    float cy = std::cos(yaw), sy = std::sin(yaw);
    float cp = std::cos(pitch), sp = std::sin(pitch);
    Vec3 fwd{sy * cp, sp, -cy * cp};
    Vec3 right{cy, 0.0f, sy};
    Basis b;
    b.x = right;
    b.y = cross(right, fwd);
    b.z = -fwd;
    return b;
}

// Yaw, pitch and a roll about the forward axis - the flying camera needs the
// bank angle when it turns.
inline Basis basisFromYawPitchRoll(float yaw, float pitch, float roll) {
    Basis b = basisFromYawPitch(yaw, pitch);
    if (roll == 0.0f) return b;
    float s = std::sin(roll), c = std::cos(roll);
    Vec3 nx = b.x * c + b.y * s;
    Vec3 ny = b.y * c - b.x * s;
    b.x = nx;
    b.y = ny;
    return b;
}

// b's axes expressed in a's frame: a's rotation applied to b's.
inline Basis operator*(const Basis& a, const Basis& b) {
    return {a.apply(b.x), a.apply(b.y), a.apply(b.z)};
}

// --------------------------------------------------------------- matrices --

// Column-major, m[col * 4 + row], ready to hand straight to OpenGL.
struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    float& at(int col, int row) { return m[col * 4 + row]; }
    float at(int col, int row) const { return m[col * 4 + row]; }
};

inline Mat4 mat4Identity() { return Mat4{}; }

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    }
    return r;
}

// The general inverse, by cofactors. Used to turn a pixel back into a ray;
// a singular matrix gives the identity rather than infinities.
inline Mat4 inverse(const Mat4& a) {
    const float* m = a.m;
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
             m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
             m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
              m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
             m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
             m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
             m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
             m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
              m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
             m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
              m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    Mat4 r;
    if (std::fabs(det) < 1e-20f) return r;
    float s = 1.0f / det;
    for (int i = 0; i < 16; ++i) r.m[i] = inv[i] * s;
    return r;
}

inline Vec4 operator*(const Mat4& a, Vec4 v) {
    return {a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * v.w,
            a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * v.w,
            a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * v.w,
            a.m[3] * v.x + a.m[7] * v.y + a.m[11] * v.z + a.m[15] * v.w};
}

inline Mat4 mat4Translate(Vec3 t) {
    Mat4 r;
    r.m[12] = t.x;
    r.m[13] = t.y;
    r.m[14] = t.z;
    return r;
}

inline Mat4 mat4Scale(Vec3 s) {
    Mat4 r;
    r.m[0] = s.x;
    r.m[5] = s.y;
    r.m[10] = s.z;
    return r;
}

inline Mat4 mat4RotateY(float radians) {
    float s = std::sin(radians), c = std::cos(radians);
    Mat4 r;
    r.m[0] = c;
    r.m[2] = -s;
    r.m[8] = s;
    r.m[10] = c;
    return r;
}

inline Mat4 mat4Perspective(float fovyRadians, float aspect, float znear, float zfar) {
    Mat4 r;
    for (float& v : r.m) v = 0.0f;
    float f = 1.0f / std::tan(fovyRadians * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zfar + znear) / (znear - zfar);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * zfar * znear) / (znear - zfar);
    return r;
}

// A frustum given the tangents of its four half-angles, which need not be
// symmetric: a headset eye looks off to one side of its own screen.
inline Mat4 mat4Frustum(float tanL, float tanR, float tanD, float tanU, float znear, float zfar) {
    Mat4 r;
    for (float& v : r.m) v = 0.0f;
    float w = tanR - tanL, h = tanU - tanD;
    r.m[0] = 2.0f / w;
    r.m[5] = 2.0f / h;
    r.m[8] = (tanR + tanL) / w;
    r.m[9] = (tanU + tanD) / h;
    r.m[10] = (zfar + znear) / (znear - zfar);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * zfar * znear) / (znear - zfar);
    return r;
}

// View matrix from a camera basis at `eye` - the shape OpenXR hands back.
inline Mat4 mat4View(const Basis& b, Vec3 eye) {
    Mat4 r;
    r.m[0] = b.x.x; r.m[4] = b.x.y; r.m[8]  = b.x.z;
    r.m[1] = b.y.x; r.m[5] = b.y.y; r.m[9]  = b.y.z;
    r.m[2] = b.z.x; r.m[6] = b.z.y; r.m[10] = b.z.z;
    r.m[12] = -dot(b.x, eye);
    r.m[13] = -dot(b.y, eye);
    r.m[14] = -dot(b.z, eye);
    return r;
}

inline Mat4 mat4LookAt(Vec3 eye, Vec3 target, Vec3 up) {
    Vec3 f = normalize(target - eye);
    Vec3 s = normalize(cross(f, up));
    Basis b;
    b.x = s;
    b.y = cross(s, f);
    b.z = -f;
    return mat4View(b, eye);
}

// ------------------------------------------------------------- quaternion --

struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
};

inline Basis basisFromQuat(Quat q) {
    float x = q.x, y = q.y, z = q.z, w = q.w;
    Basis b;
    b.x = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    b.y = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    b.z = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    return b;
}

// The rotation that turns the world axes into b's (the inverse of basisFromQuat).
inline Quat quatFromBasis(const Basis& b) {
    // The matrix with b.x, b.y, b.z as its columns.
    const float m00 = b.x.x, m10 = b.x.y, m20 = b.x.z;
    const float m01 = b.y.x, m11 = b.y.y, m21 = b.y.z;
    const float m02 = b.z.x, m12 = b.z.y, m22 = b.z.z;
    Quat q;
    const float tr = m00 + m11 + m22;
    if (tr > 0.0f) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    return q;
}

// Yaw, pitch and roll out of a basis (the inverse of basisFromYawPitchRoll).
inline void yawPitchRollOf(const Basis& b, float* yaw, float* pitch, float* roll) {
    const Vec3 fwd = -b.z;
    const float p = std::asin(clampf(fwd.y, -1.0f, 1.0f));
    const float y = std::atan2(fwd.x, -fwd.z);
    const Vec3 right0{std::cos(y), 0.0f, std::sin(y)};
    const Vec3 up0 = cross(right0, fwd);
    *yaw = y;
    *pitch = p;
    *roll = std::atan2(dot(b.x, up0), dot(b.x, right0));
}

inline Quat quatMul(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat quatConj(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

// --------------------------------------------------------------- frustum ---

// Six world-space planes, each stored as (nx, ny, nz, d) with the inside at
// n.p + d >= 0. Extracted from a view-projection matrix (Gribb/Hartmann), and
// used to drop whole chunks before anything in them is touched.
struct Frustum {
    Vec4 plane[6];

    void fromViewProj(const Mat4& vp) {
        auto row = [&](int i) { return Vec4{vp.m[i], vp.m[4 + i], vp.m[8 + i], vp.m[12 + i]}; };
        Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
        auto add = [&](int i, Vec4 a, Vec4 b, float s) {
            Vec4 p{a.x + s * b.x, a.y + s * b.y, a.z + s * b.z, a.w + s * b.w};
            float l = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            if (l > 1e-12f) { p.x /= l; p.y /= l; p.z /= l; p.w /= l; }
            plane[i] = p;
        };
        add(0, r3, r0, 1.0f);   // left
        add(1, r3, r0, -1.0f);  // right
        add(2, r3, r1, 1.0f);   // bottom
        add(3, r3, r1, -1.0f);  // top
        add(4, r3, r2, 1.0f);   // near
        add(5, r3, r2, -1.0f);  // far
    }

    // True when any part of the box may be visible. Conservative: a box that
    // straddles two planes without touching the frustum can still pass, which
    // costs a draw and never drops one that should be seen.
    bool testBox(Vec3 centre, Vec3 halfExtent) const {
        for (const Vec4& p : plane) {
            float r = halfExtent.x * std::abs(p.x) + halfExtent.y * std::abs(p.y) +
                      halfExtent.z * std::abs(p.z);
            if (p.x * centre.x + p.y * centre.y + p.z * centre.z + p.w + r < 0.0f) return false;
        }
        return true;
    }

    bool testSphere(Vec3 centre, float radius) const {
        for (const Vec4& p : plane) {
            if (p.x * centre.x + p.y * centre.y + p.z * centre.z + p.w + radius < 0.0f) return false;
        }
        return true;
    }
};

// ----------------------------------------------------------------- colour --

// Packs linear 0..1 RGB into the 8-bit-per-channel form the instance buffers
// carry, as 0xAABBGGRR so GL_UNSIGNED_BYTE/normalized reads it back in order.
inline std::uint32_t packRGBA(float r, float g, float b, float a = 1.0f) {
    auto q = [](float v) { return static_cast<std::uint32_t>(saturate(v) * 255.0f + 0.5f); };
    return q(r) | (q(g) << 8) | (q(b) << 16) | (q(a) << 24);
}
inline std::uint32_t packRGBA(Vec3 c, float a = 1.0f) { return packRGBA(c.x, c.y, c.z, a); }

// Four 0..1 scalars into one 32-bit attribute, same byte order.
inline std::uint32_t packUnit4(float a, float b, float c, float d) {
    return packRGBA(a, b, c, d);
}

// sRGB hex (0xRRGGBB) to linear RGB. Settings and palettes are written in hex
// because that is how a person reads a colour; the renderer works in linear.
inline Vec3 fromHexSRGB(std::uint32_t hex) {
    auto ch = [](std::uint32_t v) {
        float s = static_cast<float>(v) / 255.0f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    return {ch((hex >> 16) & 0xFF), ch((hex >> 8) & 0xFF), ch(hex & 0xFF)};
}

}  // namespace mc
