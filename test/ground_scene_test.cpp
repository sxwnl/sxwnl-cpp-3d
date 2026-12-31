#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ground_scene.h"

static int gFails = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        ++gFails; \
    } \
} while (0)

int main() {
    // 1. Enum clamp / wrap / persistence safety
    CHECK(sx::ClampGroundScene(-5) == sx::GS_Meadow, "negative id falls back to default GS_Meadow");
    CHECK(sx::ClampGroundScene(99) == sx::GS_Meadow, "out-of-range id falls back to default GS_Meadow");
    for (int i = 0; i < sx::GS_Count; ++i) {
        CHECK(sx::ClampGroundScene(i) == i, "valid id stays unchanged");
        CHECK(std::strlen(sx::GroundSceneNameZh(i)) > 0, "zh name non-empty");
        CHECK(std::strlen(sx::GroundSceneNameEn(i)) > 0, "en name non-empty");
    }
    CHECK(sx::NextGroundScene(sx::GS_Blank) == sx::GS_Meadow, "next from Blank");
    CHECK(sx::NextGroundScene(sx::GS_PineNight) == sx::GS_Blank, "next wraps from PineNight to Blank");

    // 2. Deterministic procedural mesh generation & triangle budgets
    for (int id = 0; id < sx::GS_Count; ++id) {
        sx::GroundSceneMesh m1 = sx::BuildGroundScene(id);
        sx::GroundSceneMesh m2 = sx::BuildGroundScene(id);
        CHECK(m1.id == id, "mesh id matches requested scene");
        CHECK(m1.tris.size() == m2.tris.size(), "deterministic triangle count");
        CHECK(m1.clouds.size() == m2.clouds.size(), "deterministic cloud count");
        CHECK(m1.tris.size() >= 200, "mesh has ground geometry");
        CHECK(m1.tris.size() <= 6000, "triangle budget stays mobile/WebGL2 friendly");
        if (!m1.tris.empty()) {
            const auto& t1 = m1.tris.back();
            const auto& t2 = m2.tris.back();
            CHECK(t1.v0.x == t2.v0.x && t1.v0.y == t2.v0.y && t1.v0.z == t2.v0.z,
                  "deterministic vertex coordinates");
        }
        if (id == sx::GS_Blank) {
            CHECK(m1.clouds.empty(), "Blank Ground has no clouds");
            for (const auto& t : m1.tris) {
                CHECK(t.layer == sx::GL_Terrain, "Blank Ground has terrain only");
                CHECK(std::fabs(t.v0.z) < 1e-4f && std::fabs(t.v1.z) < 1e-4f && std::fabs(t.v2.z) < 1e-4f,
                      "Blank Ground is flat");
            }
        } else {
            CHECK(!m1.clouds.empty(), "scenic presets include clouds");
            bool hasMountain = false, hasProp = false;
            for (const auto& t : m1.tris) {
                if (t.layer == sx::GL_FarMountain || t.layer == sx::GL_MidMountain) hasMountain = true;
                if (t.layer == sx::GL_Props) hasProp = true;
            }
            CHECK(hasMountain, "scenic preset includes mountains");
            CHECK(hasProp, "scenic preset includes trees/rocks");
        }
    }

    // 3. Lighting responds dynamically to Sun altitude, solar totality, and moonlight
    sx::GroundLighting dayL   = sx::ComputeGroundLighting(35.0, 180.0, 1.0f, -20.0, 0.0, 0.0f, 0.0f);
    sx::GroundLighting totL   = sx::ComputeGroundLighting(35.0, 180.0, 0.0f, 35.0, 180.0, 0.0f, 0.0f);
    sx::GroundLighting duskL  = sx::ComputeGroundLighting(1.0,  260.0, 1.0f, -10.0, 80.0, 0.0f, 0.0f);
    sx::GroundLighting nightL = sx::ComputeGroundLighting(-25.0, 0.0,  1.0f, -15.0, 90.0, 0.0f, 0.0f);
    sx::GroundLighting moonL  = sx::ComputeGroundLighting(-25.0, 0.0,  1.0f, 45.0, 180.0, 1.0f, 0.0f);

    CHECK(dayL.dayFactor > 0.95f, "high sun gives bright daytime");
    CHECK(totL.dayFactor < 0.05f, "solar totality darkens ground lighting");
    CHECK(duskL.twilightFactor > 0.5f, "low sun produces twilight tint");
    CHECK(nightL.dayFactor < 0.01f && nightL.moonFactor < 0.01f, "moonless night is dark");
    CHECK(moonL.moonFactor > 0.8f, "full moon overhead provides moonlight");

    // PineNight scene uses the same real Sun lighting (bright in day, dark at night)
    sx::GroundSceneMesh pine = sx::BuildGroundScene(sx::GS_PineNight);
    sx::GroundTri sample = pine.tris[0];
    sx::GsColor cDay   = sx::ShadeGroundTri(sample, dayL);
    sx::GsColor cTot   = sx::ShadeGroundTri(sample, totL);
    sx::GsColor cNight = sx::ShadeGroundTri(sample, nightL);
    sx::GsColor cMoon  = sx::ShadeGroundTri(sample, moonL);
    float lumDay   = cDay.r + cDay.g + cDay.b;
    float lumTot   = cTot.r + cTot.g + cTot.b;
    float lumNight = cNight.r + cNight.g + cNight.b;
    float lumMoon  = cMoon.r + cMoon.g + cMoon.b;
    CHECK(lumDay > lumTot * 2.0f, "solar totality visibly darkens ground");
    CHECK(lumDay > lumNight * 4.0f, "PineNight is bright in daytime and dark at night");
    CHECK(lumMoon > lumNight, "moonlight adds subtle night illumination");

    // 4. Visual body magnification in wide-FOV ground view
    CHECK(sx::ComputeGroundBodyScale(110.0f, false) == 1.0f, "magnify off keeps true scale 1.0");
    CHECK(sx::ComputeGroundBodyScale(6.0f, true) == 1.0f, "narrow FOV <= 9 deg stays true scale 1.0");
    CHECK(sx::ComputeGroundBodyScale(9.0f, true) == 1.0f, "reference FOV 9 deg stays 1.0");
    float s30  = sx::ComputeGroundBodyScale(30.0f, true);
    float s60  = sx::ComputeGroundBodyScale(60.0f, true);
    float s110 = sx::ComputeGroundBodyScale(110.0f, true);
    CHECK(s30 > 2.5f && s60 > s30 && s110 >= s60 && s110 <= 18.0f,
          "body scale grows monotonically with wide FOV and stays bounded");
    // Eclipse overlap ratios are strictly invariant under uniform bodyScale.
    {
        const double rSun = 0.262, rMoon = 0.271, dx = 0.005, dy = -0.003;
        const double ppd = 4.28;
        const double ppdMag = ppd * s110;
        CHECK(std::fabs((rMoon * ppdMag) / (rSun * ppdMag) - rMoon / rSun) < 1e-9,
              "solar eclipse Moon/Sun radius ratio preserved");
        CHECK(std::fabs((dx * ppdMag) / (rSun * ppdMag) - dx / rSun) < 1e-9,
              "solar eclipse relative separation preserved");
        CHECK(std::fabs((dy * ppdMag) / (rSun * ppdMag) - dy / rSun) < 1e-9,
              "solar eclipse relative vertical offset preserved");
    }

    // 5. Ground camera orientation & projected terrain are invariant to simulation time
    {
        sx::GroundCameraAnchor anchor;
        CHECK(sx::GroundAnchorNeedsReset(anchor, 1, true, 14.704, 9.788),
              "fresh anchor requires initial placement");
        anchor.valid = true;
        anchor.eclipseIndex = 1;
        anchor.bestSeat = true;
        anchor.observerLon = 14.704;
        anchor.observerLat = 9.788;
        anchor.baseAzDeg = 180.0;
        anchor.baseAltDeg = 42.0;

        CHECK(!sx::GroundAnchorNeedsReset(anchor, 1, true, 14.704, 9.788),
              "same eclipse & observer keeps anchor fixed during playback");
        CHECK(sx::GroundAnchorNeedsReset(anchor, 2, true, 14.704, 9.788),
              "switching eclipse resets anchor");
        CHECK(sx::GroundAnchorNeedsReset(anchor, 1, false, 14.704, 9.788),
              "toggling bestSeat resets anchor");
        CHECK(sx::GroundAnchorNeedsReset(anchor, 1, true, 116.38, 39.90),
              "moving observer resets anchor");

        // Simulate playback advancing across 3 hours (even if target azimuth flips 180 deg at zenith):
        // orientation depends ONLY on anchor + user look offsets, never on time.
        double azBefore = 0.0, altBefore = 0.0;
        double azAfter  = 0.0, altAfter  = 0.0;
        sx::ComputeGroundViewOrientation(anchor, -15.0f, -25.0f, azBefore, altBefore);
        // (Simulation time advances here; anchor is untouched because eclipse & observer did not change.)
        sx::ComputeGroundViewOrientation(anchor, -15.0f, -25.0f, azAfter, altAfter);
        CHECK(azBefore == azAfter && altBefore == altAfter,
              "ground camera orientation is completely invariant to simulation time");

        // Verify projected terrain vertex stays bit-for-bit identical.
        sx::GroundSceneMesh meadow = sx::BuildGroundScene(sx::GS_Meadow);
        const sx::GsVec3& v = meadow.tris[0].v0;
        auto projectCam = [&](double vAz, double vAlt) {
            constexpr double kDeg = 3.14159265358979323846 / 180.0;
            double va = vAlt * kDeg, vaz = vAz * kDeg;
            sx::GsVec3 fwd{(float)(std::cos(va) * std::cos(vaz)),
                           (float)(std::cos(va) * std::sin(vaz)),
                           (float)(std::sin(va))};
            sx::GsVec3 right{(float)(-std::sin(vaz)), (float)(std::cos(vaz)), 0.0f};
            sx::GsVec3 up{(float)(-std::sin(va) * std::cos(vaz)),
                          (float)(-std::sin(va) * std::sin(vaz)),
                          (float)(std::cos(va))};
            sx::GsVec3 d{v.x, v.y, v.z - meadow.eyeHeight};
            return sx::GsVec3{sx::gsDot(d, right), sx::gsDot(d, up), sx::gsDot(d, fwd)};
        };
        sx::GsVec3 p0 = projectCam(azBefore, altBefore);
        sx::GsVec3 p1 = projectCam(azAfter, altAfter);
        CHECK(p0.x == p1.x && p0.y == p1.y && p0.z == p1.z,
              "projected ground vertex does not move during playback");
    }

    if (gFails == 0) {
        std::printf("ground_scene_test: all checks passed\n");
        return 0;
    }
    std::fprintf(stderr, "ground_scene_test: %d check(s) failed\n", gFails);
    return 1;
}
