// The capital ship's shaders. kCommon goes in front of every one; kLit in front of every fragment shader that draws a thing in the world.

const char* kCommon = R"(
uniform mat4 uViewProj;   // (turns and projects what is seen from the eye: it has no place in it)
uniform vec3 uAnchor, uHead;   // the eye is uAnchor + uHead
uniform vec3 uEye, uSun;
uniform float uTime, uFcoef;
uniform vec4 uBreach[9], uBreachU[9], uBreachS[9];   // the way of each hole and its half angle; a way across it, and how its edge is turned
uniform int uBreaches;
uniform vec3 uSunDir, uMoonDir, uLightCol;   // the sun, the moon, and the light that is up (uSun is its way): the sun's or the moon's colour
uniform float uNight, uTwilight, uHourAngle, uSkyClock;
uniform float uDisturb;                 // the lake, when something moves under it
uniform vec4 uHit[8];                   // where the worm goes through it: x, z, its breadth there, how hard
uniform vec4 uShade[16];                // what of it lies just under: x, z, its breadth, how dark
uniform vec4 uWake[96];
uniform vec4 uWakeB[96];                 // the duck's wake: where, when, how strong
uniform vec4 uWave[24];                 // the rings its going sends out: where from, when, how hard
uniform float uStir;                    // the lake as a whole: 1 lashed, dying over two minutes once it lies still
uniform vec3 uIsle;                     // where the island is
uniform vec3 uHeadAt, uHeadWay, uHeadSide;   // the vehicle's headlights
uniform float uHeadOn;
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
float fbm(vec2 p) { return noise(p) * 0.53 + noise(p * 2.07 + 5.1) * 0.27 + noise(p * 4.13 + 9.7) * 0.14 + noise(p * 8.31 + 3.3) * 0.06; }
// The rings on the lake, and their slope. Long waves: fast, and back off the wall.
float lakeWave(vec2 p, out vec2 slope) {
    float h = 0.0;
    slope = vec2(0.0);
    for (int i = 0; i < 24; ++i) {
        if (uWave[i].w <= 0.0) continue;
        float age = uTime - uWave[i].z;
        if (age < 0.0 || age > 100.0) continue;
        vec2 to = p - uWave[i].xy;
        float d = max(length(to), 1.0), R = 110.0 * age, fade = uWave[i].w * (1.0 - smoothstep(70.0, 100.0, age));
        for (int back = 0; back < 2; ++back) {
            float at = back == 0 ? R : 8972.0 - R;
            if (back == 1 && R < 4486.0) break;
            float off = d - at;
            if (abs(off) > 420.0) continue;
            float e = fade * exp(-off * off / 28900.0) * sqrt(300.0 / (300.0 + R)) * (back == 0 ? 1.0 : 0.6);
            h += 7.0 * e * sin(off * 0.052);
            slope += to / d * (7.0 * e * 0.052 * cos(off * 0.052));
        }
    }
    return h;
}
// Does the sun come to this place through one of the holes?
float sunLit(vec3 p) {
    const float R = 4992.0;
    float b = dot(p, uSun), c = dot(p, p) - R * R;
    if (c > 0.0) return 1.0;
    vec3 q = normalize(p + uSun * (-b + sqrt(b * b - c)));
    float lit = 0.0;
    for (int i = 0; i < uBreaches; ++i) {
        float cs = dot(q, uBreach[i].xyz), a = uBreach[i].w;
        if (cs < cos(a * 1.45)) continue;
        vec3 u = uBreachU[i].xyz, v = cross(uBreach[i].xyz, u);
        float phi = atan(dot(q, v), dot(q, u)), turn = uBreachU[i].w, edge = a * (1.0 + uBreachS[i].x * cos(2.0 * (phi - turn)) + uBreachS[i].y * sin(uBreachS[i].w * phi + turn) + uBreachS[i].z * sin((2.0 * uBreachS[i].w + 1.0) * phi + 2.0 * turn));
        lit = max(lit, 1.0 - smoothstep(edge - 0.004, edge + 0.004, acos(clamp(cs, -1.0, 1.0))));
    }
    return lit;
}
vec3 sky(vec3 d) {
    // clear by day, and over the storm no cloud and no haze band; at dusk a warm glow on the horizon where the sun goes; at night the dark
    float up = clamp(d.y, 0.0, 1.0);
    vec3 day = mix(vec3(0.080, 0.105, 0.150), vec3(0.016, 0.036, 0.105), pow(up, 0.55));
    float sd = max(dot(d, uSunDir), 0.0);
    day += vec3(0.55, 0.50, 0.42) * pow(sd, 60.0) * 0.5;
    vec3 dark = mix(vec3(0.0040, 0.0070, 0.0160), vec3(0.0006, 0.0013, 0.0060), pow(up, 0.5));
    dark += vec3(0.020, 0.028, 0.050) * pow(max(dot(d, uMoonDir), 0.0), 24.0) * step(-0.02, uMoonDir.y);   // (the moon's glow)
    vec3 c = mix(day, dark, uNight);
    c += vec3(0.60, 0.24, 0.08) * uTwilight * pow(1.0 - up, 3.0) * (0.25 + 0.75 * pow(sd, 2.0)) * 0.45;   // (dusk and dawn)
    return c;
}
)";

const char* kVertexHead = R"(
#ifdef FAR_DEPTH
invariant gl_Position;   // (its depth is laid first, then it is lit where that depth is still the nearest: both must come out the same to the bit)
#endif
out float vLogz;
void place(vec3 world) {
    gl_Position = uViewProj * vec4((world - uAnchor) - uHead, 1.0);
    vLogz = 1.0 + gl_Position.w;
#ifdef FAR_DEPTH
    // (far things: the same logarithmic depth, given at the corners instead of every pixel - over a box hundreds of metres off it is the same to a hair -
    // so that the card can throw away what lies behind before it is lit)
    gl_Position.z = (2.0 * log2(max(vLogz, 1.0)) * uFcoef - 1.0) * gl_Position.w;
#endif
}
)";

const char* kLit = R"(
in float vLogz;
out vec4 frag;
uniform float uMirror;
uniform float uStudio, uStudioY;   // (development: the test scene, lit plainly - a key from the sun, a sky above, a floor's bounce below)
uniform vec3 uTree;
vec3 lightIt(vec3 world, vec3 n, vec3 albedo, float rough, float metal, vec3 glow) {
    vec3 v = normalize(uEye - world);
    if (dot(n, v) < 0.0) n = -n;
    float r = length(world);
    vec3 amb, sunC;
    float sunK;
    if (uStudio > 0.5) {
        amb = mix(vec3(0.45, 0.47, 0.50), vec3(1.0, 1.05, 1.1), n.y * 0.5 + 0.5);
        sunC = vec3(2.6, 2.4, 2.0);
        sunK = 1.0;
    } else if (r > 4994.0) {   // out under the cloud, with the sea's light from below
        amb = mix(vec3(0.020, 0.075, 0.11) * exp(-max(world.y, 0.0) / 420.0) + vec3(0.03, 0.032, 0.036), vec3(0.17, 0.20, 0.24), n.y * 0.5 + 0.5);
        sunC = vec3(0.55, 0.54, 0.52);
        sunK = 1.0;
    } else {
        // within, the only daylight is what comes down through the broken roof; in the works next to none
        float cavity = 1.0 - smoothstep(4488.0, 4505.0, r);
        amb = mix(vec3(0.0016, 0.0032, 0.0046), vec3(0.006, 0.009, 0.013) * (0.6 + 0.8 * clamp(world.y / 3200.0, 0.0, 1.0)), cavity);
        amb += vec3(0.002, 0.016, 0.026) * exp(-max(world.y, 0.0) / 45.0) * (0.6 - 0.4 * n.y);   // the water's own glow
        for (int i = 0; i < uBreaches; ++i) {
            vec3 to = uBreach[i].xyz * 4900.0 - world;
            float l2 = max(dot(to, to), 1.0), a = uBreach[i].w * 4900.0;
            amb += vec3(0.36, 0.41, 0.47) * max(dot(n, to / sqrt(l2)), 0.0) * min(a * a / l2 * 2.4, 0.65) * cavity;
        }
        sunC = vec3(1.55, 1.42, 1.18);
        sunK = sunLit(world + n * 2.0);
    }
    amb *= mix(vec3(1.0), vec3(0.14, 0.18, 0.34), uNight);   // (what the sky gives at night)
    sunC *= uLightCol;                                         // (the sun's, or the moon's, or none: the light that is up)
    vec3 c = albedo * (1.0 - 0.5 * metal) * (amb * 1.5 + sunC * sunK * max(dot(n, uSun), 0.0));
    float spec = mix(60.0, 6.0, rough);
    c += sunC * sunK * pow(max(dot(n, normalize(uSun + v)), 0.0), spec) * mix(0.25, 0.02, rough) * (0.4 + metal);
    // The tree's light.
    vec3 t = uTree - world;
    float td = length(t);
    c += albedo * vec3(0.20, 0.85, 0.75) * 1.1 / (1.0 + td * td / (60.0 * 60.0)) * max(dot(n, t / max(td, 0.1)), 0.12);
    // The headlights: two, low and wide of the eye, so that what stands out of a wall throws its own side into shade.
    if (uHeadOn > 0.0) {
        for (float side = -1.0; side <= 1.0; side += 2.0) {
            vec3 l = uHeadAt + uHeadSide * side * 3.0 - world;
            float d = length(l);
            l /= max(d, 0.1);
            float cone = smoothstep(0.76, 0.96, dot(-l, uHeadWay)) * 0.9 + 0.10 * smoothstep(0.2, 0.8, dot(-l, uHeadWay));
            float fall = cone / (1.0 + d * d / (80.0 * 80.0));
            float nl = max(dot(n, l), 0.0);
            vec3 lamp = vec3(1.0, 0.92, 0.78) * 1.25 * fall * uHeadOn;
            c += albedo * (1.0 - 0.5 * metal) * lamp * nl;
            float sp = pow(max(dot(n, normalize(l + v)), 0.0), mix(90.0, 8.0, rough));
            c += mix(vec3(1.0), albedo * 6.0, metal * 0.6) * lamp * sp * nl * (1.0 - rough) * 0.55;
        }
    }
    return c + glow;
}
// What the water takes and what the air adds, between it and the eye.
vec3 through(vec3 world, vec3 c) {
    vec3 w = world - uEye;
    float d = length(w), r = length(world);
    const float within = 0.0, deepK = 0.0;   // (the eye's place changes nothing: no mist, no darkening, the same air from the outside to the inside)
    if (world.y < 0.0) {
        float len = uEye.y > 0.0 ? d * (-world.y) / max(uEye.y - world.y, 0.5) : d;
        vec3 fog = (length(world.xz) > 4995.0 ? vec3(0.006, 0.075, 0.13) : vec3(0.002, 0.042, 0.058)) * (0.25 + 0.75 * exp(min(world.y, 0.0) / 260.0));
        c = mix(fog, c * exp(-len * vec3(0.016, 0.006, 0.004)), exp(-len / 120.0));
        if (uEye.y < 0.0) return c;
    }
    float reach = mix(34000.0, 19000.0, within);
    float t = exp(-d / reach);
    vec3 dark = mix(vec3(0.004, 0.008, 0.013), vec3(0.001, 0.003, 0.005), deepK);
    float shut = max(within, step(r, 4990.0));
    float inside = step(r, 4990.0);   // (only what is inside the shell is seen through the dark: the sea and the sky outside keep their own light, wherever the eye is, so that no region near the shell is blind)
    // (the sky is worked out only where some of it is seen: inside the ship none is, and it costs every pixel there its clouds)
    vec3 air = shut > 0.5 || within > 0.0 ? (inside >= 1.0 ? dark : mix(sky(normalize(vec3(w.x, max(w.y, 0.0) + 0.01 * d, w.z))), dark, inside)) : sky(normalize(vec3(w.x, max(w.y, 0.0) + 0.01 * d, w.z)));
    return mix(air, c, t);
}
void done(vec3 world, vec3 c) {
    if (uMirror > 0.5 && world.y < -0.5) discard;
    frag = vec4(uStudio > 0.5 ? c : through(world, c), 1.0);   // (the test scene: no water's fog, no ship's dark)
#ifndef FAR_DEPTH
    gl_FragDepth = log2(vLogz) * uFcoef;
#endif
}
)";

