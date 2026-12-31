// OpenGL renderer: draws the solar system to an off-screen FBO.
// Planets use real OBJ meshes loaded from resources/; falls back to a
// procedural UV sphere when a mesh is not available (e.g. Pluto).
// A secondary FBO renders a 3-D moon-phase view.
#ifndef SXWNL_GUI_RENDERER_H
#define SXWNL_GUI_RENDERER_H

#include "camera.h"
#include "scene.h"
#include "objloader.h"
#include "../eph/eclipse.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace sx {

struct RenderOptions {
    bool showOrbits  = true;
    bool showLabels  = true;
    bool showMoon    = true;
    bool showEarthAxis = true;   // draw Earth's rotation axis
    bool showGravityGrid = true; // relativistic gravity-well visualization
    bool showAsteroids = true;
    bool showSolarFlames = true;
    float gravityGridDensity = 2.0f;
    float gravityGridCurvature = 1.2f;
    float bg[3]      = {0.02f, 0.02f, 0.05f};
    // Real Hipparcos star background (default) or the old random star field.
    bool realStars = true;
    // 0: bright stars (<=5.0), 1: naked eye (<=6.5, default), 2: deep (<=8.0), 3: all.
    int  starDensity = 1;
    // Milky Way panorama behind the stars (3-D view).
    bool  milkyWay = true;
    float milkyWayBrightness = 1.0f;
    // Constellation stick figures in the 3-D view.
    bool constellationLines = true;
};

// Eclipse geometry laid into the solar-system scene: the shadow cone from
// whichever body is doing the occulting, the shadow it lands on the other, and
// the limit map drawn straight onto the 3-D Earth. Everything here is optional
// and additive, so the normal orbital view is unchanged when it is off.
struct EclipseSceneOverlay {
    bool active = false;
    bool solar  = true;      // solar: Moon shadows Earth. lunar: Earth shadows Moon.
    double jdTd = 0.0;       // current time, for picking the shadow position
    const std::vector<EclipsePathSample>* path = nullptr;
    const EclipseLimits* limits = nullptr;
    bool showCones  = true;
    bool showCurves = true;
    // Presentation mode for studying the geometry. Everything that is not the
    // Sun-Moon-Earth line is taken out of the frame, the Moon is moved onto the
    // true shadow axis, and the Moon's orbit is drawn against the ecliptic so
    // the 5-degree tilt that decides whether there is an eclipse at all is
    // visible. Off, the overlay is purely additive as before.
    bool focus = false;
    // Where to put the Moon along the true axis, in Earth radii. The real 60
    // does not fit in a frame that also shows a recognisable Earth; the axis
    // and the footprint stay exact, only this distance is compressed.
    float focusMoonRadii = 12.0f;
    // How deep the Moon sits in Earth's shadow, 0 = clear, 1 = fully umbral.
    // Computed by the caller from lunarShadowGeometry(); the renderer only
    // dims by it.
    float lunarShade = 0.0f;
    // Earth's umbra and penumbra where the Moon is, in Moon radii. The engine
    // gives all three as angular radii from Earth, so the ratios are exact and
    // carry the one number a lunar eclipse turns on: how much bigger than the
    // Moon the shadow it is crossing happens to be this time.
    float lunarUmbraMoonR    = 0.0f;
    float lunarPenumbraMoonR = 0.0f;
};

// How the Moon itself is turned, as opposed to how it is lit. With real off
// the body sits square to the camera showing the mean near side, which is the
// textbook picture; with it on, the sub-Earth point and the pole's screen angle
// come from Scene and the view matches the sky.
struct MoonOrientation {
    bool  real         = false;
    float librationLon = 0.0f;   // selenographic longitude facing Earth
    float librationLat = 0.0f;   // and its latitude
    float axisScreen   = 0.0f;   // pole direction, deg clockwise from up
};

class Renderer {
public:
    bool init();
    void shutdown();

