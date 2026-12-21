// The giant worms (world/worm.hpp): how the straight body is bent along its way, what its skin looks like, and the water that runs off it. Shared by the
// game and by the model viewer, so it uses nothing of common.glsl.

float wormHash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float wormNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(wormHash(i), wormHash(i + vec2(1.0, 0.0)), f.x), mix(wormHash(i + vec2(0.0, 1.0)), wormHash(i + vec2(1.0, 1.0)), f.x), f.y);
}
// How much water runs off a part that came out of the sea `out_` seconds ago: for two minutes, less and less, then it is dry.
float wormWater(float out_) { return 1.0; }   // (always wet: it lives in the lake, and its tone must not change with how long a part has been out)
float wormFbm(vec2 p) { return wormNoise(p) * 0.53 + wormNoise(p * 2.07 + 5.1) * 0.27 + wormNoise(p * 4.13 + 9.7) * 0.14 + wormNoise(p * 8.31 + 3.3) * 0.06; }

const int WORM_POINTS = 330;
uniform float uWormR;        // its radius, metres

#ifdef WORM_VERTEX
uniform vec4 uWormPoint[WORM_POINTS];   // the middle line from the head back, and the seconds that part has been out of the water
uniform vec4 uWormUp[WORM_POINTS];
uniform float uWormStep;
uniform float uWormSpeed;    // metres a second
uniform mat4 uWormJoint[8];
uniform vec2 uWormPulse;   // the calm clock, and how far the mouth is open

// The body's frame `z` metres back from the head's base: its middle, its right, its back and the way to the tail. What lies in front goes straight on.
void wormFrame(float z, out vec3 middle, out vec3 right, out vec3 up, out vec3 back, out float wet) {
    float f = clamp(z / uWormStep, 0.0, float(WORM_POINTS - 1) - 0.001);
    int i = int(f);
    float t = f - float(i);
    vec3 a = uWormPoint[max(i - 1, 0)].xyz, b = uWormPoint[i].xyz, c = uWormPoint[i + 1].xyz, d = uWormPoint[min(i + 2, WORM_POINTS - 1)].xyz;
    if (i == 0) a = 2.0 * b - c;
    if (i + 2 > WORM_POINTS - 1) d = 2.0 * c - b;
    middle = 0.5 * (2.0 * b + (c - a) * t + (2.0 * a - 5.0 * b + 4.0 * c - d) * t * t + (3.0 * b - a - 3.0 * c + d) * t * t * t);
    back = normalize((c - a) + 2.0 * (2.0 * a - 5.0 * b + 4.0 * c - d) * t + 3.0 * (3.0 * b - a - 3.0 * c + d) * t * t);
    up = mix(uWormUp[i].xyz, uWormUp[i + 1].xyz, t);
    up = normalize(up - back * dot(up, back));
    right = cross(up, back);
    if (z < 0.0) middle += back * z;
    float zEnd = uWormStep * float(WORM_POINTS - 1);
    if (z > zEnd) middle += back * (z - zEnd);   // (past the tail's end: straight on, not folded flat onto it: the fluke's blades reach beyond)
    wet = mix(uWormPoint[i].w, uWormPoint[i + 1].w, t) + max(-z, 0.0) / uWormSpeed;
}
void wormPlace(vec3 at, vec3 normal, int joint, out vec3 world, out vec3 n, out vec3 right, out vec3 back, out float wet) {   // wet: the seconds since it came out of the water
    if (joint == 8) {   // soft: waves go back over it, slowly
        float a = atan(at.x, at.y), z = at.z / uWormR;
        at.xy *= 1.0 + 0.026 * sin(uWormPulse.x * 0.85 - z * 3.2 + 1.7 * sin(a)) + 0.012 * sin(uWormPulse.x * 1.9 + a * 3.0 - z * 5.0) + 0.045 * uWormPulse.y * smoothstep(-0.2, 0.8, z);
    } else if (joint > 0 && joint != 9) {   // (9 is the head's own: no joint matrix, and none in the array)
        at = (uWormJoint[joint] * vec4(at, 1.0)).xyz;
        normal = mat3(uWormJoint[joint]) * normal;
    }
    vec3 middle, up;
    // joint 9: fast to the head. What stands on the skull and reaches back over the neck (the crown's horns) goes straight on from the head's frame the way the head points, whatever
    // the neck behind it does: it is the head's, not the neck's, and must not be bent round the neck's bend.
    bool rigid = joint == 9;
    wormFrame(rigid ? min(at.z, 0.0) : at.z, middle, right, up, back, wet);
    world = middle + right * at.x + up * at.y;
    if (rigid && at.z > 0.0) world += back * at.z;
    // (its back comes out before its middle does, the more so the more slanting it rises)
    int i = int(clamp(at.z / uWormStep, 0.0, float(WORM_POINTS - 1)));
    wet += at.y * uWormUp[i].w / uWormSpeed;
    n = normalize(right * normal.x + up * normal.y + back * normal.z);
}

