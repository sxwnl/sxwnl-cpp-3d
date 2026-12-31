// Procedural 3-D ground scenes for the ground-level eclipse view.
//
// Pure C++17, zero ImGui / OpenGL dependencies so it compiles identically on
// desktop, Android, WebAssembly, and console unit tests. All geometry is built
// deterministically from fixed seeds and cached per scene id.
#ifndef SXWNL_GUI_GROUND_SCENE_H
#define SXWNL_GUI_GROUND_SCENE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sx {

enum GroundSceneId : int {
    GS_Blank     = 0,  // 空白大地
    GS_Meadow    = 1,  // 草地远山 (default)
    GS_Alpine    = 2,  // 森林雪山
    GS_PineNight = 3,  // 夜景松林
    GS_Count     = 4
};

inline int ClampGroundScene(int id) {
    if (id < 0 || id >= GS_Count) return GS_Meadow;
    return id;
}

inline int NextGroundScene(int id) {
    return (ClampGroundScene(id) + 1) % GS_Count;
}

inline const char* GroundSceneNameZh(int id) {
    switch (ClampGroundScene(id)) {
        case GS_Blank:     return "空白大地"; // 空白大地
        case GS_Meadow:    return "草地远山"; // 草地远山
        case GS_Alpine:    return "森林雪山"; // 森林雪山
        case GS_PineNight: return "夜景松林"; // 夜景松林
        default:           return "草地远山";
    }
}

inline const char* GroundSceneNameEn(int id) {
    switch (ClampGroundScene(id)) {
        case GS_Blank:     return "Blank Ground";
        case GS_Meadow:    return "Meadow & Peaks";
        case GS_Alpine:    return "Alpine Forest";
        case GS_PineNight: return "Pine & Rocks";
        default:           return "Meadow & Peaks";
    }
}