    // Load planet OBJ (resources/planet/8k-solar-system.obj),
    // moon OBJ (resources/moon/Moon2K.obj), and all textures.
    // onProgress, when set, is called before each mesh/texture with a 0..1
    // fraction and a short stage label. Decoding the 8K planet textures takes
    // seconds on a phone, so the Android splash screen uses this to show what
    // it is doing instead of holding a black screen. Desktop passes nothing.
    using ProgressFn = std::function<void(float, const char*)>;
    void loadModels(const std::string& resourceDir,
                    const ProgressFn& onProgress = ProgressFn());

    // Resize the main off-screen render target. Safe to call every frame.
    void resize(int w, int h);

    // Render the solar system scene to the main FBO.
    void render(const Scene& scene, const gx::OrbitCamera& cam,
                const RenderOptions& opt,
                const EclipseSceneOverlay* eclipse = nullptr);

    // Render the moon to the moon-phase FBO. elongDeg is the moon-sun
    // elongation in [0, 360).
    // limbAngleDeg alone says which limb is lit (clockwise from screen-up,
    // the same angle the 2-D disk is drawn with); the elongation only sets
    // how much. orient says how the body itself is turned under that light.
    void renderMoonPhase(float elongDeg, float limbAngleDeg,
                         float yawDeg, float pitchDeg,
                         const MoonOrientation& orient);

    // Render a textured Earth globe with eclipse path to the eclipse-globe FBO.
    // yawDeg/pitchDeg drive camera orientation; showBoundaries toggles admin borders.
    void renderEclipseGlobe(float yawDeg, float pitchDeg,
                             const std::vector<EclipsePathSample>& path,
                             double jdTd, bool showBoundaries,
                             const EclipseLimits* limits = nullptr);

    // Load world boundary polylines from resources/world_b.bin.
    // Called automatically by loadModels(); safe to call again if file was added later.
    void loadWorldBoundaries(const std::string& resourceDir);

    // Returns true if world_b.bin was loaded successfully.
    bool hasBoundaries() const { return boundaryAvail_; }

    // CPU-side copy of the boundary line segments, as lon/lat degree quads
    // (lonA, latA, lonB, latB per segment). Lets the 2-D fallback globe draw
    // the same layer the GL path renders from its VAO.
    const std::vector<float>& boundarySegments() const { return boundaryLonLat_; }

    // Main FBO color texture (for ImGui::Image in the 3-D viewport).
    unsigned int colorTexture() const { return colorTex_; }

    // Moon-phase FBO color texture, y-flipped like main FBO.
    unsigned int moonPhaseTex() const { return moonPhaseTex_; }

    // Eclipse-globe FBO color texture (y-flip when displaying with ImGui::Image).
    unsigned int eclipseGlobeTex() const { return eclipseGlobeTex_; }

    int width()  const { return w_; }
    int height() const { return h_; }

    // VP matrix used for the last render() call (for label projection).
    const gx::Mat4& viewProj() const { return viewProj_; }

    // Resource loading status (for debug overlay).
    int loadedMeshes()   const { return loadedMeshes_; }
    int loadedTextures() const { return loadedTextures_; }

    // GL texture of the Milky Way panorama (0 if unavailable).
    unsigned int milkyWayTexture() const { return milkyTex_; }

private:
    // FBO helpers.
    void ensureFBO();
    void ensureMoonPhaseFBO();
    void ensureEclipseGlobeFBO();

    // Texture loading. rgba=false loads as RGB; rgba=true loads as RGBA.
    unsigned int loadTexFile(const char* path, bool rgba = false);

#ifdef __EMSCRIPTEN__
    // Async MEMFS callbacks used by the wasm build (textures stay on HTTP).
    static void wasmOnPlanet(bool ok, void* user);
    static void wasmOnMoon(bool ok, void* user);
    static void wasmOnBounds(bool ok, void* user);
#endif

    // Main scene FBO.
    unsigned int fbo_ = 0, colorTex_ = 0, depthRbo_ = 0;
    int w_ = 16, h_ = 16;
    bool fboDirty_ = true;