// ---- the boxes everything solid is made of ----
const char* kBoxVert = R"(
layout(location = 0) in vec3 aPos_;
layout(location = 1) in vec3 aNormal_;
layout(location = 2) in vec3 iAt;
layout(location = 3) in vec3 iX;
layout(location = 4) in vec3 iY;
layout(location = 5) in vec3 iZ;
layout(location = 6) in vec4 iColour;
layout(location = 7) in float iMat;
out vec3 vWorld; out vec3 vNormal; out vec3 vLocal; flat out vec3 vFace; flat out vec3 vSize; flat out vec3 vColour; flat out float vMat;
flat out vec3 vTan; flat out vec3 vBit;
#ifdef FAR_DEPTH
uniform float uMirror;
#endif
void main() {
    vec3 aPos = aPos_, aNormal = aNormal_;
#ifdef FAR_DEPTH
    // (far off, a box is drawn by the three faces it shows: those on the eye's side - the eye is the mirrored one in the lake's picture)
    vec3 e = uMirror > 0.5 ? vec3(uEye.x, -uEye.y, uEye.z) : uEye, to = e - iAt;
    vec3 side = vec3(dot(to, iX) < 0.0 ? -1.0 : 1.0, dot(to, iY) < 0.0 ? -1.0 : 1.0, dot(to, iZ) < 0.0 ? -1.0 : 1.0), axis = abs(aNormal_);
    aPos = aPos_ * (1.0 - axis) + aPos_ * axis * side;
    aNormal = aNormal_ * side;
#endif
    vec3 world = iAt + iX * aPos.x + iY * aPos.y + iZ * aPos.z;
    vSize = vec3(length(iX), length(iY), length(iZ));
    vNormal = normalize(iX * aNormal.x / max(vSize.x, 1e-3) + iY * aNormal.y / max(vSize.y, 1e-3) + iZ * aNormal.z / max(vSize.z, 1e-3));
    vec3 ex = iX / max(vSize.x, 1e-3), ey = iY / max(vSize.y, 1e-3), ez = iZ / max(vSize.z, 1e-3);
    vTan = abs(aNormal.x) > 0.5 ? ez : ex;
    vBit = abs(aNormal.y) > 0.5 ? ez : ey;
    vLocal = aPos * vSize; vFace = abs(aNormal); vColour = iColour.rgb; vMat = iMat; vWorld = world;
    place(world);
}
)";
// Only where it lies, for the depth first laid: the same corners as kBoxVert's, and nothing else of it.
const char* kBoxDepthVert = R"(
layout(location = 0) in vec3 aPos_;
layout(location = 1) in vec3 aNormal_;
layout(location = 2) in vec3 iAt;
layout(location = 3) in vec3 iX;
layout(location = 4) in vec3 iY;
layout(location = 5) in vec3 iZ;
uniform float uMirror;
void main() {
    vec3 aPos = aPos_;
    vec3 e = uMirror > 0.5 ? vec3(uEye.x, -uEye.y, uEye.z) : uEye, to = e - iAt;
    vec3 side = vec3(dot(to, iX) < 0.0 ? -1.0 : 1.0, dot(to, iY) < 0.0 ? -1.0 : 1.0, dot(to, iZ) < 0.0 ? -1.0 : 1.0), axis = abs(aNormal_);
    aPos = aPos_ * (1.0 - axis) + aPos_ * axis * side;
    vec3 world = iAt + iX * aPos.x + iY * aPos.y + iZ * aPos.z;
    place(world);
}
)";
const char* kBoxFrag = R"(
in vec3 vWorld; in vec3 vNormal; in vec3 vLocal; flat in vec3 vFace; flat in vec3 vSize; flat in vec3 vColour; flat in float vMat;
flat in vec3 vTan; flat in vec3 vBit;
// a line every `step` metres, `wide` metres broad, fading to nothing before it could crawl
float lines(float x, float step_, float wide, float fw) {
    float g = abs(fract(x / step_ + 0.5) - 0.5) * step_;
    return (1.0 - smoothstep(wide, wide + fw, g)) * clamp(step_ / (fw * 6.0) - 0.3, 0.0, 1.0);
}
// ---- the surface itself: how far it stands out, which way it leans, and what it is there ----
// (worked out once at the start into tiles that repeat: kSkinFrag. Reading them is cheap, and their smaller copies are smooth far off.)
uniform sampler2D uSkinMetal, uSkinMetalB, uSkinStone, uSkinStoneB;
struct Skin { float h, rust, paint, groove, spall; vec2 slope; };
uniform sampler2D uNoise;
// (fbm, read from its tile: the same stains for a fraction of the work)
float tfbm(vec2 p) { return texture(uNoise, p / 32.0).r; }
// an octave only while a pixel can hold it
float seenAt(float size, float fw) { return clamp(size / (fw * 2.5) - 0.4, 0.0, 1.0); }
Skin skinAt(vec2 p, bool metal, vec2 seed, vec2 dx, vec2 dy) {
    vec2 tile = metal ? vec2(36.8, 37.2) : vec2(40.0, 36.0), t = (p + seed * 13.0) / tile;
    vec4 a, b;
    if (metal) a = textureGrad(uSkinMetal, t, dx / tile, dy / tile), b = textureGrad(uSkinMetalB, t, dx / tile, dy / tile);
    else a = textureGrad(uSkinStone, t, dx / tile, dy / tile), b = textureGrad(uSkinStoneB, t, dx / tile, dy / tile);
    Skin s;
    s.h = a.r, s.slope = a.gb, s.groove = a.a, s.rust = b.r;
    s.paint = metal ? b.g : 0.0;
    s.spall = metal ? 0.0 : b.g;
    return s;
}
void main() {
    int mat = int(vMat + 0.5);
    vec3 n = normalize(vNormal), albedo = vColour, glow = vec3(0.0);
#ifdef CHEAP2
    done(vWorld, albedo * 0.2); return;
#endif
#ifdef CHEAP1
    done(vWorld, lightIt(vWorld, n, albedo, 0.8, 0.3, vec3(0.0))); return;
#endif
    // where on the face, in metres
    vec2 uv = vFace.x > 0.5 ? vLocal.zy : vFace.y > 0.5 ? vLocal.xz : vLocal.xy;
    vec2 half_ = 0.5 * (vFace.x > 0.5 ? vSize.zy : vFace.y > 0.5 ? vSize.xz : vSize.xy);
    float fw = max(length(fwidth(uv)), 0.012);
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    float rough = 0.8, metal = 0.3;
    vec2 seed = vSize.xz * 0.37 + vColour.rg * 91.0;
    if (mat == 4) {
        glow = albedo * 3.2;
        albedo = vec3(0.02);
    } else {
        bool steel = mat == 0 || mat == 1 || mat == 5 || mat == 6;
        vec2 p = uv;
        float deep = 0.0;
        if (fw < 0.3) {   // near enough for the surface to have depth (a pixel of more would not show it): looked at aslant, what stands out hides what lies behind
            vec3 v = normalize(uEye - vWorld);
            vec2 vt = vec2(dot(v, vTan), dot(v, vBit)) / max(abs(dot(v, n)), 0.25);
            p += vt * skinAt(p, steel, seed, dx, dy).h;
        }
        Skin s = skinAt(p, steel, seed, dx, dy);
        n = normalize(n - (vTan * s.slope.x + vBit * s.slope.y));
        deep = clamp(-s.h * 5.0, 0.0, 1.0);
        // (each detail only where a pixel can hold it; where it cannot, its average - and then it is not worked out at all)
        float kFine = clamp(1.5 / fw, 0.0, 1.0), kGrain = seenAt(0.09, fw), kStreak = clamp(0.8 / fw, 0.0, 1.0), kRun = clamp(4.0 / fw, 0.0, 1.0);
        float big = tfbm((uv + seed * 7.0) / 46.0), fine = kFine > 0.0 ? mix(0.5, tfbm((p + seed) / 3.0), kFine) : 0.5;
        float grain = kGrain > 0.0 ? mix(0.5, noise((p + seed) / 0.09), kGrain) : 0.5;
        float streak = kStreak > 0.0 ? mix(0.5, tfbm(vec2(p.x / 0.9 + seed.x, p.y / 16.0)), kStreak) : 0.5;
        float run = kRun > 0.0 ? mix(0.5, tfbm(vec2(uv.x / 6.0 + seed.x, uv.y / 80.0)), kRun) : 0.5;
        // rust: black-brown where old, orange where it is still working
        vec3 rust = mix(vec3(0.040, 0.017, 0.010), vec3(0.20, 0.072, 0.020), smoothstep(0.30, 0.72, fine));
        rust = mix(rust, vec3(0.42, 0.19, 0.045), smoothstep(0.66, 0.84, grain) * smoothstep(0.45, 0.65, fine));
        float rusted = mat == 0 ? 0.50 : mat == 1 ? 0.45 : mat == 5 ? 0.75 : 0.12;
        float old = smoothstep(0.66 - rusted * 0.35, 0.86 - rusted * 0.3, big * 0.72 + run * 0.28);
        if (steel) {
            vec3 bare = albedo * (0.55 + 0.5 * grain);
            vec3 coat = mix(vec3(0.085, 0.110, 0.105), albedo * 1.5, hash(seed)) * (0.75 + 0.5 * fine);
            albedo = mix(bare, coat, s.paint);
            float eaten = clamp(max(s.rust, old), 0.0, 1.0);
            albedo = mix(albedo, rust, eaten);
            albedo = mix(albedo, rust * 0.8, smoothstep(0.52, 0.72, streak) * 0.7 * (1.0 - s.paint * 0.4));   // runs below the joints
            metal = mix(0.75, 0.15, eaten) * (1.0 - s.paint * 0.6);
            rough = mix(mix(0.30, 0.55, grain), 0.88, eaten);
            if (s.paint > 0.5) rough = 0.45 + 0.25 * fine;
        } else {
            vec3 stone = albedo * (0.62 + 0.55 * fine + 0.30 * (grain - 0.5));
            stone *= 1.0 - 0.45 * smoothstep(0.50, 0.75, streak);      // damp running down it
            stone = mix(stone, vec3(0.05, 0.075, 0.035), smoothstep(0.62, 0.8, tfbm((uv + seed) / 9.0)) * 0.5);
            stone = mix(stone, stone * 0.55 + vec3(0.012, 0.006, 0.002), s.spall);
            albedo = mix(stone, rust, max(s.rust, old * 0.6));
            metal = 0.05;
            rough = 0.82;
        }
        albedo *= (1.0 - 0.55 * s.groove) * (1.0 - 0.45 * deep);
        float edge = min(half_.x - abs(uv.x), half_.y - abs(uv.y));
        albedo *= 1.0 - 0.45 * (1.0 - smoothstep(0.1, 0.1 + max(fw, 1.4), edge)) * clamp(8.0 / fw, 0.0, 1.0);
        if (fw < 0.2) albedo = mix(albedo, albedo + vec3(0.10, 0.08, 0.06), (1.0 - smoothstep(0.02, 0.02 + fw, abs(edge - 0.06))) * clamp(0.2 / fw, 0.0, 1.0) * step(0.55, noise(uv * 2.0)));   // worn bright on its arrises
        if (steel) {
            float seam = max(lines(uv.x + seed.x, 34.0 + 40.0 * fract(seed.x), 0.30, fw), lines(uv.y + seed.y, 26.0 + 50.0 * fract(seed.y), 0.30, fw));
            albedo *= 1.0 - 0.4 * seam;
        }
        if (mat == 0) {   // what the weather does takes no notice of where one plate ends
            float wide_ = tfbm(vec2(vWorld.x + vWorld.z * 0.7, vWorld.y * 1.6 + vWorld.z * 0.3) / 620.0);
            albedo = mix(albedo, rust * 0.8, smoothstep(0.52, 0.72, wide_));
            albedo *= 0.55 + 0.75 * smoothstep(0.22, 0.60, tfbm(vec2(vWorld.z - vWorld.x * 0.5, vWorld.y + vWorld.x * 0.4) / 340.0 + 4.0));
        }
        if (mat == 2 && vFace.y < 0.5 && min(half_.x, half_.y) > 6.0 && min(vSize.x, vSize.z) > 8.0) {   // rows of window holes
            vec2 cell = vec2(uv.x / 5.0, uv.y / 4.5), f = abs(fract(cell) - 0.5);
            vec2 w = fwidth(cell);
            float hole = (1.0 - smoothstep(0.30 - w.x, 0.30 + w.x, f.x)) * (1.0 - smoothstep(0.26 - w.y, 0.26 + w.y, f.y));
            hole *= 0.55 + 0.45 * step(0.18, hash(floor(cell) + seed));
            hole = mix(0.30, hole, clamp(1.6 - max(w.x, w.y) * 3.0, 0.0, 1.0)) * step(1.5, edge);
            albedo *= 1.0 - 0.90 * hole;
        }
        // wet where the lake reaches it, and white where its waves strike
        float rr = length(vWorld);
        if (rr < 4996.0 && rr > 4000.0 && vWorld.y < 60.0 && vWorld.y > -4.0) {
            vec2 sl;
            float wave = lakeWave(vWorld.xz, sl);
            float climb = 1.2 + uStir * uStir * (8.0 + 26.0 * pow(noise(vec2(atan(vWorld.x, vWorld.z) * 140.0, uTime * 0.7)), 2.0)) + max(wave, 0.0) * 3.0;
            float wet = 1.0 - smoothstep(climb, climb + 4.0, vWorld.y);
            albedo *= 1.0 - 0.45 * wet;
            rough = mix(rough, 0.18, wet);
            float froth = smoothstep(climb, climb * 0.35, vWorld.y) * smoothstep(0.40, 0.72, tfbm(vec2(uv.x / 3.0, vWorld.y / 2.0 + uTime * 1.3))) * clamp(uStir * 1.3 + wave / 3.0, 0.0, 1.0);
            albedo = mix(albedo, vec3(0.55, 0.68, 0.74), froth);
            glow += vec3(0.004, 0.05, 0.08) * froth;
        }
        // the sea on the armour: crust under it, and the white it throws up it
        if (vWorld.y < 45.0 && length(vWorld) > 4940.0) {
            float phi = atan(vWorld.x, vWorld.z) * 5000.0;
            float up = 7.0 + 9.0 * noise(vec2(phi / 90.0 - uTime * 0.55, uTime * 0.21)) + 14.0 * pow(noise(vec2(phi / 33.0 + uTime * 0.8, 3.0)), 4.0);
            float crust = smoothstep(14.0, -6.0, vWorld.y) * smoothstep(0.35, 0.65, tfbm(vec2(phi / 13.0, vWorld.y / 9.0)));
            albedo = mix(albedo, vec3(0.03, 0.16, 0.13), crust * 0.85);
            if (length(vWorld) > 4994.0) {
                albedo *= mix(1.0, 0.55, smoothstep(up + 14.0, up, vWorld.y));
                float lace = tfbm(vec2(phi / 7.0, vWorld.y / 3.5 + uTime * 0.9));
                float froth = smoothstep(up, up - 9.0, vWorld.y) * smoothstep(-9.0, -1.0, vWorld.y) * smoothstep(0.42, 0.70, lace);
                albedo = mix(albedo, vec3(0.55, 0.70, 0.78), froth);
                glow += vec3(0.01, 0.20, 0.34) * (froth * 0.8 + exp(-abs(vWorld.y) / 7.0) * 0.35);
                // water running back off the ledges
                float run = smoothstep(0.62, 0.86, noise(vec2(phi / 4.0, (vWorld.y + uTime * 11.0) / 17.0))) * smoothstep(up + 22.0, up, vWorld.y) * step(0.0, vWorld.y);
                albedo = mix(albedo, vec3(0.4, 0.56, 0.66), run * 0.7);
            }
        }
        if (vWorld.y < 0.0) glow += vec3(0.004, 0.035, 0.055) * exp(vWorld.y / 70.0);
    }
    done(vWorld, lightIt(vWorld, n, albedo, rough, metal, glow));
}
)";