// Water that has left it, seen as a string: `age` seconds down the string is what left the same lip `age` seconds ago. The lip was further back along the
// way then, and what left it went on as the body was going - forward, and a little outward - until the air had taken that from it: it ends falling no faster
// than `fall`, drifting with the wind. (Drag that grows with the speed, so that the path can be written down.)
const vec3 WORM_WIND = vec3(7.0, 0.0, 3.0);
vec3 wormFlight(vec3 go, float fall, float age) {
    vec3 end = WORM_WIND + vec3(0.0, -fall, 0.0);
    float k = 9.81 / fall;
    return end * age + (go - end) * (1.0 - exp(-k * age)) / k;
}
vec3 wormString(vec3 at, vec3 normal, float fall, float age, out vec3 n, out float out_) {
    vec3 world, right, back;
    wormPlace(at + vec3(0.0, 0.0, uWormSpeed * age), normal, 0, world, n, right, back, out_);
    return world + wormFlight(-back * uWormSpeed + n * 7.0, fall, age);
}
#endif

#ifdef WORM_FRAGMENT
uniform vec3 uWormDark, uWormLight, uWormSheen, uWormLamp, uWormSeam;
uniform vec3 uWormWays;      // how scaly, how many lines, how rusty
uniform float uWormOwn;      // its own number
uniform float uWormJaw;      // how far it is open

struct WormSkin {
    vec3 albedo, emission, normal;
    float rough, metal, sheen;
};

// Lines of light like the tracks of a circuit: every edge between two cells either carries one or does not, so they join up; longer along the body than
// round it.
float wormTracks(vec2 p, float px) {
    vec2 c = floor(p), f = fract(p) - 0.5;
    float d = 9.0;
    float l = step(0.74, wormHash(c * 1.7 + 3.1)), r = step(0.74, wormHash((c + vec2(1.0, 0.0)) * 1.7 + 3.1));
    float b = step(0.46, wormHash(c * 2.3 + 41.7)), t = step(0.46, wormHash((c + vec2(0.0, 1.0)) * 2.3 + 41.7));
    vec2 k = (vec2(wormHash(c + 71.0), wormHash(c + 87.0)) - 0.5) * 0.5;   // where they meet, off the middle
    // (from the middle of an edge straight in, then on the slant)
    if (l > 0.5 && f.x < k.x) d = min(d, abs(f.y - k.y * smoothstep(-0.42, -0.20, f.x)));
    if (r > 0.5 && f.x > k.x) d = min(d, abs(f.y - k.y * smoothstep(0.42, 0.20, f.x)));
    if (b > 0.5 && f.y < k.y) d = min(d, abs(f.x - k.x * smoothstep(-0.42, -0.20, f.y)));
    if (t > 0.5 && f.y > k.y) d = min(d, abs(f.x - k.x * smoothstep(0.42, 0.20, f.y)));
    float wide = 0.020;
    float line = (1.0 - smoothstep(wide, wide + max(px * 1.2, 0.012), d)) * clamp(wide * 2.0 / max(px, 1e-4), 0.0, 1.0);
    float many = l + r + b + t;
    if (many > 0.5 && many < 1.5) line = max(line, (1.0 - smoothstep(0.055, 0.055 + max(px, 0.015), length(f - k))) * clamp(0.11 / max(px, 1e-4), 0.0, 1.0));   // an end
    return line;
}