    // Moon-phase FBO (fixed square render target).
    unsigned int moonPhaseFBO_ = 0, moonPhaseTex_ = 0, moonPhaseDepth_ = 0;
    static const int kMoonPhaseSize = 512;

    // Eclipse-globe FBO (fixed square render target).
    unsigned int eclipseGlobeFBO_ = 0, eclipseGlobeTex_ = 0, eclipseGlobeDepth_ = 0;
    static const int kEclipseGlobeSize = 512;

    // World administrative boundary lines (from resources/world_b.bin).
    unsigned int boundaryVAO_ = 0, boundaryVBO_ = 0;
    int          boundaryVertCount_ = 0;
    bool         boundaryAvail_     = false;
    std::vector<float> boundaryLonLat_;  // lon/lat degrees, 4 floats per segment

    // Fallback UV sphere (pos+nrm+uv, 8 floats/vertex).
    unsigned int sphereVAO_ = 0, sphereVBO_ = 0, sphereEBO_ = 0;
    int sphereIndexCount_ = 0;

    // Orbit line VAO (pos only, 3 floats/vertex).
    unsigned int lineVAO_ = 0, lineVBO_ = 0;

    // Star-field VAO: pos(3)+size(1)+brightness(1) = 5 floats/star.
    unsigned int starVAO_ = 0, starVBO_ = 0;
    int starCount_ = 0;

    // Hipparcos background: dir(3)+corner(2)+size px(1)+brightness(1)+rgb(3).
    unsigned int hipStarProg_ = 0;

    // Milky Way panorama + constellation lines (3-D view).
    unsigned int milkyProg_ = 0;
    unsigned int milkyVAO_ = 0;
    unsigned int milkyTex_ = 0;
    unsigned int conLineProg_ = 0;
    unsigned int conLineVAO_ = 0, conLineVBO_ = 0;
    int conLineVerts_ = 0;
    void drawMilkyWay(const Scene& scene, const gx::Mat4& vp, const gx::OrbitCamera& cam,
                      const RenderOptions& opt);
    void drawConstellationLines(const Scene& scene, const gx::Mat4& vp, const RenderOptions& opt);
    unsigned int hipStarVAO_ = 0, hipStarVBO_ = 0;
    int hipStarCount_ = 0;
    int hipStarCum_[4] = {0, 0, 0, 0};  // stars within each density limit

    // Asteroid belt VAO: pos(3)+size(1)+brightness(1) = 5 floats/particle.
    unsigned int asteroidVAO_ = 0, asteroidVBO_ = 0;

    // Solar flame particles: pos(3)+size(1)+heat(1)+alpha(1).
    unsigned int flameVAO_ = 0, flameVBO_ = 0;

    // Shader programs.
    unsigned int litProg_  = 0;   // Blinn-Phong planet (optional texture)
    unsigned int sunProg_  = 0;   // emissive sun (optional texture)
    unsigned int ringProg_ = 0;   // two-sided, alpha from texture
    unsigned int lineProg_ = 0;   // flat-color orbit lines
    unsigned int starProg_ = 0;   // GL_POINTS star field
    unsigned int flameProg_ = 0;  // additive solar flame particles
    unsigned int atmProg_  = 0;   // Fresnel atmosphere rim (Earth / Venus)

    // OBJ meshes keyed by material name.
    std::map<std::string, GpuMesh> objMeshes_; // planet OBJ groups
    GpuMesh moonMesh_;                         // Moon2K.obj

    // Textures keyed by material name.
    std::map<std::string, unsigned int> materialTextures_;

    // 1x1 white dummy texture, bound to unit 0 when no real texture exists.
    unsigned int dummyTex_ = 0;

    // Cached VP matrix.
    gx::Mat4 viewProj_;

    // Loading status (for debug overlay).
    int loadedMeshes_   = 0;
    int loadedTextures_ = 0;
};

} // namespace sx
#endif