// ---- the island, its tree, its grass, what flies round it ----
const char* kFloraVert = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec2 aKind;   // what it is; how far the wind has it
out vec3 vWorld; out vec3 vNormal; out vec2 vUV; flat out int vKind; out float vSway; out vec3 vAtHome;
uniform mat4 uIsland;
void main() {
    vec3 p = aPos;
    float wind = aKind.y * (1.0 + 5.0 * uDisturb);
    p.x += wind * (0.35 * sin(uTime * 1.3 + p.x * 0.21 + p.z * 0.13) + 0.15 * sin(uTime * 2.9 + p.y * 0.7));
    p.z += wind * 0.30 * sin(uTime * 1.1 + p.z * 0.23 + p.x * 0.11);
    vAtHome = p; vWorld = (uIsland * vec4(p, 1.0)).xyz; vNormal = mat3(uIsland) * aNormal; vUV = aUV; vKind = int(aKind.x + 0.5); vSway = aKind.y;
    place(vWorld);
}
)";
const char* kFloraFrag = R"(
in vec3 vWorld; in vec3 vNormal; in vec2 vUV; flat in int vKind; in float vSway; in vec3 vAtHome;
const vec3 BLUE = vec3(0.02, 0.30, 1.0), LIME = vec3(0.30, 0.95, 0.08), CYAN = vec3(0.05, 0.85, 0.80);
void main() {
    vec3 albedo, glow = vec3(0.0), n = normalize(vNormal);
    float near_ = 1.0 / (1.0 + dot(vAtHome.xz, vAtHome.xz) / 1400.0);
    float pulse = 1.0 + 0.07 * sin(uTime * 0.8 + vWorld.x * 0.07 + vAtHome.y * 0.11);
    if (vKind == 0) {            // ground: soil, and moss over it
        float moss = smoothstep(0.35, 0.65, fbm(vAtHome.xz / 4.0)) * smoothstep(0.3, 1.6, vAtHome.y);
        albedo = mix(vec3(0.030, 0.024, 0.016), vec3(0.018, 0.085, 0.022), moss) * (0.7 + 0.6 * fbm(vAtHome.xz * 1.7));
        glow = CYAN * moss * 0.012 * (0.4 + 2.0 * near_);
    } else if (vKind == 6) {     // rock
        albedo = vec3(0.028, 0.032, 0.034) * (0.6 + 0.8 * fbm(vAtHome.xz / 3.0 + vAtHome.y));
    } else if (vKind == 1) {     // bark; the fine branches give a pale light
        float grain = fbm(vec2(vUV.x * 26.0, vUV.y * 2.2));
        albedo = vec3(0.14, 0.10, 0.07) * (0.45 + 1.1 * grain);
        float fine = smoothstep(0.15, 0.9, vSway);
        glow = vec3(0.62, 0.80, 0.90) * fine * 1.5 * pulse + mix(BLUE, LIME, 0.5) * 0.02 * (1.0 + grain);
    } else if (vKind == 2) {     // a leaf
        vec2 q = vUV * 2.0 - 1.0;
        if (abs(q.x) > (1.0 - q.y * q.y) * (0.75 - 0.18 * q.y)) discard;
        float mixer = smoothstep(0.35, 0.65, noise(vAtHome.xz / 7.0 + vAtHome.y / 5.0));
        vec3 c = mix(BLUE, LIME, mixer);
        float vein = 1.0 - smoothstep(0.0, 0.14, abs(q.x));
        albedo = c * 0.22 + 0.03;
        glow = c * (0.30 + 0.30 * vein + 0.22 * hash(floor(vAtHome.xz * 1.3))) * pulse;
    } else if (vKind == 3 || vKind == 4) {   // grass, fern
        float up = vUV.y;
        albedo = vec3(0.025, 0.12, 0.05) * (0.6 + up);
        glow = mix(CYAN, LIME, smoothstep(0.3, 0.7, noise(vAtHome.xz / 6.0))) * up * up * (0.05 + 0.34 * near_) * pulse;
        glow += BLUE * (1.0 - up) * 0.015;
    } else {                     // a butterfly's wing
        vec2 q = vUV - 0.5;
        if (length(q * vec2(1.0, 1.35)) > 0.5) discard;
        albedo = mix(vec3(0.02), vec3(0.7, 0.45, 0.1), smoothstep(0.34, 0.18, length(q)));
        glow = mix(vec3(0.1, 0.6, 1.0), vec3(0.8, 0.9, 0.2), step(0.5, hash(vec2(vSway, 3.0)))) * 0.8 * smoothstep(0.38, 0.2, length(q));
    }
    done(vWorld, lightIt(vWorld, n, albedo, 0.8, 0.0, glow));
}
)";