// Glowing spots in its skin, one to a cell or none, no two alike: how big, how long, how bright and when they swell. Thick in some places, rare in others.
// (One smaller than a pixel gives the light it would have given, spread over it.)
float wormSpots(vec2 p, float px, float thick, float time) {
    vec2 c = floor(p), f = fract(p) - 0.5;
    float a = wormHash(c + 13.7), b = wormHash(c * 1.3 + 57.1), e = wormHash(c * 1.9 + 93.3), g = wormHash(c * 2.9 + 11.9);
    if (a > thick) return 0.0;
    float r = 0.03 + 0.15 * b * b * b;
    vec2 d = f - (vec2(e, g) - 0.5) * max(0.9 - 5.0 * r, 0.0);
    float lean = 0.8 * (a / max(thick, 0.01) - 0.5);
    d = vec2(d.x + lean * d.y, d.y - lean * d.x) * vec2(1.0, 0.50 + 0.5 * e);
    float l = length(d), w = max(px, r * 0.35);
    float swell = 0.55 + 0.45 * sin(time * (0.12 + 0.45 * g) + 40.0 * e);
    return ((1.0 - smoothstep(r - w * 0.5, r + w * 0.5, l)) + 0.20 * exp(-l * l / (r * r * 4.0)) * smoothstep(0.5, 0.30, max(abs(f.x), abs(f.y)))) * min(r * r * 4.0 / max(px * px, 1e-6), 1.0) * (0.25 + 1.3 * g * g) * swell;
}