struct GsVec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct GsColor {
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

inline GsVec3 operator+(const GsVec3& a, const GsVec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline GsVec3 operator-(const GsVec3& a, const GsVec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline GsVec3 operator*(const GsVec3& a, float s)         { return {a.x * s, a.y * s, a.z * s}; }

inline float gsDot(const GsVec3& a, const GsVec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline GsVec3 gsCross(const GsVec3& a, const GsVec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline GsVec3 gsNormalize(const GsVec3& v) {
    float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 1e-7f) return {0.0f, 0.0f, 1.0f};
    return {v.x / len, v.y / len, v.z / len};
}

inline float gsClamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

inline GsColor gsMix(const GsColor& a, const GsColor& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

inline GsVec3 gsDirFromAzAlt(double azDeg, double altDeg) {
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    double a = altDeg * kDeg;
    double z = azDeg * kDeg;
    return {
        (float)(std::cos(a) * std::cos(z)),
        (float)(std::cos(a) * std::sin(z)),
        (float)(std::sin(a))
    };
}

// Render layer ordering (back-to-front painter's order).
enum GroundLayer : uint8_t {
    GL_FarMountain = 0,
    GL_MidMountain = 1,
    GL_Terrain     = 2,
    GL_Props       = 3   // trees and rocks standing on terrain
};

struct GroundTri {
    GsVec3      v0, v1, v2;
    GsVec3      normal;
    GsColor     albedo;
    float       dist;       // horizontal distance from observer (for aerial fog)
    uint8_t     layer;      // GroundLayer
    uint8_t     flags;      // bit 0: snow/high-reflectance, bit 1: foliage
};

struct CloudPuff {
    float azOffsetDeg = 0.0f;
    float altOffsetDeg = 0.0f;
    float rxDeg = 2.0f;
    float ryDeg = 1.0f;
    float shade = 0.0f;     // 0 = bright top, 1 = shaded underside
};

struct CloudCluster {
    float azDeg = 0.0f;
    float altDeg = 12.0f;
    float opacity = 0.5f;
    std::vector<CloudPuff> puffs;
};

struct GroundSceneMesh {
    int id = GS_Meadow;
    float eyeHeight = 2.2f;
    std::vector<GroundTri>    tris;
    std::vector<CloudCluster> clouds;
};

// ---------------------------------------------------------------------------
//  Physically-inspired lighting driven solely by Sun/Moon & eclipse daylight
// ---------------------------------------------------------------------------
struct GroundLighting {
    float   dayFactor = 1.0f;        // 1 = full daylight, 0 = night or totality
    float   twilightFactor = 0.0f;   // peaks around sunset/sunrise & totality rim
    float   moonFactor = 0.0f;       // subtle nocturnal moonlight
    GsVec3  lightDir{0.0f, 0.0f, 1.0f};
    GsColor sunColor{1.0f, 0.98f, 0.92f};
    GsColor ambientColor{0.40f, 0.48f, 0.60f};
    GsColor moonColor{0.55f, 0.64f, 0.82f};
    GsColor horizonFog{0.66f, 0.77f, 0.90f};
    GsColor cloudLit{0.97f, 0.97f, 0.98f};
    GsColor cloudShadow{0.72f, 0.78f, 0.88f};
};

inline GroundLighting ComputeGroundLighting(double sunAltDeg, double sunAzDeg,
                                            float eclipseDaylight,
                                            double moonAltDeg, double moonAzDeg,
                                            float moonIllum,
                                            float lunarUmbralMag = 0.0f) {
    GroundLighting L;
    float sunElev = gsClamp01((float)((sunAltDeg + 6.0) / 14.0));
    float ecl = gsClamp01(eclipseDaylight);
    L.dayFactor = gsClamp01(sunElev * ecl);

    // Natural twilight around the horizon + dusk rim during deep solar eclipse.
    float dAlt = (float)(sunAltDeg - 1.5) / 7.5f;
    float natTw = std::exp(-dAlt * dAlt) * gsClamp01((float)((sunAltDeg + 9.0) / 6.0)) * (0.25f + 0.75f * ecl);
    float eclTw = (1.0f - L.dayFactor) * sunElev * 0.55f;
    L.twilightFactor = gsClamp01(natTw + eclTw);

    // Subtle moonlight when the Moon is above the horizon and sky is dark.
    float moonElev = gsClamp01((float)((moonAltDeg + 2.0) / 18.0));
    float umbralDim = 1.0f - 0.72f * gsClamp01(lunarUmbralMag);
    L.moonFactor = moonElev * gsClamp01(moonIllum) * umbralDim * (1.0f - L.dayFactor * 0.88f);
    L.moonColor = gsMix(GsColor{0.52f, 0.62f, 0.82f},
                        GsColor{0.72f, 0.34f, 0.22f},
                        gsClamp01(lunarUmbralMag));

    if (sunAltDeg > -4.0 && (L.dayFactor > 0.04f || L.twilightFactor > 0.08f)) {
        L.lightDir = gsDirFromAzAlt(sunAzDeg, std::max(sunAltDeg, 6.0));
    } else if (moonAltDeg > 0.0) {
        L.lightDir = gsDirFromAzAlt(moonAzDeg, std::max(moonAltDeg, 10.0));
    } else {
        L.lightDir = gsNormalize({0.2f, 0.3f, 0.9f});
    }

    float highSun = gsClamp01((float)((sunAltDeg - 2.0) / 18.0));
    L.sunColor = gsMix(GsColor{1.00f, 0.60f, 0.34f}, GsColor{1.00f, 0.98f, 0.93f}, highSun);

    GsColor nightAmb{0.055f, 0.068f, 0.110f};
    GsColor twAmb{0.26f, 0.20f, 0.24f};
    GsColor dayAmb{0.42f, 0.50f, 0.62f};
    L.ambientColor = gsMix(nightAmb, dayAmb, L.dayFactor);
    L.ambientColor = gsMix(L.ambientColor, twAmb, L.twilightFactor * 0.45f * (1.0f - L.dayFactor * 0.5f));

    // Match skyColour(0, sunAltDeg, eclipseDaylight) at the horizon.
    float skySun = gsClamp01((float)((sunAltDeg + 6.0) / 10.0));
    float skyL = gsClamp01(ecl * skySun);
    GsColor fog = gsMix(GsColor{0.055f, 0.070f, 0.115f}, GsColor{0.66f, 0.77f, 0.90f}, skyL);
    float rim = (1.0f - skyL) * skySun;
    fog.r = gsClamp01(fog.r + 0.46f * rim);
    fog.g = gsClamp01(fog.g + 0.22f * rim);
    fog.b = gsClamp01(fog.b + 0.10f * rim);
    L.horizonFog = fog;

    // Clouds: bright crisp white by day, warm peach/amber at twilight, dark slate at night.
    GsColor cNightLit{0.10f, 0.12f, 0.18f};
    GsColor cNightShd{0.05f, 0.06f, 0.10f};
    GsColor cDayLit{0.97f, 0.97f, 0.98f};
    GsColor cDayShd{0.68f, 0.76f, 0.88f};
    GsColor cTwLit{0.96f, 0.62f, 0.44f};
    GsColor cTwShd{0.34f, 0.24f, 0.32f};
    L.cloudLit    = gsMix(cNightLit, cDayLit, L.dayFactor);
    L.cloudShadow = gsMix(cNightShd, cDayShd, L.dayFactor);
    L.cloudLit    = gsMix(L.cloudLit,    cTwLit, L.twilightFactor * 0.70f);
    L.cloudShadow = gsMix(L.cloudShadow, cTwShd, L.twilightFactor * 0.60f);
    if (L.moonFactor > 0.01f) {
        L.cloudLit.r = gsClamp01(L.cloudLit.r + L.moonColor.r * L.moonFactor * 0.22f);
        L.cloudLit.g = gsClamp01(L.cloudLit.g + L.moonColor.g * L.moonFactor * 0.22f);
        L.cloudLit.b = gsClamp01(L.cloudLit.b + L.moonColor.b * L.moonFactor * 0.22f);
    }
    return L;
}

inline GsColor ShadeGroundTri(const GroundTri& tri, const GroundLighting& L) {
    float ndotl = std::max(0.0f, gsDot(tri.normal, L.lightDir));
    // Soft wrap lighting keeps low-poly facets legible without harsh black sides.
    float wrap = gsClamp01((gsDot(tri.normal, L.lightDir) + 0.35f) / 1.35f);
    float diff = 0.65f * ndotl + 0.35f * wrap;

    GsColor light = L.ambientColor;
    // Direct sunlight
    float sunStrength = L.dayFactor * 0.92f + L.twilightFactor * 0.22f * (1.0f - L.dayFactor * 0.5f);
    light.r += L.sunColor.r * diff * sunStrength;
    light.g += L.sunColor.g * diff * sunStrength;
    light.b += L.sunColor.b * diff * sunStrength;

    // Subtle moonlight in darkness
    if (L.moonFactor > 0.005f) {
        float mTerm = (0.30f + 0.70f * wrap) * L.moonFactor * 0.32f;
        light.r += L.moonColor.r * mTerm;
        light.g += L.moonColor.g * mTerm;
        light.b += L.moonColor.b * mTerm;
    }

    GsColor c{
        tri.albedo.r * light.r,
        tri.albedo.g * light.g,
        tri.albedo.b * light.b
    };

    // Snow catches slightly more sky/sun bounce.
    if (tri.flags & 1u) {
        float boost = 1.0f + 0.16f * L.dayFactor + 0.12f * L.moonFactor;
        c.r *= boost; c.g *= boost; c.b *= boost;
    }

    // Aerial perspective fog (stronger on distant mountain layers).
    float fogScale = (tri.layer == GL_FarMountain) ? 1650.0f
                   : (tri.layer == GL_MidMountain) ? 1150.0f
                   : 520.0f;
    float fogAmt = 1.0f - std::exp(-tri.dist / fogScale);
    if (tri.layer == GL_FarMountain) fogAmt = std::min(fogAmt * 0.85f, 0.72f);
    else if (tri.layer == GL_MidMountain) fogAmt = std::min(fogAmt * 0.65f, 0.48f);
    else fogAmt = std::min(fogAmt * 0.55f, 0.45f);

    c = gsMix(c, L.horizonFog, fogAmt);
    return {gsClamp01(c.r), gsClamp01(c.g), gsClamp01(c.b)};
}

// ---------------------------------------------------------------------------
//  Deterministic PRNG & procedural mesh helpers
// ---------------------------------------------------------------------------
namespace detail {

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
    uint32_t nextU32() {
        uint32_t x = s;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s = x;
        return x;
    }
    float next01() { return (float)(nextU32() & 0xFFFFFFu) / (float)0x1000000u; }
    float range(float lo, float hi) { return lo + (hi - lo) * next01(); }
};

inline void pushTri(std::vector<GroundTri>& out, const GsVec3& a, const GsVec3& b, const GsVec3& c,
                    const GsColor& albedo, uint8_t layer, uint8_t flags = 0) {
    GsVec3 n = gsNormalize(gsCross(b - a, c - a));
    if (n.z < -0.55f && layer == GL_Terrain) n = n * -1.0f;
    GsVec3 ctr{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f};
    float dist = std::sqrt(ctr.x * ctr.x + ctr.y * ctr.y);
    out.push_back({a, b, c, n, albedo, dist, layer, flags});
}

// Periodic terrain heightfield so 0 and 2*PI meet seamlessly.
inline float meadowHeight(float r, float theta, int sceneId) {
    if (sceneId == GS_Blank) return 0.0f;
    float fade = gsClamp01((r - 12.0f) / 30.0f);
    if (sceneId == GS_Meadow) {
        float w1 = std::sin(theta * 3.0f + 0.5f) * 2.6f;
        float w2 = std::cos(theta * 5.0f - 1.1f) * 1.6f;
        float w3 = std::sin(r * 0.035f + theta * 2.0f) * 2.2f;
        float rise = (r > 60.0f) ? (r - 60.0f) * 0.022f : 0.0f;
        return fade * (w1 + w2 + w3 + rise);
    }
    if (sceneId == GS_Alpine) {
        // Gentle scenic valleys every 90 deg with soft grassy rises between them.
        float valley = 0.5f - 0.5f * std::cos(theta * 4.0f + 0.4f); // 0 in valley, 1 on flanks
        float ripple = std::sin(r * 0.04f + theta * 3.0f) * 0.8f;
        float flankRise = valley * gsClamp01((r - 18.0f) / 90.0f) * 7.5f;
        return fade * (flankRise + ripple);
    }
    // GS_PineNight: subtle undulating rocky field
    float w1 = std::sin(theta * 4.0f + 1.3f) * 1.1f;
    float w2 = std::cos(r * 0.05f - theta * 3.0f) * 0.7f;
    float rise = (r > 70.0f) ? (r - 70.0f) * 0.015f : 0.0f;
    return fade * (w1 + w2 + rise);
}

inline void addTerrainMesh(std::vector<GroundTri>& out, int sceneId, Rng& rng) {
    const float kTAU = 6.28318530718f;
    std::vector<float> radii;
    int sectors = 56;
    if (sceneId == GS_Blank) {
        radii = {1.5f, 8.0f, 25.0f, 80.0f, 250.0f, 850.0f};
        sectors = 48;
    } else {
        radii = {1.2f, 5.0f, 10.0f, 17.0f, 26.0f, 39.0f, 58.0f, 86.0f, 128.0f, 190.0f, 280.0f};
        sectors = 56;
    }

    const int nr = (int)radii.size();
    std::vector<GsVec3> grid(nr * sectors);
    for (int ir = 0; ir < nr; ++ir) {
        float r = radii[ir];
        for (int is = 0; is < sectors; ++is) {
            float th = kTAU * (float)is / (float)sectors;
            float z = meadowHeight(r, th, sceneId);
            if (sceneId == GS_Meadow && ir >= 3) {
                z += rng.range(-0.9f, 0.9f) * gsClamp01((r - 14.0f) / 60.0f);
            } else if (sceneId == GS_PineNight && ir >= 2) {
                z += rng.range(-0.35f, 0.35f);
            }
            grid[ir * sectors + is] = {r * std::cos(th), r * std::sin(th), z};
        }
    }

    auto baseGrassColor = [&](int ir, float jitter) -> GsColor {
        float t = (float)ir / (float)(nr - 1);
        if (sceneId == GS_Blank) {
            return GsColor{0.23f, 0.25f, 0.29f};
        }
        if (sceneId == GS_Meadow) {
            GsColor c = gsMix(GsColor{0.31f, 0.44f, 0.20f}, GsColor{0.22f, 0.34f, 0.17f}, t);
            return {gsClamp01(c.r + jitter * 0.05f), gsClamp01(c.g + jitter * 0.06f), gsClamp01(c.b + jitter * 0.03f)};
        }
        if (sceneId == GS_Alpine) {
            GsColor c = gsMix(GsColor{0.30f, 0.47f, 0.19f}, GsColor{0.20f, 0.36f, 0.16f}, t);
            return {gsClamp01(c.r + jitter * 0.035f), gsClamp01(c.g + jitter * 0.045f), gsClamp01(c.b + jitter * 0.025f)};
        }
        // GS_PineNight: earthy dark highland grass
        GsColor c = gsMix(GsColor{0.23f, 0.27f, 0.16f}, GsColor{0.16f, 0.20f, 0.14f}, t);
        return {gsClamp01(c.r + jitter * 0.03f), gsClamp01(c.g + jitter * 0.035f), gsClamp01(c.b + jitter * 0.02f)};
    };

    // Inner cap directly under the observer's feet so looking straight down has no hole.
    GsVec3 origin{0.0f, 0.0f, 0.0f};
    GsColor innerCol = baseGrassColor(0, 0.0f);
    for (int is = 0; is < sectors; ++is) {
        int next = (is + 1) % sectors;
        pushTri(out, origin, grid[is], grid[next], innerCol, GL_Terrain);
    }

    for (int ir = 0; ir < nr - 1; ++ir) {
        for (int is = 0; is < sectors; ++is) {
            int next = (is + 1) % sectors;
            const GsVec3& a = grid[ir * sectors + is];
            const GsVec3& b = grid[ir * sectors + next];
            const GsVec3& c = grid[(ir + 1) * sectors + next];
            const GsVec3& d = grid[(ir + 1) * sectors + is];
            float j1 = (sceneId == GS_Blank) ? 0.0f : rng.range(-1.0f, 1.0f);
            float j2 = (sceneId == GS_Blank) ? 0.0f : rng.range(-1.0f, 1.0f);
            if ((ir + is) & 1) {
                pushTri(out, a, b, c, baseGrassColor(ir, j1), GL_Terrain);
                pushTri(out, a, c, d, baseGrassColor(ir, j2), GL_Terrain);
            } else {
                pushTri(out, a, b, d, baseGrassColor(ir, j1), GL_Terrain);
                pushTri(out, b, c, d, baseGrassColor(ir, j2), GL_Terrain);
            }
        }
    }
}

// 360-degree faceted mountain ridge ring (2-tier or 3-tier with optional snow caps).
inline void addMountainRing(std::vector<GroundTri>& out, float radius, int segs,
                            float minAltDeg, float maxAltDeg,
                            const GsColor& rockBase, const GsColor& rockMid,
                            bool snowCaps, float snowAltDeg,
                            uint8_t layer, Rng& rng, float phaseOffset) {
    const float kTAU = 6.28318530718f;
    const float kDeg = 3.14159265358979323846f / 180.0f;

    std::vector<float> peakZ(segs);
    std::vector<float> altDeg(segs);
    for (int i = 0; i < segs; ++i) {
        float th = kTAU * (float)i / (float)segs;
        // Layered periodic mountain profile; snow-capped alpine range gets sharper spires.
        float h = 0.38f
                + 0.24f * std::sin(th * 3.0f + phaseOffset)
                + 0.18f * std::cos(th * 7.0f - phaseOffset * 1.4f)
                + 0.14f * std::sin(th * 13.0f + phaseOffset * 2.1f)
                + 0.12f * std::fabs(std::sin(th * 19.0f + phaseOffset * 0.7f));
        if (snowCaps) {
            float spire = std::pow(std::fabs(std::sin(th * 11.0f + phaseOffset * 1.3f)), 1.7f);
            h = h * 0.62f + spire * 0.48f;
        }
        h = gsClamp01(h + rng.range(-0.10f, 0.14f));
        float aDeg = minAltDeg + h * (maxAltDeg - minAltDeg);
        altDeg[i] = aDeg;
        peakZ[i] = radius * std::tan(aDeg * kDeg);
    }

    float baseZ = -radius * 0.035f; // sink well below horizon so no gap ever shows
    float rFront = radius * 0.90f;  // forward base for 3-D faceted slope normals

    for (int i = 0; i < segs; ++i) {
        int j = (i + 1) % segs;
        float th0 = kTAU * (float)i / (float)segs;
        float th1 = kTAU * (float)j / (float)segs;
        float thM = th0 + 0.5f * (kTAU / (float)segs);

        GsVec3 p0{radius * std::cos(th0), radius * std::sin(th0), peakZ[i]};
        GsVec3 p1{radius * std::cos(th1), radius * std::sin(th1), peakZ[j]};
        GsVec3 b0{rFront * std::cos(th0), rFront * std::sin(th0), baseZ};
        GsVec3 b1{rFront * std::cos(th1), rFront * std::sin(th1), baseZ};

        float midFrac = snowCaps ? 0.64f : 0.56f;
        float midZ0 = baseZ + (peakZ[i] - baseZ) * midFrac;
        float midZ1 = baseZ + (peakZ[j] - baseZ) * midFrac;
        float rMid = radius * 0.945f;
        GsVec3 m0{rMid * std::cos(th0), rMid * std::sin(th0), midZ0};
        GsVec3 m1{rMid * std::cos(th1), rMid * std::sin(th1), midZ1};
        // A slightly forward mid-ridge vertex creates faceted sunlit/shadowed mountain faces.
        float ridgeZ = 0.5f * (midZ0 + midZ1) + rng.range(-0.04f, 0.08f) * std::max(peakZ[i], peakZ[j]);
        GsVec3 mC{radius * 0.93f * std::cos(thM), radius * 0.93f * std::sin(thM), ridgeZ};

        float jit = rng.range(-0.03f, 0.03f);
        GsColor cBase{gsClamp01(rockBase.r + jit), gsClamp01(rockBase.g + jit), gsClamp01(rockBase.b + jit)};
        GsColor cMid {gsClamp01(rockMid.r  + jit), gsClamp01(rockMid.g  + jit), gsClamp01(rockMid.b  + jit)};

        // Lower slope
        pushTri(out, b0, b1, mC, cBase, layer);
        pushTri(out, b0, mC, m0, cBase, layer);
        pushTri(out, mC, b1, m1, cBase, layer);

        // Upper slope (snow-capped if tall enough in Alpine scene)
        float avgPeakAlt = 0.5f * (altDeg[i] + altDeg[j]);
        bool isSnow = snowCaps && (avgPeakAlt >= snowAltDeg);
        GsColor cTopL = isSnow ? GsColor{0.93f, 0.95f, 0.98f} : cMid;
        GsColor cTopR = isSnow ? GsColor{0.84f, 0.88f, 0.94f} : GsColor{cMid.r * 0.92f, cMid.g * 0.92f, cMid.b * 0.95f};
        uint8_t topFlags = isSnow ? 1u : 0u;

        pushTri(out, m0, mC, p0, cTopL, layer, topFlags);
        pushTri(out, mC, m1, p1, cTopR, layer, topFlags);
        pushTri(out, mC, p1, p0, isSnow ? GsColor{0.90f, 0.93f, 0.97f} : cMid, layer, topFlags);
    }
}

// Low-poly stylized pine tree: trunk + 3 stacked 4-sided cones (16 triangles total).
inline void addPineTree(std::vector<GroundTri>& out, float x, float y, float baseZ,
                        float height, float radius, const GsColor& foliageCol, float yawRad) {
    const float kHalfPi = 1.57079632679f;
    // Short dark trunk (2 crossed quads = 4 triangles, visible from any azimuth)
    float tw = radius * 0.16f;
    float th = height * 0.24f;
    GsColor trunkCol{0.24f, 0.17f, 0.12f};
    for (int k = 0; k < 2; ++k) {
        float a = yawRad + k * kHalfPi;
        float dx = std::cos(a) * tw, dy = std::sin(a) * tw;
        GsVec3 a0{x - dx, y - dy, baseZ - 0.5f};
        GsVec3 a1{x + dx, y + dy, baseZ - 0.5f};
        GsVec3 b1{x + dx, y + dy, baseZ + th};
        GsVec3 b0{x - dx, y - dy, baseZ + th};
        pushTri(out, a0, a1, b1, trunkCol, GL_Props);
        pushTri(out, a0, b1, b0, trunkCol, GL_Props);
    }

    // 3 stacked 4-sided pyramid tiers
    const float tierZ0[3] = {0.18f, 0.44f, 0.68f};
    const float tierZ1[3] = {0.60f, 0.82f, 1.00f};
    const float tierR[3]  = {1.00f, 0.78f, 0.52f};
    for (int t = 0; t < 3; ++t) {
        float z0 = baseZ + height * tierZ0[t];
        float z1 = baseZ + height * tierZ1[t];
        float r  = radius * tierR[t];
        float rot = yawRad + t * 0.52f;
        GsVec3 apex{x, y, z1};
        float shade = 0.88f + 0.12f * (float)t;
        GsColor col{gsClamp01(foliageCol.r * shade), gsClamp01(foliageCol.g * shade), gsClamp01(foliageCol.b * shade)};
        for (int s = 0; s < 4; ++s) {
            float a0 = rot + s * kHalfPi;
            float a1 = rot + (s + 1) * kHalfPi;
            GsVec3 p0{x + std::cos(a0) * r, y + std::sin(a0) * r, z0};
            GsVec3 p1{x + std::cos(a1) * r, y + std::sin(a1) * r, z0};
            pushTri(out, p0, p1, apex, col, GL_Props, 2u);
        }
    }
}

// Low-poly broadleaf/deciduous forest tree (trunk + 2 faceted octahedron crowns, 20 tris).
inline void addLeafyTree(std::vector<GroundTri>& out, float x, float y, float baseZ,
                         float height, float radius, const GsColor& foliageCol, float yawRad) {
    const float kHalfPi = 1.57079632679f;
    float tw = radius * 0.18f;
    float th = height * 0.42f;
    GsColor trunkCol{0.28f, 0.21f, 0.15f};
    for (int k = 0; k < 2; ++k) {
        float a = yawRad + k * kHalfPi;
        float dx = std::cos(a) * tw, dy = std::sin(a) * tw;
        GsVec3 a0{x - dx, y - dy, baseZ - 0.5f};
        GsVec3 a1{x + dx, y + dy, baseZ - 0.5f};
        GsVec3 b1{x + dx, y + dy, baseZ + th};
        GsVec3 b0{x - dx, y - dy, baseZ + th};
        pushTri(out, a0, a1, b1, trunkCol, GL_Props);
        pushTri(out, a0, b1, b0, trunkCol, GL_Props);
    }

    auto addCrown = [&](float cx, float cy, float cz, float rx, float rz, float rot, const GsColor& col) {
        GsVec3 top{cx, cy, cz + rz};
        GsVec3 bot{cx, cy, cz - rz * 0.7f};
        for (int s = 0; s < 4; ++s) {
            float a0 = rot + s * kHalfPi;
            float a1 = rot + (s + 1) * kHalfPi;
            GsVec3 p0{cx + std::cos(a0) * rx, cy + std::sin(a0) * rx, cz};
            GsVec3 p1{cx + std::cos(a1) * rx, cy + std::sin(a1) * rx, cz};
            pushTri(out, p0, p1, top, col, GL_Props, 2u);
            pushTri(out, p1, p0, bot, GsColor{col.r * 0.82f, col.g * 0.82f, col.b * 0.85f}, GL_Props, 2u);
        }
    };
    addCrown(x, y, baseZ + height * 0.58f, radius * 1.05f, height * 0.28f, yawRad, foliageCol);
    addCrown(x + std::cos(yawRad) * radius * 0.25f,
             y + std::sin(yawRad) * radius * 0.25f,
             baseZ + height * 0.78f, radius * 0.78f, height * 0.24f, yawRad + 0.78f,
             {gsClamp01(foliageCol.r * 1.12f), gsClamp01(foliageCol.g * 1.10f), gsClamp01(foliageCol.b * 1.05f)});
}

// Low-poly rock/boulder half-embedded in terrain (10 triangles).
inline void addBoulder(std::vector<GroundTri>& out, float x, float y, float baseZ,
                       float rx, float ry, float rz, const GsColor& col, Rng& rng) {
    const float kTAU = 6.28318530718f;
    const int n = 5;
    GsVec3 ring[5];
    GsVec3 mid[5];
    float rot = rng.range(0.0f, kTAU);
    for (int i = 0; i < n; ++i) {
        float a = rot + kTAU * (float)i / (float)n;
        float s = rng.range(0.80f, 1.18f);
        ring[i] = {x + std::cos(a) * rx * s, y + std::sin(a) * ry * s, baseZ - 0.15f};
        mid[i]  = {x + std::cos(a + 0.2f) * rx * 0.65f * s,
                   y + std::sin(a + 0.2f) * ry * 0.65f * s,
                   baseZ + rz * rng.range(0.55f, 0.85f)};
    }
    GsVec3 top{x + rng.range(-rx * 0.15f, rx * 0.15f),
               y + rng.range(-ry * 0.15f, ry * 0.15f),
               baseZ + rz};
    for (int i = 0; i < n; ++i) {
        int j = (i + 1) % n;
        float jv = rng.range(-0.04f, 0.04f);
        GsColor c1{gsClamp01(col.r + jv), gsClamp01(col.g + jv), gsClamp01(col.b + jv)};
        GsColor c2{gsClamp01(col.r * 0.88f + jv), gsClamp01(col.g * 0.88f + jv), gsClamp01(col.b * 0.88f + jv)};
        pushTri(out, ring[i], ring[j], mid[j], c2, GL_Props);
        pushTri(out, ring[i], mid[j], mid[i], c2, GL_Props);
        pushTri(out, mid[i], mid[j], top, c1, GL_Props);
    }
}

inline void addClouds(std::vector<CloudCluster>& out, int sceneId, Rng& rng) {
    if (sceneId == GS_Blank) return;
    int count = (sceneId == GS_Alpine) ? 16 : 10;
    for (int i = 0; i < count; ++i) {
        CloudCluster cl;
        cl.azDeg = (360.0f / (float)count) * (float)i + rng.range(-10.0f, 10.0f);
        if (sceneId == GS_Alpine) {
            // Fluffy cumulus clusters
            cl.altDeg = rng.range(7.0f, 26.0f);
            cl.opacity = rng.range(0.55f, 0.82f);
            int np = 5;
            for (int p = 0; p < np; ++p) {
                float u = ((float)p / (float)(np - 1)) - 0.5f;
                CloudPuff pf;
                pf.azOffsetDeg  = u * rng.range(5.0f, 8.5f);
                pf.altOffsetDeg = (1.0f - 2.2f * u * u) * rng.range(0.8f, 2.0f);
                pf.rxDeg = rng.range(1.8f, 3.4f) * (1.15f - std::fabs(u) * 0.5f);
                pf.ryDeg = pf.rxDeg * rng.range(0.52f, 0.72f);
                pf.shade = gsClamp01(0.15f + std::fabs(u) * 0.35f + (p == 0 || p == np - 1 ? 0.2f : 0.0f));
                cl.puffs.push_back(pf);
            }
        } else if (sceneId == GS_Meadow) {
            // Soft stylized clouds
            cl.altDeg = rng.range(9.0f, 28.0f);
            cl.opacity = rng.range(0.32f, 0.52f);
            for (int p = 0; p < 3; ++p) {
                float u = (float)p - 1.0f;
                CloudPuff pf;
                pf.azOffsetDeg  = u * rng.range(2.6f, 4.2f);
                pf.altOffsetDeg = (1.0f - std::fabs(u) * 0.6f) * 0.6f;
                pf.rxDeg = rng.range(2.2f, 3.8f) * (1.0f - std::fabs(u) * 0.25f);
                pf.ryDeg = pf.rxDeg * 0.36f;
                pf.shade = 0.25f + std::fabs(u) * 0.2f;
                cl.puffs.push_back(pf);
            }
        } else {
            // GS_PineNight: thin wispy horizon clouds
            cl.altDeg = rng.range(4.5f, 16.0f);
            cl.opacity = rng.range(0.24f, 0.42f);
            for (int p = 0; p < 3; ++p) {
                float u = (float)p - 1.0f;
                CloudPuff pf;
                pf.azOffsetDeg  = u * rng.range(3.5f, 6.0f);
                pf.altOffsetDeg = rng.range(-0.4f, 0.5f);
                pf.rxDeg = rng.range(3.5f, 6.2f);
                pf.ryDeg = pf.rxDeg * 0.18f;
                pf.shade = 0.45f;
                cl.puffs.push_back(pf);
            }
        }
        out.push_back(std::move(cl));
    }
}

} // namespace detail

inline GroundSceneMesh BuildGroundScene(int sceneId) {
    sceneId = ClampGroundScene(sceneId);
    GroundSceneMesh mesh;
    mesh.id = sceneId;
    mesh.eyeHeight = 2.2f;

    const uint32_t seeds[GS_Count] = {0x13579BDFu, 0x2468ACE1u, 0x31415927u, 0x27182819u};
    detail::Rng rng(seeds[sceneId]);
    const float kTAU = 6.28318530718f;

    // 1. Ground terrain
    detail::addTerrainMesh(mesh.tris, sceneId, rng);

    if (sceneId == GS_Blank) {
        return mesh;
    }

    // 2. Distant mountain ridges
    if (sceneId == GS_Meadow) {
        detail::addMountainRing(mesh.tris, 1550.0f, 76, 3.6f, 8.2f,
                                {0.26f, 0.28f, 0.40f}, {0.32f, 0.34f, 0.46f},
                                false, 99.0f, GL_FarMountain, rng, 0.7f);
        detail::addMountainRing(mesh.tris, 860.0f, 64, 2.0f, 5.4f,
                                {0.21f, 0.25f, 0.35f}, {0.26f, 0.30f, 0.40f},
                                false, 99.0f, GL_MidMountain, rng, 2.1f);
    } else if (sceneId == GS_Alpine) {
        detail::addMountainRing(mesh.tris, 1450.0f, 84, 4.2f, 11.2f,
                                {0.30f, 0.35f, 0.44f}, {0.38f, 0.43f, 0.52f},
                                true, 6.2f, GL_FarMountain, rng, 1.2f);
        detail::addMountainRing(mesh.tris, 740.0f, 64, 2.0f, 5.2f,
                                {0.17f, 0.28f, 0.20f}, {0.22f, 0.33f, 0.24f},
                                false, 99.0f, GL_MidMountain, rng, 3.5f);
    } else if (sceneId == GS_PineNight) {
        detail::addMountainRing(mesh.tris, 1480.0f, 76, 3.2f, 8.6f,
                                {0.19f, 0.22f, 0.29f}, {0.24f, 0.27f, 0.34f},
                                false, 99.0f, GL_FarMountain, rng, 1.9f);
        detail::addMountainRing(mesh.tris, 820.0f, 60, 1.8f, 4.8f,
                                {0.15f, 0.18f, 0.24f}, {0.19f, 0.22f, 0.28f},
                                false, 99.0f, GL_MidMountain, rng, 0.3f);
    }

    // 3. Trees & rocks
    if (sceneId == GS_Meadow) {
        const int nTrees = 68;
        for (int i = 0; i < nTrees; ++i) {
            float th = (kTAU * (float)i / (float)nTrees) + rng.range(-0.04f, 0.04f);
            float r = rng.range(48.0f, 155.0f);
            float z = detail::meadowHeight(r, th, sceneId);
            float h = rng.range(7.0f, 15.0f);
            float rad = h * rng.range(0.24f, 0.33f);
            GsColor col{rng.range(0.12f, 0.19f), rng.range(0.24f, 0.34f), rng.range(0.12f, 0.17f)};
            detail::addPineTree(mesh.tris, r * std::cos(th), r * std::sin(th), z, h, rad, col, rng.range(0.0f, kTAU));
        }
    } else if (sceneId == GS_Alpine) {
        const int nTrees = 84;
        for (int i = 0; i < nTrees; ++i) {
            float th = (kTAU * (float)i / (float)nTrees) + rng.range(-0.03f, 0.03f);
            // Push trees slightly further back in the 4 valley openings so snow peaks stay framed.
            float valley = 0.5f - 0.5f * std::cos(th * 4.0f + 0.4f); // 0 in valley, 1 on flanks
            float r = (valley < 0.22f) ? rng.range(85.0f, 160.0f) : rng.range(34.0f, 125.0f);
            float z = detail::meadowHeight(r, th, sceneId);
            float h = rng.range(8.5f, 17.5f) * (0.85f + 0.30f * valley);
            float rad = h * rng.range(0.25f, 0.36f);
            if (rng.next01() < 0.55f) {
                GsColor col{rng.range(0.14f, 0.22f), rng.range(0.30f, 0.42f), rng.range(0.12f, 0.18f)};
                detail::addPineTree(mesh.tris, r * std::cos(th), r * std::sin(th), z, h, rad, col, rng.range(0.0f, kTAU));
            } else {
                GsColor col{rng.range(0.18f, 0.28f), rng.range(0.36f, 0.48f), rng.range(0.14f, 0.20f)};
                detail::addLeafyTree(mesh.tris, r * std::cos(th), r * std::sin(th), z, h, rad, col, rng.range(0.0f, kTAU));
            }
        }
        // Mossy meadow-edge boulders
        for (int i = 0; i < 18; ++i) {
            float th = rng.range(0.0f, kTAU);
            float r = rng.range(16.0f, 46.0f);
            float z = detail::meadowHeight(r, th, sceneId);
            float s = rng.range(0.55f, 1.45f);
            GsColor col{rng.range(0.34f, 0.42f), rng.range(0.36f, 0.44f), rng.range(0.33f, 0.40f)};
            detail::addBoulder(mesh.tris, r * std::cos(th), r * std::sin(th), z, s * 1.2f, s * 0.9f, s * 0.7f, col, rng);
        }
    } else if (sceneId == GS_PineNight) {
        const int nTrees = 88;
        for (int i = 0; i < nTrees; ++i) {
            float th = (kTAU * (float)i / (float)nTrees) + rng.range(-0.03f, 0.03f);
            float r = rng.range(42.0f, 130.0f);
            float z = detail::meadowHeight(r, th, sceneId);
            float h = rng.range(8.0f, 18.0f);
            float rad = h * rng.range(0.20f, 0.28f); // sleek spiky conifers
            GsColor col{rng.range(0.10f, 0.16f), rng.range(0.20f, 0.28f), rng.range(0.12f, 0.18f)};
            detail::addPineTree(mesh.tris, r * std::cos(th), r * std::sin(th), z, h, rad, col, rng.range(0.0f, kTAU));
        }
        // Scattered foreground & midground rocks
        for (int i = 0; i < 32; ++i) {
            float th = rng.range(0.0f, kTAU);
            float r = rng.range(7.5f, 44.0f);
            float z = detail::meadowHeight(r, th, sceneId);
            float s = rng.range(0.45f, 1.35f);
            GsColor col{rng.range(0.32f, 0.44f), rng.range(0.34f, 0.45f), rng.range(0.37f, 0.48f)};
            detail::addBoulder(mesh.tris, r * std::cos(th), r * std::sin(th), z, s * 1.3f, s * 0.95f, s * 0.65f, col, rng);
        }
    }

    // 4. Sky clouds
    detail::addClouds(mesh.clouds, sceneId, rng);

    return mesh;
}

// ---------------------------------------------------------------------------
//  Ground-view visual body magnification & fixed-horizon camera anchor
// ---------------------------------------------------------------------------
// Visual magnification factor for Sun/Moon discs and relative eclipse offsets
// in the ground view. Keeps discs readable at wide FOV while returning smoothly
// to 1.0 (true angular size) when zoomed in (<= 9 deg FOV).
inline float ComputeGroundBodyScale(float fovDeg, bool enabled) {
    if (!enabled) return 1.0f;
    constexpr float kRefFovDeg = 9.0f;
    constexpr float kMaxScale  = 18.0f;
    if (!(fovDeg > kRefFovDeg)) return 1.0f;
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    double clampedFov = fovDeg > 120.0f ? 120.0 : (double)fovDeg;
    double tanHalf = std::tan(clampedFov * 0.5 * kDeg);
    double tanRef  = std::tan(kRefFovDeg * 0.5 * kDeg);
    float scale = (float)(tanHalf / tanRef);
    if (scale < 1.0f) return 1.0f;
    if (scale > kMaxScale) return kMaxScale;
    return scale;
}

// Anchors the observer's horizontal camera orientation (azimuth/altitude) when
// entering ground view, changing eclipse/observer, or explicitly recentring.
// During playback the anchor stays fixed so the ground, trees, and mountains
// never drift or rotate as simulation time advances; only the sky moves.
struct GroundCameraAnchor {
    bool   valid = false;
    int    eclipseIndex = -1;
    bool   bestSeat = true;
    double observerLon = 0.0;
    double observerLat = 0.0;
    double baseAzDeg = 180.0;
    double baseAltDeg = 30.0;
};

inline bool GroundAnchorNeedsReset(const GroundCameraAnchor& a,
                                   int eclipseIndex, bool bestSeat,
                                   double lon, double lat) {
    return !a.valid || a.eclipseIndex != eclipseIndex || a.bestSeat != bestSeat ||
           std::fabs(a.observerLon - lon) > 1e-4 ||
           std::fabs(a.observerLat - lat) > 1e-4;
}

inline void ComputeGroundViewOrientation(const GroundCameraAnchor& anchor,
                                         float lookYawDeg, float lookPitchDeg,
                                         double& outViewAz, double& outViewAlt) {
    outViewAz  = anchor.baseAzDeg + (double)lookYawDeg;
    outViewAlt = anchor.baseAltDeg + (double)lookPitchDeg;
    if (outViewAlt < -89.8) outViewAlt = -89.8;
    if (outViewAlt >  89.8) outViewAlt =  89.8;
}

} // namespace sx

#endif