// ---- the water: the sea outside, the lake within ----
const char* kWaterVert = R"(
layout(location = 0) in vec2 aAt;
out vec3 vWorld; out vec2 vSlope; out float vCrest;
// One octave of a storm sea: a smooth noise, stretched along the crest, moving with the wind. Noise does not repeat, and so the sea does not either.
float seaOctave(vec2 p, float len, float turn, float seed) {
    const vec2 wind = vec2(0.8, 0.6);
    float c = cos(turn), s = sin(turn);
    vec2 d = vec2(c * wind.x - s * wind.y, s * wind.x + c * wind.y), n = vec2(-d.y, d.x);
    float speed = sqrt(9.81 * len / 6.2832);   // (the speed of a wave of that length)
    vec2 q = vec2(dot(p, d) / len - uTime * speed / len, dot(p, n) / (2.4 * len)) + seed * 17.3;
    return noise(q) * 1.5 - 0.75;
}
float swell(vec2 p0, out vec2 slope) {
    vec2 p = p0 + 90.0 * (vec2(noise(p0 / 610.0), noise(p0 / 610.0 + 9.1)) - 0.5);
    const float lens[7] = float[7](430.0, 250.0, 145.0, 86.0, 52.0, 31.0, 19.0), amps[7] = float[7](30.0, 21.0, 13.0, 7.5, 4.2, 2.2, 1.1), turns[7] = float[7](0.0, -0.33, 0.41, -0.5, 0.25, -0.21, 0.55);
    float h = 0.0, spacing = length(p0 - uEye.xz) * 0.022 + 1.0;   // (the mesh is no finer than this: waves shorter than a few of them are left to the fragments)
    slope = vec2(0.0);
    for (int i = 0; i < 7; ++i) {
        if (lens[i] < 3.0 * spacing) break;
        float e = 0.06 * lens[i], fi = float(i);
        float a = seaOctave(p, lens[i], turns[i], fi);
        slope += amps[i] * vec2(seaOctave(p + vec2(e, 0.0), lens[i], turns[i], fi) - a, seaOctave(p + vec2(0.0, e), lens[i], turns[i], fi) - a) / e;
        h += amps[i] * a;
    }
    return h;
}
void main() {
    vec2 p = aAt + uEye.xz;
    float r = length(p), out_ = smoothstep(4993.0, 4997.0, r), far_ = 1.0 - smoothstep(1500.0, 5500.0, length(aAt));
    vec2 slope = vec2(0.0);
    float h = 0.0;
    if (out_ > 0.0) {
        float against = 1.0 + 0.45 * exp(-max(r - 5000.0, 0.0) / 55.0);
        float calmK = mix(1.0, 0.10, uNight);   // (at night the sea outside is calm)
        h = swell(p, slope) * out_ * far_ * against * calmK;
        slope *= out_ * far_ * against * calmK;
    }
    if (out_ < 1.0) {   // the lake: the rings, and the chop its thrashing leaves
        vec2 ring;
        float near_ = 1.0 - smoothstep(4000.0, 9000.0, length(aAt));
        h += lakeWave(p, ring) * (1.0 - out_) * near_;
        float chop = uStir * uStir * (1.0 - out_) * (1.0 - smoothstep(1500.0, 4800.0, length(aAt)));
        vec3 w[3] = vec3[3](vec3(0.83, 0.55, 47.0), vec3(-0.60, 0.80, 71.0), vec3(0.20, -0.98, 113.0));
        for (int i = 0; i < 3; ++i) {
            float k = 6.2832 / w[i].z, a = dot(p, w[i].xy) * k - uTime * sqrt(9.81 * k) + 2.0 * noise(p / 160.0), amp = 0.9 + 0.55 * float(i);
            h += chop * amp * sin(a);
            slope += chop * amp * k * cos(a) * w[i].xy;
        }
    }
    vCrest = h;
    for (int i = 0; i < 8; ++i) {
        if (uHit[i].w <= 0.0) continue;
        float d = distance(p, uHit[i].xy), R = uHit[i].z;
        h += uHit[i].w * (7.0 * exp(-pow((d - R * 1.25) / (R * 0.45), 2.0)) + 4.0 * sin(d * 0.09 - uTime * 7.0) * exp(-d / 260.0) * smoothstep(R, R * 1.8, d));
    }
    if (uDisturb > 0.0 && r < 900.0) h += uDisturb * (2.2 * sin(length(p) * 0.085 - uTime * 4.5) + 1.3 * sin(dot(p, vec2(0.11, 0.07)) - uTime * 6.0)) * exp(-r / 420.0) * smoothstep(70.0, 130.0, r);
    vSlope = slope;
    vWorld = vec3(p.x, h, p.y);
    place(vWorld);
}
)";
const char* kWaterFrag = R"(
in vec3 vWorld; in vec2 vSlope; in float vCrest;
uniform sampler2D uRefl;
uniform float uReflect, uGrain;
uniform vec2 uScreen;
// small waves crossing: each octave gone before it is finer than the pixels
vec2 ripples(vec2 q, float px, float wave, float speed, int n) {
    vec2 g = vec2(0.0), dir = vec2(0.8, 0.6);
    for (int i = 0; i < n; ++i) {
        float w = clamp(wave / (px * 3.5) - 0.6, 0.0, 1.0);
        if (w > 0.0) {
            vec2 s = vec2(dot(q, dir), dot(q, vec2(-dir.y, dir.x)) * 0.6) / wave - vec2(uTime * speed * sqrt(wave) / wave, 0.0) + float(i) * 7.1;
            float a = noise(s), bx = noise(s + vec2(0.12, 0.0)), by = noise(s + vec2(0.0, 0.12));
            g += (dir * (bx - a) + vec2(-dir.y, dir.x) * (by - a) * 0.6) / 0.12 * w;
        }
        dir = vec2(0.45 * dir.x - 0.89 * dir.y, 0.89 * dir.x + 0.45 * dir.y);
        wave *= 0.58;
    }
    return g;
}
void main() {
    vec3 v = normalize(uEye - vWorld);
    vec2 q = vWorld.xz;
    float d = length(uEye - vWorld), px = d * uGrain / max(abs(v.y), 0.06), r = length(q);
    bool under = uEye.y < vWorld.y - 0.5, outer = r > 4995.0;
    if (outer && length(uEye) < 4390.0) discard;   // (the sea outside is hidden only from deep inside, further than 600 m from the shell: near the shell it is always drawn)
    float hit = 0.0, ring = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (uHit[i].w <= 0.0) continue;
        float m = distance(q, uHit[i].xy), R = uHit[i].z;
        hit += uHit[i].w * exp(-pow(max(m - R, 0.0) / (R * 1.3), 1.4));
    }
    vec3 c;
    float a, foam = 0.0;
    if (outer) {
        vec2 g = vSlope + ripples(q, px, 26.0, 1.6, 5) * 0.11 * mix(1.0, 0.12, uNight);
        vec3 n = normalize(vec3(-g.x, 1.0, -g.y));
        float f = 0.02 + 0.98 * pow(1.0 - clamp(dot(n, v), 0.08, 1.0), 5.0), from = r - 5000.0;
        float lit = fbm(q / 640.0);
        vec3 deep = vec3(0.003, 0.009, 0.012) + vec3(0.002, 0.020, 0.026) * smoothstep(0.45, 0.85, lit) + vec3(0.006, 0.030, 0.036) * smoothstep(1.0, 16.0, vCrest) * 0.6;
        vec3 rf = reflect(-v, n);
        c = mix(deep, sky(vec3(rf.x, abs(rf.y), rf.z)), f);
        // white water: thick against the hull, drawn out into lace away from it, and on the crests
        vec2 drift = q - normalize(q) * uTime * 2.6;
        vec2 wind = vec2(0.8, 0.6), across = vec2(-0.6, 0.8), dq = vec2(dot(drift, wind) / 70.0, dot(drift, across) / 26.0);   // (streaked downwind)
        float lace = fbm(dq + 2.5 * noise(q / 190.0)) * 0.7 + 0.3 * mix(0.5, fbm(vec2(dot(drift, wind) / 14.0, dot(drift, across) / 7.0)), clamp(6.0 / (px * 2.0), 0.0, 1.0));
        float thick = exp(-max(from, 0.0) / 85.0) * (0.8 + 0.4 * noise(vec2(atan(q.x, q.y) * 70.0, uTime * 0.35)));
        foam = smoothstep(0.78 - 0.50 * thick, 0.98 - 0.42 * thick, lace) * smoothstep(0.03, 0.25, thick);
        foam += smoothstep(3.5, 10.0, vCrest) * smoothstep(0.52, 0.80, lace) * 0.9;
        foam += smoothstep(0.62, 0.80, lace) * smoothstep(0.0, 6.0, vCrest) * 0.35;   // (spindrift, streaked down the wind)
        c += vec3(0.006, 0.050, 0.075) * thick * (1.0 - 0.85 * uNight);
        c = mix(c, vec3(0.30, 0.37, 0.40) * (1.0 - 0.85 * uNight), min(foam, 0.9) * (1.0 - 0.93 * uNight));
        a = under ? 0.55 : mix(0.995, 1.0, f);
    } else {
        float ri = distance(q, uIsle.xz), up_ = step(-30.0, uIsle.y);
        float calm = 0.15 + 0.55 * uDisturb * exp(-ri / 500.0) + 0.30 * uStir + 0.5 * hit;
        vec2 ring;
        float wave = lakeWave(q, ring);
        vec2 g = ripples(q, min(px, 0.9), 17.0, 0.75 + uStir, 6) * calm   // (the pool's own swell is never lost to height: only the fine ripples are left to the distance)
        + 0.0 + ripples(q + 31.0, px, 1.9, 0.5, 4) * (0.22 + 0.1 * uStir) + vSlope + ring;
        g += vec2(sin(dot(q, vec2(0.021, 0.013)) - uTime * 0.42), sin(dot(q, vec2(-0.017, 0.024)) - uTime * 0.37)) * 0.008;
        float wakeFoam = 0.0, wakeHalo = 0.0;
        // The duck's wake: each point it passed sends a ring out, slower than the duck is fast, and the rings together are the V behind it, with
        // the ripples that stay in the middle.
        for (int i = 0; i < 96; ++i) {
            if (uWake[i].w <= 0.0) continue;
            float age = uTime - uWake[i].z;
            if (age < 0.0 || age > 14.0) continue;
            vec2 to = q - uWake[i].xy;
            float R = max(0.33 * uWake[i].w, 0.10) * age + 0.06, wd = 0.42 + 0.10 * R;
            float d = length(to);
            // Fast (the boost), it is a speedboat's wake in its shape, but at the duck's size - twelve centimetres across, twenty long - so every width in it is that small: a dense white churn behind the stern that widens and
            // thins, the two thin white arms of the V where the rings the points send out pile up (each ring touches the V at 70.7 degrees from the way the boat goes:
            // they spread at a third of its speed), white water between them, and round all of it the pale turquoise of water full of bubbles. Foam is lumpy at
            // every scale, and thins into lace as it ages. How much there is grows with the speed alone, so speeding up grows it gradually and slowing thins it away.
            float fast = smoothstep(15.0, 36.0, uWake[i].w);
            // (nothing of it reaches further than its arms, its churn or its halo: past that, this point costs nothing - the whole lake is not to work for it)
            float lenAB = length(uWakeB[i].xy - uWake[i].xy);
            if (fast > 0.0 && d > 1.15 * (R + 0.33 * lenAB) + lenAB + 1.2 + 6.0 * (0.9 + 0.3 * age)) fast = 0.0;
            if (fast > 0.0) {
                vec2 A = uWake[i].xy, B = uWakeB[i].xy, ab = B - A;
                float len = length(ab);
                vec2 fw = len > 1e-3 ? -ab / len : vec2(0.0, 1.0), rt = vec2(-fw.y, fw.x);
                float tt = clamp(dot(q - A, ab) / max(dot(ab, ab), 1e-4), 0.0, 1.0);
                float ds = length(q - A - ab * tt);
                float behind = smoothstep(0.4, -0.6, dot(q - A, fw));   // (nothing ahead of the stern)
                float spread = 0.12 + 0.05 * age;   // (the duck: twelve centimetres across; the churn it leaves is that wide and spreads slowly - not a boat's)
                float coreD = behind * fast * exp(-age / 5.0) * exp(-ds * ds / (spread * spread));
                float haloD = behind * fast * exp(-age / 7.0) * exp(-ds * ds / (4.0 * spread * spread));
                float wi = 0.20 + 0.035 * R;   // (the white water between the arms: a narrow strip along the track, not the whole V)
                float innerD = 0.75 * behind * fast * exp(-age / 3.0) * exp(-ds * ds / (wi * wi));
                float dt2 = len / max(uWake[i].w, 1.0), Rb = 0.33 * uWake[i].w * (age + dt2) + 0.06;
                float arms = 0.0, armsW = 0.0;
                for (int sd = 0; sd < 2; ++sd) {
                    vec2 side = rt * (sd == 0 ? 0.943 : -0.943) + fw * 0.33;
                    vec2 Ta = A + side * R, Tb = B + side * Rb, tb = Tb - Ta;
                    float t2 = clamp(dot(q - Ta, tb) / max(dot(tb, tb), 1e-4), 0.0, 1.0);
                    float sg = 0.10 + 0.012 * R, da = length(q - Ta - tb * t2) + (noise(q * 1.6 + float(sd) * 9.0) - 0.5) * sg * 1.4;
                    arms = max(arms, exp(-da * da / (sg * sg)));
                    armsW = max(armsW, exp(-da * da / (6.0 * sg * sg)));
                }
                float armD = 1.3 * behind * fast * arms * exp(-age / 5.0), armH = behind * fast * armsW * exp(-age / 6.0);
                // lumpy at every scale; the finer scales are left out where a pixel is larger than they are (the far is smooth, not noise)
                float f1 = clamp(0.5 / (px * 4.0), 0.0, 1.0), f2 = clamp(0.5 / (px * 11.0), 0.0, 1.0), f3 = clamp(0.5 / (px * 28.0), 0.0, 1.0);
                vec2 qw = q + (vec2(noise(q * 1.7), noise(q * 1.7 + 7.3)) - 0.5) * 0.9;
                float lace = 0.38 * noise(qw * 1.3) + 0.28 * mix(0.5, noise(qw * 4.0 + age * 0.2), f1) + 0.20 * mix(0.5, noise(qw * 11.0), f2) + 0.14 * mix(0.5, noise(qw * 28.0), f3);
                float dens = max(coreD, innerD);
                // (foam thins with age by its density alone, the lumps only making it lighter or heavier: a threshold on the lumps broke the old part of the wake into dashes while the part near the duck stayed whole)
                float foamC = clamp(dens * 1.5 * (0.55 + 0.9 * lace), 0.0, 1.0);
                float foamA = clamp(armD * (0.55 + 0.9 * lace), 0.0, 1.0);
                wakeFoam = max(wakeFoam, max(foamC, foamA));
                wakeHalo = max(wakeHalo, max(smoothstep(0.02, 0.5, haloD), smoothstep(0.02, 0.5, armH)) * (0.35 + 0.65 * lace));   // (patchy, not an even glow)
                g += (vec2(noise(q * 3.0 + float(i)), noise(q * 3.0 - float(i))) - 0.5) * (coreD + innerD * 0.5) * 0.16;   // (the water is torn up where it is churned)
            }
            if (d > R + 3.0 * wd + 0.6) continue;
            float u = (d - R) / wd, amp = clamp(uWake[i].w / 6.0, 0.15, 1.0) * exp(-age / 5.0) / (1.0 + 0.5 * R);
            amp *= min(1.0, 0.25 / max(px, 0.02) * wd);   // (thin lines are lost as they get far: no shimmer)
            g += (to / max(d, 0.01)) * amp * 1.5 * u * exp(-u * u);
            float mid = exp(-age / 3.0) * exp(-d * d / (0.25 + 0.15 * age));
            g += (vec2(noise(q * 9.0 + float(i)), noise(q * 9.0 - float(i))) - 0.5) * mid * 0.10 * clamp(uWake[i].w / 6.0, 0.1, 1.0) * 0.35;
        }
        if (uDisturb > 0.0) g += normalize(q - uIsle.xz + 0.01) * uDisturb * 0.18 * cos(ri * 0.085 - uTime * 4.5) * exp(-ri / 420.0) * clamp(20.0 / px, 0.0, 1.0);
        vec3 n = normalize(vec3(-g.x, 1.0, -g.y));
        float f = 0.05 + 0.95 * pow(1.0 - clamp(dot(n, v), 0.05, 1.0), 4.0);
        float patches = fbm(q / 310.0 + uTime * 0.006), green = smoothstep(0.55, 0.8, fbm(q / 190.0 - uTime * 0.008));
        vec3 body = vec3(0.0006, 0.007, 0.011) + mix(vec3(0.0, 0.040, 0.085), vec3(0.018, 0.060, 0.010), green) * smoothstep(0.55, 0.85, patches) * 0.6;
        float lit = sunLit(vec3(q.x, 1.0, q.y));
        body += vec3(0.004, 0.026, 0.050) * (0.30 + lit);
        body += vec3(0.015, 0.11, 0.09) * up_ * exp(-ri / 130.0) * (0.75 + 0.25 * sin(ri * 0.16 - uTime * 0.9));
        vec3 rf = reflect(-v, n);
        vec3 seen = uReflect > 0.5 ? texture(uRefl, clamp(gl_FragCoord.xy / uScreen + vec2(n.x, n.z) * 0.055, 0.002, 0.998)).rgb : vec3(0.05, 0.065, 0.08) * (0.4 + rf.y);
        c = mix(body, seen * vec3(0.90, 1.02, 1.08), f);
        float shade = 0.0;
        for (int i = 0; i < 16; ++i) {
            if (uShade[i].w <= 0.0) continue;
            vec2 off = q - uShade[i].xy + g * 90.0;
            shade = max(shade, uShade[i].w * (1.0 - smoothstep(uShade[i].z * 0.5, uShade[i].z * 1.7, length(off))));
        }
        c *= 1.0 - 0.82 * shade;
        // the light off the ripples: every face that catches a hole's brightness
        vec3 h = normalize(uSun + v);
        float spark = pow(max(dot(n, h), 0.0), mix(900.0, 120.0, clamp(px / 4.0, 0.0, 1.0)));
        c += vec3(1.3, 1.15, 0.9) * spark * lit * 2.6;
        float shim = pow(clamp(1.0 - abs(noise(q / 5.3 + g * 6.0 + uTime * 0.11) - noise(q / 4.1 - uTime * 0.09)) * 3.0, 0.0, 1.0), 6.0) * clamp(5.0 / (px * 2.0) - 0.4, 0.0, 1.0);
        c += mix(vec3(0.02, 0.18, 0.28), vec3(0.20, 0.34, 0.03), green) * shim * (0.002 + 0.012 * lit + 0.03 * up_ * exp(-ri / 220.0));
        // occasional froth round what stands in it, and round the worm
        float edge_ = smoothstep(4300.0, 4470.0, r) * smoothstep(0.62, 0.82, fbm(q / 14.0 + uTime * 0.05));
        // the waves breaking: along their crests, and in a broad band where they meet the walls
        float lace = fbm(q / 23.0 + uTime * 0.11) * 0.6 + 0.4 * fbm(q / 7.0 - uTime * 0.3);
        float wall = smoothstep(4486.0 - 50.0 - 220.0 * uStir, 4470.0, r) * clamp(uStir * 1.1 + abs(wave) / 4.0, 0.0, 1.0);
        float white = max(wall, clamp((wave - 2.0) / 4.0, 0.0, 1.0));
        white = max(white, uStir * uStir * 0.75 * smoothstep(0.55, 0.85, fbm(q / 130.0 + uTime * 0.03)));
        foam = max(edge_ * 0.55, smoothstep(0.95 - 0.65 * white, 1.10 - 0.55 * white, lace) * smoothstep(0.02, 0.2, white));
        c = mix(c, vec3(0.14, 0.22, 0.27), foam);
        c = mix(c, vec3(0.03, 0.22, 0.28) * (0.45 + 0.55 * lit) + vec3(0.0, 0.04, 0.05), wakeHalo * 0.40 * (1.0 - wakeFoam));   // (water full of bubbles: pale turquoise)
        c = mix(c, mix(vec3(0.50, 0.64, 0.68), vec3(0.94, 0.98, 0.99), smoothstep(0.35, 1.0, wakeFoam)) * (0.55 + 0.45 * lit), clamp(wakeFoam * 1.15, 0.0, 0.97));   // (the motor boat's trail: white, in the sun)
        a = under ? 0.5 : mix(0.985, 0.998, f);   // (the lake is kilometres deep: what lies below it is not to be seen)
    }
    if (hit > 0.01) {
        float lace = fbm(q / 9.0 - uTime * 0.6) * 0.6 + 0.4 * fbm(q / 31.0 + uTime * 0.2);
        float w = smoothstep(0.80 - 0.55 * hit, 1.0 - 0.45 * hit, lace);
        c = mix(c, vec3(0.42, 0.60, 0.70), min(w, 0.95)) + vec3(0.01, 0.20, 0.32) * hit;
        a = max(a, w);
    }
    if (under) c = vec3(0.004, 0.07, 0.10) + vec3(0.02, 0.10, 0.12) * pow(clamp(-v.y, 0.0, 1.0), 2.0);
    frag = vec4(through(vWorld, c), a);
    gl_FragDepth = log2(vLogz) * uFcoef;
}
)";