// `uv` metres round it and along it, `deep` how far down between the plates, `own` the plate's number, `px` metres a pixel covers, `n` the mesh's normal
// with `right` (across it) and `back` (along it), `wet` how much water runs over it (0..1), `v` the way to the eye.
WormSkin wormSkin(int part, vec2 uv, float deep, float own, float px, vec3 n, vec3 right, vec3 back, float wet, vec3 v, float time) {
    WormSkin s;
    vec2 q = uv / uWormR;
    float p = px / uWormR;
    s.normal = n;
    s.emission = vec3(0.0);
    s.metal = 0.0;
    s.sheen = 1.0;
    vec3 round_ = normalize(cross(back, n) + right * 1e-4);
    float big = wormFbm(q * 1.3 + uWormOwn * 17.0), small_ = wormFbm(q * 9.0 + 3.0);
    vec2 lean = vec2(0.0);
    if (part <= 2) {   // plates, what lies under them, the belly
        s.albedo = mix(uWormDark, uWormLight, clamp(big * 0.9 + 0.5 * (own - 0.5), 0.0, 1.0));
        // Rows of scales, each over the next: tongues of uneven breadth, small in some places and great in others.
        float seen = clamp(0.10 / (p * 4.0) - 1.0, 0.0, 1.0) * uWormWays.x * (part == 1 ? 0.3 : 1.0);
        if (seen > 0.0) {
            vec2 warp = vec2(wormNoise(q * 3.1 + 7.0), wormNoise(q * 2.7 + 19.0)) - 0.5;
            vec2 g = (q + warp * 0.16) / vec2(0.100, 0.072);
            float row = floor(g.y), x = 0.0, cx = 0.0, y = 0.0, own_ = 0.0;
            // (the lip of a row hangs over the next one: whether this is still the row above is asked first)
            for (int k = 0; k < 2; ++k) {
                float rr = row - 1.0 + float(k);
                x = g.x * (0.85 + 0.3 * wormHash(vec2(rr, 5.5))) + 7.0 * wormHash(vec2(rr, 2.2));
                cx = fract(x) - 0.5;
                own_ = wormHash(vec2(floor(x), rr));
                float reach = 1.0 + (0.62 + 0.35 * own_) * sqrt(max(0.25 - cx * cx, 0.0)) * 1.6;
                y = (g.y - rr) / reach;
                if (y < 1.0) break;
            }
            float lip = smoothstep(0.70, 0.93, y), root = 1.0 - smoothstep(0.40, 0.72, y);
            s.albedo *= max(1.0 + seen * (0.55 * (own_ - 0.5) + 0.45 * lip - 0.55 * root), 0.12);
            lean += seen * vec2(cx * 0.55 + (own_ - 0.5) * 0.3, 0.42 * lip - 0.12);
        }
        // From close by: pits and growths of ten metres, and the grain of a few.
        float f1 = clamp(0.014 / (p * 3.0) - 1.0, 0.0, 1.0), f2 = clamp(0.0024 / (p * 2.5) - 1.0, 0.0, 1.0);
        if (f1 > 0.0) {
            float pits = wormFbm(q * 55.0 + 11.0), crust = smoothstep(0.56, 0.66, wormFbm(q * 24.0 + 70.0));
            s.albedo *= 1.0 + f1 * (1.1 * (pits - 0.5) + 0.5 * crust * (pits - 0.3));
            lean += f1 * (0.5 + 0.9 * crust) * (vec2(wormNoise(q * 80.0), wormNoise(q * 80.0 + 17.0)) - 0.5);
        }
        if (f2 > 0.0) {
            s.albedo *= 1.0 + f2 * 0.6 * (wormNoise(q * 420.0) - 0.5);
            lean += f2 * 0.5 * (vec2(wormNoise(q * 360.0 + 5.0), wormNoise(q * 360.0 + 29.0)) - 0.5);
        }
        float worn = smoothstep(0.50, 0.72, small_ * 0.6 + big * 0.5) * uWormWays.z;
        s.albedo = mix(s.albedo, vec3(0.105, 0.046, 0.020) * (0.5 + small_), worn * 0.8);
        s.rough = mix(0.34, 0.75, worn) + 0.15 * small_;
        s.metal = 0.55 * (1.0 - worn) * clamp(uWormWays.y, 0.0, 1.0);
        if (part == 2) { s.albedo *= 0.75; s.rough += 0.12; s.metal *= 0.3; }
        if (part == 1) { s.albedo *= 0.35; s.rough = 0.55; }
        // The light in the cracks between the plates, and the lines over some of them.
        float flow = 0.62 + 0.38 * sin(q.y * 1.1 - time * 0.35 + 6.0 * big);
        s.emission += uWormSeam * smoothstep(0.55, 1.0, deep) * (part == 1 ? 0.9 : 0.25) * smoothstep(0.47, 0.66, wormFbm(q * vec2(2.1, 1.1) + 31.0)) * flow * 1.5;
        if (part != 1) {
            float where = wormFbm(q * vec2(0.9, 0.45) + uWormOwn * 41.0);
            float thick = smoothstep(0.40, 0.72, where) * 0.75 + 0.05;
            float spots = wormSpots(q / 0.30, p / 0.30, thick * 0.8, time) + 0.8 * wormSpots(q / 0.115 + 31.0, p / 0.115, thick * thick, time);
            s.emission += mix(uWormSeam, uWormLamp, clamp(spots * 0.7, 0.0, 0.8)) * spots * 2.3 * (1.0 - 0.6 * deep);
        }
        if (part == 0 && deep < 0.5 && own > 0.45) {   // the machine shows through only here and there
            float some = smoothstep(0.62 - 0.10 * uWormWays.y, 0.70 - 0.10 * uWormWays.y, wormFbm(q * 0.8 + own * 5.0 + 50.0));
            if (some > 0.0) {
                float track = wormTracks(q / 0.210, p / 0.210);
                s.emission += uWormSeam * track * some * flow * (0.4 + 1.6 * fract(own * 17.0)) * uWormWays.y;
                s.albedo *= 1.0 - 0.5 * track * some;
            }
        }
        s.albedo *= 1.0 - 0.72 * smoothstep(0.15, 1.0, deep);
    } else if (part == 3) {   // horn
        float ring = (wormNoise(vec2(q.y * 60.0 + 3.0 * small_, own * 50.0)) - 0.5) * clamp(0.03 / (p * 3.0) - 1.0, 0.0, 1.0);
        s.albedo = mix(uWormLight * 0.8 + vec3(0.012, 0.010, 0.008), uWormDark * 1.2, clamp(deep * 0.8 + 0.25 * small_, 0.0, 1.0)) * (1.0 + 0.2 * ring);
        s.rough = 0.45;
        lean.y += 0.12 * ring;
    } else if (part == 4) {   // a tooth
        s.albedo = mix(vec3(0.20, 0.18, 0.14), vec3(0.035, 0.026, 0.020), clamp(deep * 1.2 + 0.35 * small_, 0.0, 1.0));
        s.rough = 0.28;
        s.sheen = 0.2;
    } else if (part == 5) {   // a lamp; some have gone out
        float facing = clamp(dot(n, v), 0.0, 1.0);
        float slow = 0.80 + 0.20 * sin(time * (0.25 + 0.3 * own) + own * 40.0);
        s.albedo = vec3(0.02);
        s.rough = 0.08;
        s.sheen = 0.0;
        s.emission = mix(uWormLamp, uWormSeam, 0.35 * own) * (0.8 + 3.4 * facing * facing) * slow * step(0.07, own) * (own > 0.965 ? 1.7 : 1.0);
    } else if (part == 8) {   // an eye. `uv` is the place on the lens, -1..1; `right` and `back` are the ways those run
        // It looks at whoever is looking, and never quite rests.
        vec2 seen = vec2(dot(v, right), dot(v, back));
        vec2 roam = (vec2(wormNoise(vec2(time * 0.23, own * 31.0)), wormNoise(vec2(own * 17.0, time * 0.19))) - 0.5) * 0.14;
        vec2 d = uv - clamp(seen * 0.45, -0.32, 0.32) - roam;
        float rr = length(d), r = length(uv);
        vec2 way = d / max(rr, 1e-3);
        float fibre = wormNoise(way * 11.0 + rr * 2.0 + own * 9.0) * 0.6 + wormNoise(way * 37.0 - rr * 5.0) * 0.4;
        float open_ = 0.15 + 0.07 * sin(time * 0.21 + own * 9.0) + 0.03 * sin(time * 0.57 + own * 23.0);   // (the pupil breathes)
        float pupil = smoothstep(0.88, 1.10, length(d / vec2(open_ * (1.0 + 0.12 * (fibre - 0.5)), 0.46)));
        float iris = 1.0 - smoothstep(0.62, 0.70, rr), limb = smoothstep(0.50, 0.66, rr);
        float frill = exp(-pow((rr - 0.30 - 0.06 * (fibre - 0.5)) / 0.055, 2.0));
        vec3 tint = mix(uWormSeam, uWormLamp, 0.5 * frill + 0.4 * (1.0 - smoothstep(0.1, 0.5, rr)));
        float vein = smoothstep(0.90, 1.0, 1.0 - abs(wormFbm(uv * 3.5 + own * 13.0) * 2.0 - 1.0)) * smoothstep(0.55, 0.95, r);
        vec3 white = mix(vec3(0.075, 0.050, 0.040), vec3(0.018, 0.010, 0.010), smoothstep(0.6, 1.0, r)) + vec3(0.09, 0.008, 0.004) * vein;
        s.albedo = mix(white, tint * 0.10 * (0.4 + fibre), iris) * mix(0.04, 1.0, pupil);
        s.emission = tint * iris * pupil * (1.0 - 0.85 * limb) * (0.05 + 0.85 * fibre * fibre + 0.55 * frill);
        // Heavy lids of skin, not quite still; now and then they close, slowly.
        float t = fract(time / 17.0 + own * 3.0), shut = smoothstep(0.0, 0.035, t) * (1.0 - smoothstep(0.055, 0.10, t));
        float gape = (0.66 + 0.04 * sin(time * 0.17 + own * 5.0)) * (1.0 - shut);
        float edge = abs(uv.y + 0.10 * uv.x - 0.05) - gape * sqrt(max(1.0 - 0.85 * uv.x * uv.x, 0.0)) + 0.03 * (wormNoise(uv * 5.0 + own * 7.0) - 0.5);
        float lid = smoothstep(-0.015, 0.035, edge);
        float fold = 0.5 + 0.5 * sin(edge * 34.0 + 3.0 * wormNoise(uv * 3.0));
        s.albedo *= mix(0.25, 1.0, smoothstep(0.0, 0.22, -edge));   // (their shade on the ball)
        s.albedo = mix(s.albedo, (uWormDark * (0.6 + 0.9 * fold + 0.8 * wormFbm(uv * 9.0)) + vec3(0.012, 0.008, 0.007)), lid);
        s.emission *= (1.0 - lid) * mix(0.35, 1.0, smoothstep(0.0, 0.20, -edge));
        s.normal = normalize(n + (right * uv.x + back * uv.y) * 0.40 + (back * sign(uv.y) * (fold - 0.5) * 0.5) * lid);
        s.rough = mix(0.04, 0.55, lid);
        s.sheen = 1.0 - lid;   // (how wet: kWormFrag puts what it reflects there)
    } else if (part == 6) {   // the flesh of the mouth
        float vein = smoothstep(0.93, 1.0, 1.0 - abs(wormFbm(q * vec2(5.0, 2.2)) * 2.0 - 1.0)) * smoothstep(0.4, 0.65, big);
        s.albedo = mix(vec3(0.026, 0.007, 0.010), vec3(0.008, 0.004, 0.007), big) * (0.6 + 0.8 * small_);
        s.emission = uWormSeam * vein * 0.16 * (0.4 + uWormJaw);
        s.rough = 0.38 + 0.25 * small_;
        s.sheen = 0.0;
    } else if (part == 7) {   // machine
        float ribs = smoothstep(0.35, 0.5, abs(fract(q.y * 16.0) - 0.5)) * clamp(0.06 / (p * 3.0) - 1.0, 0.0, 1.0);
        s.albedo = mix(vec3(0.070, 0.072, 0.078), vec3(0.13, 0.062, 0.028), smoothstep(0.48, 0.70, small_ * 0.7 + 0.4 * big) * (0.3 + 0.7 * uWormWays.z)) * (1.0 - 0.45 * ribs * step(deep, 0.5));
        s.rough = 0.38 + 0.3 * small_;
        s.metal = 0.85;
        s.sheen = 0.2;
        s.emission = uWormSeam * smoothstep(0.5, 0.65, deep) * 0.9;
    } else {   // the fire in the throat: `own` how far in
        float turn = wormFbm(vec2(q.x * 4.0 + time * 0.05, own * 3.0 - time * 0.16));
        s.albedo = vec3(0.01);
        s.emission = mix(uWormSeam, vec3(1.0), smoothstep(0.55, 1.0, own) * 0.5) * (0.015 + 3.2 * own * own * own * own) * (0.25 + 1.5 * turn * turn) * (0.15 + 0.85 * uWormJaw);
        s.rough = 0.9;
        s.sheen = 0.0;
    }
    // Water over it: a film that runs the way the place leans - down the flanks where it lies, along the body where it stands.
    if (wet > 0.005 && part != 9 && part != 4 && part != 5 && part != 8) {
        // (the same film whichever way the place faces: a film that read the lean of the surface changed its tone, in steps, as the body turned)
        float fine = clamp(0.03 / (p * 2.5) - 1.0, 0.0, 1.0);
        float r1 = wormNoise(vec2(q.y * 26.0, q.x * 2.2 + time * 0.066)), r2 = wormNoise(vec2(q.x * 26.0, q.y * 2.2 + time * 0.066));
        float run = mix(0.45, mix(r1, r2, 0.5), fine);
        float film = wet * smoothstep(0.62 - 0.45 * wet, 0.95 - 0.35 * wet, run + 0.25 * big);
        s.albedo = mix(s.albedo * (1.0 - 0.45 * wet), vec3(0.085, 0.115, 0.135), 0.6 * film);
        s.rough = mix(s.rough, 0.15, clamp(wet * 1.2, 0.0, 0.85));
        lean += vec2(run - 0.45) * 0.35 * wet * fine;
    }
    s.rough = clamp(s.rough, 0.05, 1.0);
    s.normal = normalize(n - round_ * lean.x - back * lean.y);
    return s;
}

// A string of it in the air, `across` -1..1, `age` seconds after it left, `whole` how much left: a sheet at the lip, then ropes, then drops, then mist.
float wormStream(float across, float age, float whole, float own, float time) {
    float t = time - age;   // when it left: the pattern falls with the water
    float body = 1.0 - smoothstep(0.35, 1.0, abs(across) + 0.35 * (wormNoise(vec2(across * 2.0 + own * 50.0, t * 0.9)) - 0.5));
    float threads = wormNoise(vec2(across * 5.0 + own * 91.0, t * 1.3)) * 0.6 + wormNoise(vec2(across * 11.0 + own * 37.0, t * 3.1)) * 0.4;
    float apart = smoothstep(1.0, 20.0, age);
    float ropes = mix(0.55 + 0.75 * threads, smoothstep(0.34, 0.70, threads) * 1.1, smoothstep(0.0, 0.35, apart));
    float mist = 0.40 * wormFbm(vec2(across * 1.1 + own * 13.0, t * 0.35));
    return clamp(body * mix(ropes, mist, smoothstep(0.30, 1.0, apart)) * whole, 0.0, 1.0);
}
#endif