// ---- spray ----
const char* kSprayVert = R"(
layout(location = 0) in vec4 aAt;    // where, how big
layout(location = 1) in vec2 aOwn;   // how strong, its number
uniform vec3 uRight, uUp;
out vec2 vAt; out float vAlpha, vOwn; out vec3 vWorld;
void main() {
    int k = gl_VertexID;
    vec2 q = vec2(k == 1 || k == 3 ? 1.0 : -1.0, k >= 2 ? 1.0 : -1.0);
    vAt = q; vAlpha = aOwn.x; vOwn = aOwn.y;
    vWorld = aAt.xyz + (uRight * q.x + uUp * q.y) * aAt.w;
    place(vWorld);
}
)";
const char* kSprayFrag = R"(
in vec2 vAt; in float vAlpha, vOwn; in vec3 vWorld;
void main() {
    float a = (1.0 - smoothstep(0.2, 1.0, length(vAt) + 0.6 * (fbm(vAt * 2.3 + vOwn * 90.0) - 0.5))) * vAlpha * smoothstep(0.2, 0.7, fbm(vAt * 4.0 + vOwn * 310.0)) * 1.4;
    a *= smoothstep(-4.0, 8.0, vWorld.y) * smoothstep(5.0, 45.0, length(vWorld - uEye));   // (what is at the eye is never a white-out)
    if (a < 0.004) discard;
    vec3 c = vec3(0.20, 0.28, 0.34) * (0.6 + 0.8 * sunLit(vWorld)) + vec3(0.02, 0.20, 0.34) * exp(-max(vWorld.y, 0.0) / 60.0);
    frag = vec4(through(vWorld, c), min(a, 0.9));
    gl_FragDepth = log2(vLogz) * uFcoef;
}
)";

// ---- steam on the lake, as over hot springs: clumps in the cells round the eye, thick near the island, lit where the light comes through ----
const char* kSteamVert = R"(
uniform vec3 uRight;
out vec2 vAt; out float vOwn, vThick; out vec3 vWorld;
void main() {
    int k = gl_VertexID, id = gl_InstanceID;
    const float cell = 110.0;
    vec2 g = vec2(float(id % 28) - 14.0, float(id / 28) - 14.0), c = floor(uEye.xz / cell) + g;
    float h1 = hash(c), h2 = hash(c + 7.3), h3 = hash(c + 13.1);
    vec2 at = (c + vec2(h1, h2)) * cell;
    float r = length(at);
    // patches: where the lake breathes out. More round the island, none against the walls
    float field = noise(c * 0.17 + 11.0 + uTime * 0.004) * 0.75 + 0.22 * exp(-r / 900.0);
    vThick = smoothstep(0.58, 0.86, field) * (1.0 - smoothstep(4150.0, 4380.0, r));
    float wide = 38.0 + 56.0 * h2, tall = 15.0 + 24.0 * h3;
    at += vec2(sin(uTime * 0.045 + h1 * 6.28), cos(uTime * 0.037 + h2 * 6.28)) * 34.0;
    vec2 q = vec2(k == 1 || k == 3 ? 1.0 : -1.0, k >= 2 ? 1.0 : -1.0);
    vAt = q; vOwn = h3;
    float y0 = 4.0 + 9.0 * h3 + 3.0 * sin(uTime * 0.08 + h1 * 6.28);
    vWorld = vec3(at.x, y0 + tall * q.y, at.y) + uRight * (q.x * wide);
    if (vThick <= 0.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); vLogz = 1.0; return; }
    place(vWorld);
}
)";
const char* kSteamFrag = R"(
in vec2 vAt; in float vOwn, vThick; in vec3 vWorld;
void main() {
    float n = fbm(vAt * 2.4 + vOwn * 90.0 + vec2(uTime * 0.012, 0.0));
    float body = (1.0 - smoothstep(0.0, 1.0, length(vAt) + 0.9 * (n - 0.5))) * (0.25 + 0.75 * n);
    float d = length(vWorld - uEye);
    float a = body * vThick * 0.24 * smoothstep(6.0, 70.0, d) * smoothstep(0.0, 5.0, vWorld.y);
    if (a < 0.003) discard;
    vec3 c = vec3(0.030, 0.042, 0.052) + vec3(0.95, 0.90, 0.80) * sunLit(vWorld) * 0.50 + vec3(0.0, 0.05, 0.075) * exp(-max(vWorld.y, 0.0) / 22.0);
    if (uHeadOn > 0.0) {
        vec3 l = vWorld - uHeadAt;
        float m = length(l);
        c += vec3(1.0, 0.93, 0.80) * pow(max(dot(l / max(m, 0.1), uHeadWay), 0.0), 24.0) / (1.0 + m * m / 6400.0) * 0.9;
    }
    frag = vec4(through(vWorld, c), min(a, 0.55));
    gl_FragDepth = log2(vLogz) * uFcoef;
}
)";

// ---- the worm: its own skin (worm_skin.glsl goes in front), scaled down to fit the lake ----
const char* kWormVert = R"(
layout(location = 0) in vec3 aAt;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aKind;
uniform float uScale;
out vec3 vWorld; out vec3 vNormal; out vec3 vRight; out vec3 vBack; out vec2 vUV; out vec2 vDeep; out float vWet;
flat out int vPart;
void main() {
    vec3 world;
    wormPlace(aAt, aNormal, int(aKind.y + 0.5), world, vNormal, vRight, vBack, vWet);
    vWorld = world * uScale;
    vWet = wormWater(vWet);
    vUV = aUV; vDeep = aKind.zw / 255.0; vPart = int(aKind.x + 0.5);
    place(vWorld);
}
)";
const char* kWormFrag = R"(
in vec3 vWorld; in vec3 vNormal; in vec3 vRight; in vec3 vBack; in vec2 vUV; in vec2 vDeep; in float vWet;
flat in int vPart;
uniform float uScale, uReveal;
void main() {
    if (uStudio > 1.5) {   // (the test for what stands out of the water: only what is above it is drawn, in one flat colour)
        if (vWorld.y < uStudioY) discard;
        done(vWorld, vec3(40.0, 0.0, 40.0));
        return;
    }
    vec3 v = normalize(uEye - vWorld), n = normalize(vNormal);
    float px = length(uEye - vWorld) * 0.0008 / uScale;
    WormSkin s = wormSkin(vPart, vUV, vDeep.x, vDeep.y, px, n, normalize(vRight), normalize(vBack), vWet, v, uTime);
    float open = vPart <= 1 ? 1.0 - 0.85 * smoothstep(0.10, 0.90, vDeep.x) : 1.0;
    vec3 glow = s.emission * 1.4 + uWormSheen * s.sheen * pow(1.0 - clamp(dot(s.normal, v), 0.0, 1.0), 3.0) * 0.10;
    done(vWorld, lightIt(vWorld, s.normal, s.albedo * open * 1.3, s.rough, s.metal, glow));
}
)";

// ---- what is done to the whole picture ----
// The surfaces, baked: 0 writes height, lean and groove; 1 writes rust and paint (steel) or rust and broken-away (concrete).
const char* kSkinFrag = R"(
in vec2 vUV;
out vec4 frag;
uniform int uMetal, uPass;
uniform vec2 uTile;
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
// noise about `size` metres across that comes round again at the tile's edge
float pn(vec2 q, float size) {
    vec2 n = max(floor(uTile / size + 0.5), vec2(1.0)), g = q / uTile * n;
    vec2 i = floor(g), f = fract(g), j = mod(i + 1.0, n);
    i = mod(i, n);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(vec2(j.x, i.y)), f.x), mix(hash(vec2(i.x, j.y)), hash(j), f.x), f.y);
}
float pfbm(vec2 q, float size) { return pn(q, size) * 0.53 + pn(q + 5.1, size / 2.0) * 0.27 + pn(q + 9.7, size / 4.0) * 0.14 + pn(q + 3.3, size / 8.0) * 0.06; }
struct Skin { float h, rust, paint, groove, spall; };
Skin skin(vec2 q) {
    Skin s;
    q = mod(q, uTile);
    float big = pfbm(q, 7.0), mid = pn(q + 7.0, 1.3);
    s.spall = 0.0;
    s.h = (big - 0.5) * 0.22;
    if (uMetal == 1) {
        vec2 cell = vec2(4.6, 3.1), c = q / cell;
        c.x += 0.5 * mod(floor(c.y), 2.0);                       // courses of plate, breaking joint
        vec2 f = (fract(c) - 0.5) * cell, e = cell * 0.5 - abs(f), id = mod(floor(c), vec2(8.0, 12.0));
        float own = hash(id + 3.0), edge = min(e.x, e.y);
        float joint = 1.0 - smoothstep(0.02, 0.11, edge);
        s.h += (own - 0.5) * 0.09 - 0.11 * joint;
        // rivets along the edges
        float along = e.x < e.y ? f.y : f.x, across = abs(edge - 0.22);
        float rivet = 1.0 - smoothstep(0.035, 0.085, length(vec2(across, (fract(along / 0.42) - 0.5) * 0.42)));
        s.h += 0.055 * rivet * step(0.12, hash(id * 3.0 + floor(along / 0.42)));
        s.rust = smoothstep(0.40, 0.68, big * 0.75 + mid * 0.25 + 0.35 * (1.0 - smoothstep(0.0, 0.55, edge)));
        s.paint = smoothstep(0.54, 0.56, pn(q + 31.0, 2.4) * 0.7 + 0.3 * pn(q, 0.5));   // what is left of it, with a hard torn edge
        s.paint *= 1.0 - s.rust * 0.85;
        s.h += 0.022 * s.paint;
        s.h += s.rust * ((pn(q, 0.19) - 0.5) * 0.05 + (pn(q, 0.06) - 0.5) * 0.016);
        s.h -= 0.09 * smoothstep(0.78, 0.86, pn(q + 71.0, 0.7)) * s.rust;   // eaten through in pits
        s.groove = joint;
    } else {
        vec2 cell = vec2(5.0, 3.0), e = cell * 0.5 - abs((fract(q / cell) - 0.5) * cell);
        float joint = 1.0 - smoothstep(0.015, 0.07, min(e.x, e.y));
        s.h -= 0.05 * joint;
        s.h += (pn(q, 0.45) - 0.5) * 0.035 + (pn(q, 0.11) - 0.5) * 0.014;
        float hole = pfbm(q + 19.0, 3.3) + 0.10 * (pn(q, 0.4) - 0.5);   // broken away, down to the steel
        s.spall = smoothstep(0.615, 0.63, hole);
        s.h -= s.spall * (0.16 + 0.05 * pn(q, 0.25));
        float bar = max(1.0 - smoothstep(0.02, 0.055, abs(fract(q.x / 0.5) - 0.5) * 0.5), 1.0 - smoothstep(0.02, 0.055, abs(fract(q.y / 0.72) - 0.5) * 0.72));
        s.h += s.spall * bar * 0.09;
        float crack = abs(pn(q + 3.0 * vec2(pn(q, 0.8), pn(q + 9.0, 0.8)), 2.1) - 0.5);
        float cracked = (1.0 - smoothstep(0.004, 0.014, crack)) * smoothstep(0.45, 0.6, big);
        s.h -= 0.045 * cracked;
        s.rust = max(s.spall * bar, smoothstep(0.60, 0.80, pfbm(q * vec2(1.0, 0.0625), 0.9)) * 0.8);
        s.paint = 0.0;
        s.groove = max(joint * 0.6, cracked);
    }
    return s;
}
void main() {
    vec2 q = vUV * uTile, step_ = uTile / 2048.0;
    Skin s = skin(q);
    if (uPass == 2) frag = vec4(pfbm(q, 1.0));
    else if (uPass == 0) frag = vec4(s.h, (skin(q + vec2(step_.x, 0.0)).h - s.h) / step_.x, (skin(q + vec2(0.0, step_.y)).h - s.h) / step_.y, s.groove);
    else frag = vec4(s.rust, uMetal == 1 ? s.paint : s.spall, 0.0, 1.0);
}
)";
const char* kScreenVert = R"(
out vec2 vUV;
void main() {
    vec2 q = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    vUV = q * 0.5 + 0.5;
    gl_Position = vec4(q, 0.0, 1.0);
}
)";
const char* kSkyFrag = R"(
in vec2 vUV;
out vec4 frag;
uniform vec3 uX, uY, uZ;
uniform float uMirror, uPixelAngle;
// The night: stars and the Milky Way, the moon, and the aurora, after Mriya's sky.
uint hash_u(uint x) { x ^= x >> 16u; x *= 0x7feb352du; x ^= x >> 15u; x *= 0x846ca68bu; x ^= x >> 16u; return x; }
float hash1u(uint x) { return float(hash_u(x) >> 8u) * (1.0 / 16777216.0); }
float hash2i(ivec2 p) { return hash1u(uint(p.x) * 1597334677u ^ uint(p.y) * 3812015801u); }
float snoise2(vec2 p) {
    vec2 i = floor(p), f = p - i;
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2i(ivec2(i)), hash2i(ivec2(i) + ivec2(1, 0)), u.x), mix(hash2i(ivec2(i) + ivec2(0, 1)), hash2i(ivec2(i) + ivec2(1, 1)), u.x), u.y);
}
float vnoise3(vec3 p) {
    vec3 i = floor(p), f = p - i;
    vec3 u = f * f * (3.0 - 2.0 * f);
    ivec3 c = ivec3(i);
    float n[8];
    for (int k = 0; k < 8; ++k) {
        ivec3 o = c + ivec3(k & 1, (k >> 1) & 1, (k >> 2) & 1);
        n[k] = hash1u(uint(o.x) * 73856093u ^ uint(o.y) * 19349663u ^ uint(o.z) * 83492791u);
    }
    return mix(mix(mix(n[0], n[1], u.x), mix(n[2], n[3], u.x), u.y), mix(mix(n[4], n[5], u.x), mix(n[6], n[7], u.x), u.y), u.z);
}
vec3 stars(vec3 d) {
    vec3 a = abs(d);
    int face;
    vec2 uv;
    if (a.x >= a.y && a.x >= a.z) { face = d.x > 0.0 ? 0 : 1; uv = d.zy / a.x; }
    else if (a.y >= a.z) { face = d.y > 0.0 ? 2 : 3; uv = d.xz / a.y; }
    else { face = d.z > 0.0 ? 4 : 5; uv = d.xy / a.z; }
    const float CELLS = 520.0;
    vec2 g = (uv * 0.5 + 0.5) * CELLS;
    vec3 sum = vec3(0.0);
    ivec2 base = ivec2(floor(g));
    float px = uPixelAngle * CELLS * 0.5;
    float r = max(px * 2.0, 0.02);   // (a star over two pixels or so, never one: it would flicker as the view moves)
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
        ivec2 c = base + ivec2(x, y);
        uint h = hash_u(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(face) * 83492791u);
        float pres = float(h & 4095u) / 4095.0;
        if (pres > 0.022) continue;
        vec2 pos = vec2(c) + vec2(hash1u(h ^ 0x1234u), hash1u(h ^ 0x5678u));
        float mag = pow(hash1u(h ^ 0x9abcu), 14.0), temp = hash1u(h ^ 0xdef0u);
        vec3 tint = temp < 0.12 ? vec3(1.0, 0.9, 0.78) : mix(vec3(0.86, 0.92, 1.0), vec3(0.72, 0.82, 1.0), temp);
        float dd = length(g - pos) / r;
        float twinkle = 0.94 + 0.06 * sin(uTime * (2.0 + temp * 4.0) + float(h & 255u));
        sum += tint * exp(-dd * dd * 2.0) * (0.0025 + mag * 0.35) * twinkle * (0.64 / (r * r * 6.283));
    }
    return sum;
}
vec3 milkyWay(vec3 d) {
    vec3 n = normalize(vec3(0.31, 0.82, -0.48));
    float b = dot(d, n), band = exp(-b * b * 40.0);
    if (band < 0.01) return vec3(0.0);
    float clumps = vnoise3(d * 6.0) * 0.5 + vnoise3(d * 13.0) * 0.3 + vnoise3(d * 29.0) * 0.2;
    float grain = vnoise3(d * 90.0) * 0.6 + vnoise3(d * 210.0) * 0.4;
    float glow = band * (0.35 + 0.9 * clumps * clumps) * (0.7 + 0.6 * grain);
    float lane = exp(-b * b * 900.0) * smoothstep(0.35, 0.75, vnoise3(d * 18.0 + 3.0));
    return vec3(0.78, 0.82, 1.0) * glow * (1.0 - 0.5 * lane);
}
float noise1(float x) { return snoise2(vec2(x, 7.31)); }
// The aurora: curtains 100 to 320 km up, marched as a volume (Mriya's), each a thin sheet on a folded line across the sky, green at its sharp lower
// edge and fading to red and violet above, the light combed into vertical rays.
vec3 aurora(vec3 d) {
    float camh = max(uEye.y, 0.0) * 0.001;
    float dy = max(d.y, 0.07);
    const int N = 64;
    const float H0 = 92.0, H1 = 320.0;
    float dh = (H1 - H0) / float(N), ds = dh / dy;
    float jit = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float tm = uTime;
    vec3 col = vec3(0.0);
    for (int i = 0; i < N; ++i) {
        float h = H0 + (float(i) + jit) * dh;
        float dist = (h - camh) / dy;
        vec2 p = d.xz * dist;
        float foot = dist * uPixelAngle;
        float f1 = clamp(1.0 - foot * 0.5, 0.0, 1.0), f2 = clamp(1.0 - foot * 1.6, 0.0, 1.0);
        float e = 0.0, lowh = 0.0;
        for (int k = 0; k < 2; ++k) {
            float zz = p.y + float(k) * 130.0;
            float cell = floor(zz / 260.0);
            float zl = zz - cell * 260.0 - 130.0;
            float fk = hash2i(ivec2(int(cell), k + 3)) * 50.0, lit = hash2i(ivec2(int(cell), k + 11));
            if (lit < 0.3) continue;
            float x = p.x * 0.9 + fk * 37.0;
            float zc = 55.0 * sin(x * 0.0065 + tm * 0.02 + fk) + 40.0 * (noise1(x * 0.012 + tm * 0.03 + fk) - 0.5) + 12.0 * (noise1(x * 0.05 - tm * 0.05 + fk) - 0.5);
            float dz = abs(zl - zc);
            float sheet = exp(-dz * dz / 18.0) * smoothstep(0.25, 0.6, noise1(x * 0.004 + fk + tm * 0.004)) * lit;
            if (sheet < 0.002) continue;
            float base = 100.0 + 14.0 * noise1(x * 0.02 + fk * 7.0);
            float prof = smoothstep(base - 2.0, base + 2.5, h) * exp(-max(h - base, 0.0) / (40.0 + 30.0 * fract(fk)));
            float r1 = noise1(x * 0.45 + tm * 0.4 + fk * 19.0), r2 = noise1(x * 1.3 - tm * 0.9 + fk * 3.0);
            float rays = 0.25 + 0.75 * mix(0.2, pow(r1, 3.0), f1) + 0.35 * mix(0.13, pow(r2, 4.0), f2);
            float s = sheet * prof * rays;
            e += s;
            lowh += s * smoothstep(base + 6.0, base, h);
        }
        vec3 c = mix(vec3(0.12, 1.0, 0.38), vec3(0.85, 0.12, 0.35), smoothstep(150.0, 240.0, h));
        c = mix(c, vec3(0.55, 0.25, 1.0), smoothstep(250.0, 310.0, h) * 0.6);
        col += (c * e + vec3(0.5, 0.2, 0.9) * lowh * 0.35) * ds;
    }
    return col * 0.0022 * smoothstep(0.04, 0.22, d.y);
}
void main() {
    vec2 q = vUV * 2.0 - 1.0;
    vec3 d = normalize(uX * q.x + uY * q.y + uZ);
    vec3 dm = uMirror > 0.5 ? vec3(d.x, abs(d.y), d.z) : d;
    vec3 c = sky(dm);
    if (dm.y > -0.02) {
        // the sun and the moon on their arcs: discs, the moon lit from the side the sun is on
        float as = acos(clamp(dot(dm, uSunDir), -1.0, 1.0));
        if (as < 0.0065) c += vec3(1.0, 0.93, 0.78) * 9.0 * (1.0 - smoothstep(0.0040, 0.0065, as)) * (1.0 - uNight * 0.0);
        float am = acos(clamp(dot(dm, uMoonDir), -1.0, 1.0));
        if (am < 0.0095) {
            vec3 mz = uMoonDir, mx = normalize(cross(vec3(0.0, 1.0, 0.0), mz)), my = cross(mz, mx);
            vec2 mq = vec2(dot(dm - mz, mx), dot(dm - mz, my)) / 0.0095;
            float rr = dot(mq, mq);
            if (rr < 1.0) {
                vec3 nrm = vec3(mq, sqrt(1.0 - rr));
                vec3 toSun = normalize(vec3(0.22, 0.12, 1.0));   // (nearly full: the light almost from behind the eye, a sliver of the edge in shade)
                float lit = clamp(dot(nrm, toSun) * 1.5 + 0.35, 0.0, 1.0);
                float maria = 0.75 + 0.25 * snoise2(mq * 3.0 + 7.0) - 0.2 * smoothstep(0.55, 0.7, snoise2(mq * 1.6 + 2.0));
                c = mix(c, vec3(0.86, 0.90, 1.0) * 3.4 * lit * maria + vec3(0.02, 0.03, 0.05), 1.0 - smoothstep(0.93, 1.0, sqrt(rr)));
            }
        }
        float nightK = smoothstep(0.35, 0.9, uNight);
        if (nightK > 0.0) {
            // the sky wheels about the pole as the hours go: the stars race when the clock is put on
            const vec3 P = vec3(-0.4743, 0.6428, -0.6008);
            float ang = -uHourAngle, ca = cos(ang), sa = sin(ang);
            vec3 ds = dm * ca + cross(P, dm) * sa + P * (dot(P, dm) * (1.0 - ca));
            c += (stars(ds) + milkyWay(ds) * 0.018) * nightK * 0.9;
            float aur = smoothstep(0.6, 0.95, uNight);
            if (aur > 0.0 && dm.y > 0.0) c += aurora(dm) * aur;
        }
    }
    if (uEye.y < 0.0) c = vec3(0.003, 0.05, 0.075) * (0.4 + 0.6 * exp(uEye.y / 200.0));
    frag = vec4(c, 1.0);
    gl_FragDepth = 1.0;
}
)";
const char* kCloudFrag = R"(
in vec2 vUV;
out vec4 frag;
uniform sampler2D uDepth;
uniform vec3 uX, uY, uZ;
uniform float uLoD;   // in a headset the march is coarser: two eyes at the headset's rate
// The storm: a deck of volumetric cloud outside the dome, from 1.6 km up to the height of the great holes. Never inside the dome, and none above it:
// the sky over the storm is clear. (The march, the light march, the dual lobe phase and the dark undersides follow Mriya's clouds; the noise is
// worked out here, not read from a texture.)
const float kBase = 1600.0, kTop = 4300.0, kDome = 5000.0;
float h3(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float vn(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    return mix(mix(mix(h3(i), h3(i + vec3(1, 0, 0)), f.x), mix(h3(i + vec3(0, 1, 0)), h3(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(h3(i + vec3(0, 0, 1)), h3(i + vec3(1, 0, 1)), f.x), mix(h3(i + vec3(0, 1, 1)), h3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float cfbm(vec3 p) {   // (billowy: the ridges of the noise folded up into heaps)
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) { float n = vn(p); s += a * (1.0 - abs(2.0 * n - 1.0) * 0.6) * 0.8 + a * 0.2 * n; p = p * 2.03 + 17.1; a *= 0.5; }
    return s;
}
float dens(vec3 p, float detail) {
    float fadeNight = 1.0 - smoothstep(0.05, 0.6, uNight);   // (no clouds outside at night)
    if (fadeNight <= 0.0) return 0.0;
    float out_ = fadeNight * smoothstep(kDome + 1200.0, kDome + 2400.0, length(p));   // (never inside the dome, and a clearing round its shell: the holes are seen into from above the deck with no cloud between)
    float h = (p.y - kBase) / (kTop - kBase);
    if (out_ <= 0.0 || h <= 0.0 || h >= 1.0) return 0.0;
    vec3 wind = vec3(uSkyClock * 11.0, 0.0, uSkyClock * 5.0);   // (the sky's own clock: the clouds race when the hours are put on)
    float cover = 0.55 + 0.30 * (vn(vec3(p.xz / 9000.0 + 4.0, 0.5)) - 0.5) * 2.0;
    float topH = 0.45 + 0.55 * vn(vec3(p.xz / 5200.0, 7.0));   // (each heap reaches its own height)
    float prof = smoothstep(0.0, 0.07, h) * (1.0 - smoothstep(topH * 0.55, topH, h));
    float n = cfbm((p + wind) / 1700.0);
    float d = clamp((n - (1.0 - cover) * 0.85) * 4.5, 0.0, 1.0) * prof;
    if (d > 0.0 && detail > 0.0) d = clamp(d - detail * 0.7 * (1.0 - vn((p + wind) / 300.0)), 0.0, 1.0);
    return d * out_;
}
float hgp(float c, float g) { float k = 1.0 + g * g - 2.0 * g * c; return (1.0 - g * g) / (12.566 * k * sqrt(k)); }
void main() {
    vec2 q = vUV * 2.0 - 1.0;
    vec3 ray = uX * q.x + uY * q.y + uZ;
    float stretch = length(ray);
    vec3 d = ray / stretch;
    float depth = texture(uDepth, vUV).r;
    float seen = depth >= 0.99999 ? 1e6 : (exp2(depth / uFcoef) - 1.0) * stretch;
    frag = vec4(0.0, 0.0, 0.0, 1.0);
    if (uNight > 0.97) return;   // (night: no cloud outside)
    float t0 = 0.0, t1 = 1e6;
    if (abs(d.y) < 1e-4) { if (uEye.y < kBase || uEye.y > kTop) return; }
    else {
        float ta = (kBase - uEye.y) / d.y, tb = (kTop - uEye.y) / d.y;
        t0 = max(min(ta, tb), 0.0);
        t1 = max(ta, tb);
    }
    float b = dot(uEye, d), c = dot(uEye, uEye) - kDome * kDome;
    if (c < 0.0) t0 = max(t0, -b + sqrt(max(b * b - c, 0.0)));   // (from within the dome: the march begins where the ray leaves it)
    t1 = min(min(t1, seen), 90000.0);
    if (t1 <= t0) return;
    const float ext = 0.0042;
    vec3 sunCol = vec3(1.9, 1.65, 1.35) * 3.4 * uLightCol;
    float cosT = dot(d, uSun);
    float phase = mix(hgp(cosT, 0.7), hgp(cosT, -0.25), 0.3) * 6.0;
    float jit = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float t = t0 + jit * (70.0 + t0 * 0.03);
    vec3 S = vec3(0.0);
    float T = 1.0, tw = 0.0, ww = 0.0;
    for (int i = 0; i < 110; ++i) {
        if (t >= t1 || T < 0.02) break;
        float dt = (70.0 + t * 0.03) * mix(1.0, 1.7, uLoD);
        vec3 p = uEye + d * (t + dt * 0.5);
        float dn = dens(p, smoothstep(80000.0, 25000.0, t));
        if (dn > 0.0) {
            float od = 0.0, ls = 140.0;
            for (int k = 0; k < 5; ++k) { od += dens(p + uSun * ls * (float(k) + 0.5), 0.0) * ls; ls *= 1.0; }
            od *= ext;
            float h = clamp((p.y - kBase) / (kTop - kBase), 0.0, 1.0);
            vec3 L = sunCol * (exp(-od) + 0.3 * exp(-od * 0.22)) * phase * 0.35;
            L += mix(vec3(0.010, 0.014, 0.020), vec3(0.14, 0.16, 0.20), h) * (0.4 + 1.4 * h);   // (the undersides are dark: a storm)
            float sigma = dn * ext, st = exp(-sigma * dt);
            S += T * L * (1.0 - st);
            float w = T * (1.0 - st);
            tw += w * t; ww += w;
            T *= st;
        }
        t += dt;
    }
    if (ww > 0.0) {
        float f = exp(-(tw / ww) / 50000.0);   // (far cloud goes to the colour of the horizon)
        S = S * f + sky(vec3(d.x, 0.04, d.z)) * (1.0 - f) * (1.0 - T);
    }
    frag = vec4(S, T);
}
)";
const char* kShaftFrag = R"(
in vec2 vUV;
out vec4 frag;
uniform sampler2D uDepth;
uniform vec3 uX, uY, uZ;
void main() {
    vec2 q = vUV * 2.0 - 1.0;
    vec3 ray = uX * q.x + uY * q.y + uZ;
    float stretch = length(ray);
    vec3 d = ray / stretch;
    float depth = texture(uDepth, vUV).r;
    float seen = depth >= 0.99999 ? 1e5 : (exp2(depth / uFcoef) - 1.0) * stretch;
    const float R = 4488.0;
    float b = dot(uEye, d), c = dot(uEye, uEye) - R * R, disc = b * b - c;
    frag = vec4(0.0);
    vec3 beam = vec3(0.0);
    if (uHeadOn > 0.0) {
        float reach = min(seen, 150.0), j0 = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        float got = 0.0;
        for (int i = 0; i < 18; ++i) {
            vec3 p = uEye + d * (reach * (float(i) + j0) / 18.0);
            for (float side = -1.0; side <= 1.0; side += 2.0) {
                vec3 l = p - (uHeadAt + uHeadSide * side * 3.0);
                float m = length(l);
                got += smoothstep(0.86, 0.97, dot(l / max(m, 0.1), uHeadWay)) / (1.0 + m * m / 900.0) * smoothstep(3.0, 14.0, m) * (0.5 + noise(p.xz / 9.0 + p.y / 7.0 + uTime * 0.05));
            }
        }
        beam = vec3(1.0, 0.90, 0.74) * got * reach / 18.0 * 0.00022 * uHeadOn;
        frag = vec4(beam, 1.0);
    }
    if (disc <= 0.0 || uEye.y < 0.0) return;
    float from = max(-b - sqrt(disc), 0.0), to = min(-b + sqrt(disc), seen);
    if (d.y < -1e-4) to = min(to, -uEye.y / d.y);
    else if (uEye.y < 0.0) from = max(from, -uEye.y / max(d.y, 1e-4));
    to = min(to, from + 9000.0);
    if (to <= from) return;
    const int N = 44;
    float step_ = (to - from) / float(N), sum = 0.0;
    float j = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    for (int i = 0; i < N; ++i) {
        vec3 p = uEye + d * (from + step_ * (float(i) + j));
        float lit = sunLit(p);
        if (lit > 0.0) sum += lit * (0.55 + 0.9 * noise(vec2(p.x + p.y * 0.6, p.z - p.y * 0.6) / 170.0 + uTime * 0.012));
    }
    float toward = 1.0 + 1.6 * pow(max(dot(d, uSun), 0.0), 6.0);
    frag = vec4(vec3(0.95, 0.93, 0.84) * uLightCol * mix(1.0, 5.0, uNight) * (1.0 - exp(-sum * step_ / 5200.0)) * 0.12 * toward + beam, 1.0);
}
)";
const char* kBlurFrag = R"(
in vec2 vUV;
out vec4 frag;
uniform sampler2D uTex;
uniform vec2 uStep;
uniform float uThreshold;
void main() {
    vec3 c = vec3(0.0);
    float w[5] = float[5](0.227, 0.194, 0.122, 0.054, 0.016);
    for (int i = -4; i <= 4; ++i) {
        vec3 s = texture(uTex, vUV + uStep * float(i)).rgb;
        c += max(s - uThreshold, 0.0) * w[abs(i)];
    }
    frag = vec4(c, 1.0);
}
)";
const char* kFinalFrag = R"(
in vec2 vUV;
out vec4 frag;
uniform sampler2D uScene, uShafts, uBloom, uBloom2, uClouds, uSceneDepth;
uniform vec2 uFullSize, uCloudSize;
uniform vec2 uShaftStep;
uniform float uExposure, uRed, uDark, uFade;
void main() {
    vec3 c = texture(uScene, vUV).rgb;
    // The storm was worked out at half the pixels, and is laid on at the full ones only from the texels that saw what this pixel sees: of those
    // near it, the ones whose depth is this pixel's own. (An even average of them draws every edge of the ship in coarse steps.)
    float dp = texelFetch(uSceneDepth, ivec2(vUV * uFullSize), 0).r;
    vec2 cp = vUV * uCloudSize - 0.5;
    ivec2 cn = ivec2(floor(cp + 0.5)), cmax = ivec2(uCloudSize) - 1;
    vec4 cl = vec4(0.0), cnear = vec4(0.0);
    float cw = 0.0, nearest = 1e9;
    for (int i = -1; i <= 1; ++i)
        for (int j = -1; j <= 1; ++j) {
            ivec2 tc = clamp(cn + ivec2(i, j), ivec2(0), cmax);
            vec2 uvT = (vec2(tc) + 0.5) / uCloudSize;
            float dt = texelFetch(uSceneDepth, ivec2(uvT * uFullSize), 0).r;
            vec2 off = vec2(tc) - cp;
            float sp = exp(-dot(off, off) * 0.9), w = sp * exp(-abs(dp - dt) * 160.0);
            vec4 v = texelFetch(uClouds, tc, 0);
            cl += v * w;
            cw += w;
            float dist = dot(off, off) + abs(dp - dt) * 400.0;
            if (dist < nearest) nearest = dist, cnear = v;
        }
    cl = cw > 1e-3 ? cl / cw : cnear;
    c = c * cl.a + cl.rgb;   // (the storm over what is behind it: what still shows through in alpha)
    vec3 s = vec3(0.0);
    for (int i = -1; i <= 1; ++i)
        for (int j = -1; j <= 1; ++j) s += texture(uShafts, vUV + uShaftStep * vec2(i, j)).rgb;
    c += s / 9.0;
    c += texture(uBloom, vUV).rgb * 0.45 + texture(uBloom2, vUV).rgb * 0.55;
    c *= uExposure * (1.0 - uDark);
    c = (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14);
    c = pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
    vec2 q = vUV - 0.5;
    c = mix(c, vec3(0.45, 0.02, 0.0), uRed * smoothstep(0.15, 0.75, length(q)));
    c += (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    frag = vec4(c * uFade, 1.0);
}
)";

// ---- the duck ----
const char* kDuckVert = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in float aKind;
uniform mat4 uModel;
out vec3 vWorld; out vec3 vNormal; flat out int vKind;
void main() {
    vWorld = (uModel * vec4(aPos, 1.0)).xyz;
    vNormal = mat3(uModel) * aNormal;
    vKind = int(aKind + 0.5);
    place(vWorld);
}
)";
const char* kDuckFrag = R"(
in vec3 vWorld; in vec3 vNormal; flat in int vKind;
void main() {
    vec3 albedo = vKind == 0 ? vec3(0.85, 0.50, 0.012) : vKind == 1 ? vec3(0.80, 0.16, 0.01) : vec3(0.01);
    done(vWorld, lightIt(vWorld, normalize(vNormal), albedo, vKind == 2 ? 0.05 : 0.22, 0.0, vec3(0.0)));
}
)";
