#include "ground_view.h"
#include "ground_scene.h"
#include "star_catalog.h"
#include "sky_atlas.h"
#include "star_selection.h"
#include "milky_tone.h"
#include "sky_data.h"
#include "gles/gl_compat.h"
#if !defined(SXWNL_USE_GLES)
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"

#include "../eph/eph0.h"
#include "../eph/sky_view.h"
#include "../mylib/tool.h"

namespace sx {

namespace {

const double kPI  = 3.14159265358979323846;
const double kJ2K = 2451545.0;

double deg2rad(double d) { return d * kPI / 180.0; }
float  clamp01f(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// ---------------------------------------------------------------------------
//  Projection
// ---------------------------------------------------------------------------
// Gnomonic, the way a camera sees: straight lines in the sky stay straight on
// screen. Two things fall out of that and are worth the choice on their own -
// the horizon is a great circle, so it is one horizontal line however high the
// Sun is, and the zenith is always straight up, which is how a person standing
// there holds their head.
struct SkyProjection {
    ImVec2 centre{};
    float  k = 100.0f;      // pixels per unit of tangent
    double viewAz = 0.0;    // degrees
    double viewAlt = 0.0;

    // Pixels per degree near the middle of the field. Discs and separations are
    // fractions of a degree, so this linear scale is exact enough for them
    // while the projection above carries the wide geometry.
    float pxPerDeg() const { return (float)(k * kPI / 180.0); }

    ImVec2 project(double azDeg, double altDeg) const {
        double a = deg2rad(altDeg), z = deg2rad(azDeg);
        double vx = std::cos(a) * std::cos(z), vy = std::cos(a) * std::sin(z), vz = std::sin(a);
        double va = deg2rad(viewAlt), vaz = deg2rad(viewAz);
        double ux = std::cos(va) * std::cos(vaz), uy = std::cos(va) * std::sin(vaz), uz = std::sin(va);
        double rx = -std::sin(vaz), ry = std::cos(vaz);            // right, always horizontal
        double px = -std::sin(va) * std::cos(vaz);                 // up
        double py = -std::sin(va) * std::sin(vaz), pz = std::cos(va);
        double along = vx * ux + vy * uy + vz * uz;
        if (along < 1e-4) along = 1e-4;                            // behind the observer
        double X = (vx * rx + vy * ry) / along;
        double Y = (vx * px + vy * py + vz * pz) / along;
        return ImVec2(centre.x + (float)(X * k), centre.y - (float)(Y * k));
    }

    // The horizon is a great circle and `right` is horizontal, so its image is
    // the single screen row below.
    float horizonY() const { return centre.y + (float)(std::tan(deg2rad(viewAlt)) * k); }

    // Where a compass bearing meets that row.
    float azimuthX(double azDeg) const {
        double d = deg2rad(azDeg - viewAz);
        double ca = std::cos(deg2rad(viewAlt));
        if (std::fabs(std::cos(d)) < 1e-4 || ca < 1e-6) return centre.x + (d > 0 ? 1e5f : -1e5f);
        return centre.x + (float)(std::tan(d) / ca * k);
    }

    // Altitude of the sky at a screen row, along the centre column.
    double altitudeAtRow(float py) const {
        return viewAlt + std::atan((centre.y - py) / k) * 180.0 / kPI;
    }
};

// ---------------------------------------------------------------------------
//  Colour
// ---------------------------------------------------------------------------
struct RGB { float r = 0, g = 0, b = 0; };

RGB mix(const RGB& a, const RGB& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
ImU32 toCol(const RGB& c, float alpha = 1.0f) {
    auto q = [](float v) { return (int)std::lround(clamp01f(v) * 255.0f); };
    return IM_COL32(q(c.r), q(c.g), q(c.b), q(alpha));
}

// The sky at one altitude. `light` is how much of the Sun is left (the eclipse
// term) and `sunAlt` is where the Sun is (the ordinary day/night term); an
// eclipsed noon and a sunset are not the same sky, so both are kept.
RGB skyColour(double altDeg, double sunAltDeg, float light) {
    float t = clamp01f((float)(altDeg / 55.0));
    RGB day   = mix(RGB{0.66f, 0.77f, 0.90f}, RGB{0.16f, 0.33f, 0.66f}, t);
    RGB night = mix(RGB{0.055f, 0.070f, 0.115f}, RGB{0.012f, 0.018f, 0.045f}, t);
    float sunLight = clamp01f((float)((sunAltDeg + 6.0) / 10.0));
    float L = clamp01f(light * sunLight);
    RGB c = mix(night, day, L);

    // The ring of dusk round the horizon: in totality the sky overhead goes
    // dark while the un-eclipsed air far away still lights the rim, which is
    // the part of the experience no diagram ever shows.
    float rim = std::exp(-(float)std::max(altDeg, 0.0) / 8.0f) * (1.0f - L) * sunLight;
    c.r += 0.46f * rim; c.g += 0.22f * rim; c.b += 0.10f * rim;
    return c;
}

// ---------------------------------------------------------------------------
//  Two discs, and the piece they share
// ---------------------------------------------------------------------------
// The intersection of two discs is convex, so it fills as a convex polygon.
// It is what the eclipsed part of a disc actually is - used for the Moon in
// Earth's shadow, where the shadow has to be cut to the Moon's edge rather
// than painted over the sky beside it.
void addDiscIntersection(ImDrawList* dl, ImVec2 c1, float r1, ImVec2 c2, float r2,
                         ImU32 col, int seg = 64) {
    float dx = c2.x - c1.x, dy = c2.y - c1.y;
    float d = std::sqrt(dx * dx + dy * dy);
    if (r1 <= 0.0f || r2 <= 0.0f) return;
    if (d >= r1 + r2) return;
    if (d <= r2 - r1) { dl->AddCircleFilled(c1, r1, col, seg); return; }
    if (d <= r1 - r2) { dl->AddCircleFilled(c2, r2, col, seg); return; }

    float a = (d * d + r1 * r1 - r2 * r2) / (2.0f * d);
    float h2 = r1 * r1 - a * a;
    float h = h2 > 0.0f ? std::sqrt(h2) : 0.0f;
    ImVec2 base{c1.x + a * dx / d, c1.y + a * dy / d};
    ImVec2 perp{-dy / d, dx / d};
    ImVec2 p1{base.x + perp.x * h, base.y + perp.y * h};
    ImVec2 p2{base.x - perp.x * h, base.y - perp.y * h};

    auto ang = [](ImVec2 c, ImVec2 p) { return std::atan2(p.y - c.y, p.x - c.x); };
    const float TAU = 6.28318530718f;
    dl->PathClear();
    // Arc of the first circle that lies inside the second: the one that passes
    // the point of circle 1 nearest circle 2's centre.
    float a1 = ang(c1, p1), a2 = ang(c1, p2), amid = std::atan2(dy, dx);
    float s1 = a1, e1 = a2;
    auto between = [&](float s, float e, float m) {
        float span = e - s; while (span < 0) span += TAU; while (span > TAU) span -= TAU;
        float rel  = m - s; while (rel  < 0) rel  += TAU; while (rel  > TAU) rel  -= TAU;
        return rel <= span;
    };
    if (!between(s1, e1, amid)) std::swap(s1, e1);
    if (e1 < s1) e1 += TAU;
    dl->PathArcTo(c1, r1, s1, e1, seg / 2);
    float b1 = ang(c2, p2), b2 = ang(c2, p1), bmid = std::atan2(-dy, -dx);
    float s2 = b1, e2 = b2;
    if (!between(s2, e2, bmid)) std::swap(s2, e2);
    if (e2 < s2) e2 += TAU;
    dl->PathArcTo(c2, r2, s2, e2, seg / 2);
    dl->PathFillConvex(col);
}

// A radial gradient, written straight into the vertex buffer. ImDrawList has no
// gradient fill of its own, and stacking translucent circles to fake one leaves
// exactly the concentric rings it was meant to hide - which around a light
// source is the one artefact the eye picks out immediately.
void addRadialGlow(ImDrawList* dl, ImVec2 c, float rInner, float rOuter,
                   ImU32 inner, ImU32 outer, int seg = 72) {
    if (rOuter <= rInner || rOuter <= 0.0f) return;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(seg * 6, (seg + 1) * 2);
    unsigned int base = dl->_VtxCurrentIdx;
    const float TAU = 6.28318530718f;
    for (int i = 0; i <= seg; ++i) {
        float a = TAU * i / seg;
        ImVec2 d{std::cos(a), std::sin(a)};
        dl->PrimWriteVtx(ImVec2(c.x + d.x * rInner, c.y + d.y * rInner), uv, inner);
        dl->PrimWriteVtx(ImVec2(c.x + d.x * rOuter, c.y + d.y * rOuter), uv, outer);
    }
    for (int i = 0; i < seg; ++i) {
        ImDrawIdx i0 = (ImDrawIdx)(base + i * 2);
        dl->PrimWriteIdx(i0);
        dl->PrimWriteIdx((ImDrawIdx)(i0 + 1));
        dl->PrimWriteIdx((ImDrawIdx)(i0 + 3));
        dl->PrimWriteIdx(i0);
        dl->PrimWriteIdx((ImDrawIdx)(i0 + 3));
        dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
    }
}

// Three ramps end to end, so the falloff steepens near the source the way real
// glare does rather than fading off in a straight line.
void addGlare(ImDrawList* dl, ImVec2 c, float r, int cr, int cg, int cb,
              float strength, float reach) {
    if (strength <= 0.004f || r <= 0.0f) return;
    auto col = [&](float a) { return IM_COL32(cr, cg, cb, (int)std::lround(clamp01f(a * strength) * 255.0f)); };
    addRadialGlow(dl, c, r,              r * (1.0f + 0.6f * reach),  col(0.62f), col(0.26f));
    addRadialGlow(dl, c, r * (1.0f + 0.6f * reach), r * (1.0f + 2.0f * reach), col(0.26f), col(0.075f));
    addRadialGlow(dl, c, r * (1.0f + 2.0f * reach), r * (1.0f + 5.0f * reach), col(0.075f), col(0.0f));
}

// ---------------------------------------------------------------------------
//  Sky furniture
// ---------------------------------------------------------------------------
// A deterministic hash, so the stars and the corona's rays stay where they were
// last frame instead of boiling.
float hash01(int i) {
    unsigned int x = (unsigned int)i * 2654435761u;
    x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
    return (float)(x & 0xFFFFFF) / (float)0xFFFFFF;
}

// Local sidereal time (degrees) from J2000-relative UT days and east longitude.
double localSiderealDeg(double utDaysJ2K, double lonDeg) {
    double gmst = 280.46061837 + 360.98564736629 * utDaysJ2K;
    double lst = std::fmod(gmst + lonDeg, 360.0);
    if (lst < 0.0) lst += 360.0;
    return lst;
}

// Equatorial (RA, Dec in radians) to horizontal (azimuth deg N->E, altitude deg).
void eqToHoriz(double raRad, double decRad, double lstRad, double latRad,
               double& outAzDeg, double& outAltDeg) {
    double H = lstRad - raRad;
    double sinAlt = std::sin(latRad) * std::sin(decRad) +
                    std::cos(latRad) * std::cos(decRad) * std::cos(H);
    sinAlt = std::clamp(sinAlt, -1.0, 1.0);
    double alt = std::asin(sinAlt);
    double y = -std::cos(decRad) * std::sin(H);
    double x =  std::sin(decRad) * std::cos(latRad) -
                std::cos(decRad) * std::sin(latRad) * std::cos(H);
    double az = std::atan2(y, x) * 180.0 / kPI;
    if (az < 0.0) az += 360.0;
    outAzDeg = az;
    outAltDeg = alt * 180.0 / kPI;
}


unsigned int g_groundSkyTex = 0;

#if defined(SXWNL_USE_GLES)
#define MW_GET_ATTRIB glGetAttribLocation
#define MW_BIND_ATTRIB glBindAttribLocation
#define MW_GET_UNIFORM glGetUniformfv
#else
// The vendored desktop GL loader does not expose these few queries.
using MwGetAttrib = GLint (APIENTRY*)(GLuint, const GLchar*);
using MwBindAttrib = void (APIENTRY*)(GLuint, GLuint, const GLchar*);
using MwGetUniform = void (APIENTRY*)(GLuint, GLint, GLfloat*);
struct MwDesktopGL {
    MwGetAttrib getAttrib = reinterpret_cast<MwGetAttrib>(glfwGetProcAddress("glGetAttribLocation"));
    MwBindAttrib bindAttrib = reinterpret_cast<MwBindAttrib>(glfwGetProcAddress("glBindAttribLocation"));
    MwGetUniform getUniform = reinterpret_cast<MwGetUniform>(glfwGetProcAddress("glGetUniformfv"));
};
MwDesktopGL& mwGL() {
    static MwDesktopGL gl;
    return gl;
}
#define MW_GET_ATTRIB mwGL().getAttrib
#define MW_BIND_ATTRIB mwGL().bindAttrib
#define MW_GET_UNIFORM mwGL().getUniform
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM 0x8B8D
#endif

GLuint g_groundMilkyProg = 0;
GLuint g_groundPrevProg = 0;
bool g_groundMilkyTried = false;
bool g_groundRestoreProg = true;

GLuint compileGroundShader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[ground milky way shader] %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

GLuint createGroundMilkyProgram(GLuint imguiProg) {
    #if !defined(SXWNL_USE_GLES)
    if (!mwGL().getAttrib || !mwGL().bindAttrib || !mwGL().getUniform) return 0;
#endif
    static const char* vs =
        SXWNL_GLSL_VERSION
        "uniform mat4 ProjMtx;\n"
        "in vec2 Position;\n"
        "in vec2 UV;\n"
        "in vec4 Color;\n"
        "out vec2 Frag_UV;\n"
        "out vec4 Frag_Color;\n"
        "void main(){\n"
        "  Frag_UV = UV;\n"
        "  Frag_Color = Color;\n"
        "  gl_Position = ProjMtx * vec4(Position.xy, 0.0, 1.0);\n"
        "}\n";
    static const char* fs =
        SXWNL_GLSL_VERSION
        "uniform sampler2D Texture;\n"
        "in vec2 Frag_UV;\n"
        "in vec4 Frag_Color;\n"
        "out vec4 Out_Color;\n"
        SXWNL_MILKY_TONE_GLSL
        "void main(){\n"
        "  vec3 c = darkMilkyWay(texture(Texture, Frag_UV).rgb);\n"
        "  Out_Color = vec4(c * Frag_Color.rgb, Frag_Color.a);\n"
        "}\n";
    GLuint v = compileGroundShader(GL_VERTEX_SHADER, vs);
    GLuint f = compileGroundShader(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) {
        if (v) glDeleteShader(v);
        if (f) glDeleteShader(f);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    // Reuse ImGui's vertex array, matching its attribute locations.
    const char* attrs[] = {"Position", "UV", "Color"};
    for (const char* name : attrs) {
        GLint loc = MW_GET_ATTRIB(imguiProg, name);
        if (loc >= 0) MW_BIND_ATTRIB(p, (GLuint)loc, name);
    }
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[ground milky way program] %s\n", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

void groundBlendAdditive(const ImDrawList*, const ImDrawCmd*) {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
#if !defined(SXWNL_USE_GLES)
    if (!mwGL().getAttrib || !mwGL().bindAttrib || !mwGL().getUniform) {
        glBlendFunc(GL_ZERO, GL_ONE);
        g_groundPrevProg = 0;
        g_groundRestoreProg = false;
        return;
    }
#endif
    GLint prev = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev);
    g_groundPrevProg = (GLuint)prev;
    if (!g_groundMilkyTried && prev) {
        g_groundMilkyTried = true;
        g_groundMilkyProg = createGroundMilkyProgram((GLuint)prev);
    }
    if (g_groundMilkyProg) {
        GLfloat proj[16];
        MW_GET_UNIFORM((GLuint)prev, glGetUniformLocation((GLuint)prev, "ProjMtx"), proj);
        glUseProgram(g_groundMilkyProg);
        glUniformMatrix4fv(glGetUniformLocation(g_groundMilkyProg, "ProjMtx"), 1, GL_FALSE, proj);
        glUniform1i(glGetUniformLocation(g_groundMilkyProg, "Texture"), 0);
    } else {
        // Do not expose the untuned panorama if the dark-sky shader failed.
        glBlendFunc(GL_ZERO, GL_ONE);
    }
}
void groundBlendNormal(const ImDrawList*, const ImDrawCmd*) {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (g_groundRestoreProg) glUseProgram(g_groundPrevProg);
    g_groundRestoreProg = true;
}

// Inverse of SkyProjection::project: screen point -> azimuth / altitude.
bool unprojectSky(const SkyProjection& proj, ImVec2 p, double& azDeg, double& altDeg) {
    double X = (p.x - proj.centre.x) / proj.k;
    double Y = (proj.centre.y - p.y) / proj.k;
    double va = deg2rad(proj.viewAlt), vaz = deg2rad(proj.viewAz);
    double fx = std::cos(va) * std::cos(vaz), fy = std::cos(va) * std::sin(vaz), fz = std::sin(va);
    double rx = -std::sin(vaz), ry = std::cos(vaz);
    double ux = -std::sin(va) * std::cos(vaz), uy = -std::sin(va) * std::sin(vaz), uz = std::cos(va);
    double dx = fx + rx * X + ux * Y;
    double dy = fy + ry * X + uy * Y;
    double dz = fz + uz * Y;
    double n = std::sqrt(dx*dx + dy*dy + dz*dz);
    if (n < 1e-12) return false;
    dx /= n; dy /= n; dz /= n;
    altDeg = std::asin(std::clamp(dz, -1.0, 1.0)) * 180.0 / kPI;
    azDeg = std::atan2(dy, dx) * 180.0 / kPI;
    if (azDeg < 0) azDeg += 360.0;
    return true;
}

// Horizontal -> equatorial of date.
void horizToEq(double azDeg, double altDeg, double lstRad, double latRad,
               double& raRad, double& decRad) {
    double az = deg2rad(azDeg), alt = deg2rad(altDeg);
    double sinDec = std::sin(alt) * std::sin(latRad) + std::cos(alt) * std::cos(latRad) * std::cos(az);
    sinDec = std::clamp(sinDec, -1.0, 1.0);
    double dec = std::asin(sinDec);
    double cosDec = std::cos(dec);
    double sinH = -std::sin(az) * std::cos(alt);
    double cosH = (std::sin(alt) - std::sin(latRad) * sinDec) / std::max(1e-9, std::cos(latRad));
    if (cosDec > 1e-9) { sinH /= cosDec; cosH /= cosDec; }
    double H = std::atan2(sinH, cosH);
    double ra = lstRad - H;
    raRad = ra;
    decRad = dec;
}

// Screen point -> J2000 equatorial unit vector.
void screenToJ2000(const SkyProjection& proj, ImVec2 p, double lstDeg, double latDeg,
                   double jd, double out[3]) {
    double az, alt;
    if (!unprojectSky(proj, p, az, alt)) { out[0] = 1; out[1] = 0; out[2] = 0; return; }
    double ra, dec;
    horizToEq(az, alt, deg2rad(lstDeg), deg2rad(latDeg), ra, dec);
    double d[3] = {std::cos(dec)*std::cos(ra), std::cos(dec)*std::sin(ra), std::sin(dec)};
    skyDateToJ2000(jd, d, out);
}

void drawGroundMilkyWay(ImDrawList* dl, const SkyProjection& proj, ImVec2 p0, ImVec2 p1,
                        float visibility, double lstDeg, double latDeg, double jd,
                        float brightness) {
    if (g_groundSkyTex == 0 || visibility <= 0.01f || brightness <= 0.01f) return;
    const float hy = proj.horizonY();
    ImVec2 c1 = p1;
    if (hy < p0.y) return;                 // horizon above the view: sky only below? horizon row
    c1.y = std::min(p1.y, hy);
    if (c1.y <= p0.y + 1.0f) return;

    const int nx = 48, ny = 32;
    dl->PushClipRect(p0, c1, true);
    dl->AddCallback(groundBlendAdditive, nullptr);
    dl->PushTexture(ImTextureRef((ImTextureID)(intptr_t)g_groundSkyTex));
    const int a = (int)std::lround(clamp01f(visibility * brightness) * 255.0f);
    const ImU32 col = IM_COL32(255, 255, 255, a);
    for (int j = 0; j < ny; ++j) {
        float y0 = p0.y + (c1.y - p0.y) * j / ny;
        float y1 = p0.y + (c1.y - p0.y) * (j + 1) / ny;
        for (int i = 0; i < nx; ++i) {
            float x0 = p0.x + (p1.x - p0.x) * i / nx;
            float x1 = p0.x + (p1.x - p0.x) * (i + 1) / nx;
            ImVec2 q[4] = {ImVec2(x0, y0), ImVec2(x1, y0), ImVec2(x1, y1), ImVec2(x0, y1)};
            ImVec2 uv[4];
            double uu[4], vv[4];
            for (int k = 0; k < 4; ++k) {
                double v[3];
                screenToJ2000(proj, q[k], lstDeg, latDeg, jd, v);
                double l, b;
                j2000ToGalactic(v, l, b);
                galacticToPanoramaUV(l, b, uu[k], vv[k]);
            }
            // unwrap u across the seam
            double umin = std::min(std::min(uu[0], uu[1]), std::min(uu[2], uu[3]));
            double umax = std::max(std::max(uu[0], uu[1]), std::max(uu[2], uu[3]));
            if (umax - umin > 0.5) {
                for (int k = 0; k < 4; ++k) if (uu[k] < 0.5) uu[k] += 1.0;
            }
            for (int k = 0; k < 4; ++k) uv[k] = ImVec2((float)uu[k], (float)vv[k]);
            dl->PrimReserve(6, 4);
            ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
            for (int k = 0; k < 4; ++k) dl->PrimWriteVtx(q[k], uv[k], col);
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(base + 1); dl->PrimWriteIdx(base + 2);
            dl->PrimWriteIdx(base); dl->PrimWriteIdx(base + 2); dl->PrimWriteIdx(base + 3);
        }
    }
    dl->PopTexture();
    dl->AddCallback(groundBlendNormal, nullptr);
    dl->PopClipRect();
}

// J2000 direction -> horizontal, using precession to date.
bool j2000ToHoriz(const double v[3], double jd, double lstDeg, double latDeg,
                  double& az, double& alt) {
    double P[9];
    precessionMatrixJ2000ToDate(jd, P);
    float f[3] = {(float)v[0], (float)v[1], (float)v[2]};
    double e[3];
    applyPrecession(P, f, e);
    double ra = std::atan2(e[1], e[0]);
    double dec = std::asin(std::clamp(e[2], -1.0, 1.0));
    eqToHoriz(ra, dec, deg2rad(lstDeg), deg2rad(latDeg), az, alt);
    return true;
}

void drawGroundConstellations(ImDrawList* dl, const PanelState& ps, const SkyProjection& proj,
                              ImVec2 p0, ImVec2 p1, float visibility, double lstDeg,
                              double latDeg, double jd) {
    if (visibility <= 0.02f) return;
    const float hy = proj.horizonY();
    if (hy <= p0.y) return;
    dl->PushClipRect(p0, ImVec2(p1.x, std::min(p1.y, hy)), true);
    if (ps.constellationLines) {
        ImU32 col = IM_COL32(120, 165, 235, (int)(visibility * 150.0f));
        for (int i = 0; i < kSkyLineCount; ++i) {
            double a[3], b[3];
            skyLineEndpoint(kSkyLines[i].a, a);
            skyLineEndpoint(kSkyLines[i].b, b);
            double az0, alt0, az1, alt1;
            j2000ToHoriz(a, jd, lstDeg, latDeg, az0, alt0);
            j2000ToHoriz(b, jd, lstDeg, latDeg, az1, alt1);
            if (alt0 < 0.0 && alt1 < 0.0) continue;
            // clip to horizon by interpolation in direction space
            if (alt0 < 0.0 || alt1 < 0.0) continue;  // simple: drop segments crossing the horizon
            auto visible = [&](double az) {
                double d = az - proj.viewAz;
                while (d < -180) d += 360;
                while (d > 180) d -= 360;
                return !(std::fabs(d) > 89.0 && proj.viewAlt < 70.0);
            };
            if (!visible(az0) || !visible(az1)) continue;
            ImVec2 s0 = proj.project(az0, alt0);
            ImVec2 s1 = proj.project(az1, alt1);
            dl->AddLine(s0, s1, col, 1.2f);
        }
    }
    if (ps.constellationNames) {
        for (int c = 0; c < kSkyConstellationCount; ++c) {
            double v[3] = {kSkyLabelDir[c][0], kSkyLabelDir[c][1], kSkyLabelDir[c][2]};
            if (v[0] == 0 && v[1] == 0 && v[2] == 0) continue;
            double az, alt;
            j2000ToHoriz(v, jd, lstDeg, latDeg, az, alt);
            if (alt < 1.0) continue;
            double d = az - proj.viewAz;
            while (d < -180) d += 360;
            while (d > 180) d -= 360;
            if (std::fabs(d) > 89.0 && proj.viewAlt < 70.0) continue;
            ImVec2 sp = proj.project(az, alt);
            if (sp.x < p0.x || sp.x > p1.x || sp.y < p0.y || sp.y > p1.y) continue;
            const char* name = ps.useChinese ? kSkyConstellations[c].zh : kSkyConstellations[c].en;
            ImVec2 ts = ImGui::CalcTextSize(name);
            dl->AddText(ImVec2(sp.x - ts.x * 0.5f, sp.y - ts.y * 0.5f),
                        IM_COL32(170, 200, 240, (int)(visibility * 210.0f)), name);
        }
    }
    dl->PopClipRect();
}

// Background stars placed on the celestial sphere (fixed RA/Dec) so they wheel
// naturally with sidereal time while the ground stays stationary.
void drawStars(ImDrawList* dl, const SkyProjection& proj, ImVec2 p0, ImVec2 p1,
               float visibility, double lstDeg, double latDeg, float bodyScale) {
    if (visibility <= 0.02f) return;
    const double lstRad = deg2rad(lstDeg);
    const double latRad = deg2rad(latDeg);
    const float magBoost = 1.0f + 0.45f * clamp01f((bodyScale - 1.0f) / 10.0f);
    for (int i = 0; i < 360; ++i) {
        double raRad  = hash01(i * 3 + 1) * 2.0 * kPI;
        double decRad = std::asin(hash01(i * 3 + 2) * 2.0 - 1.0); // uniform on sphere
        double az, alt;
        eqToHoriz(raRad, decRad, lstRad, latRad, az, alt);
        if (alt <= 0.2) continue;
        // Skip stars behind the observer's hemisphere.
        double dAz = az - proj.viewAz;
        while (dAz < -180.0) dAz += 360.0;
        while (dAz >  180.0) dAz -= 360.0;
        if (std::fabs(dAz) > 89.0 && proj.viewAlt < 70.0) continue;

        ImVec2 p = proj.project(az, alt);
        if (p.x < p0.x || p.x > p1.x || p.y < p0.y || p.y > p1.y) continue;
        float m = hash01(i * 3 + 3);
        float r = (0.7f + m * 1.6f) * magBoost;
        float a = clamp01f(visibility * (0.30f + 0.70f * m * m) * (magBoost > 1.05f ? 1.15f : 1.0f));
        // Subtle spectral tint for bright stars.
        int cr = 226, cg = 234, cb = 255;
        if (m > 0.85f) {
            float tint = hash01(i * 5 + 7);
            if (tint < 0.35f)      { cr = 255; cg = 232; cb = 198; }
            else if (tint < 0.65f) { cr = 212; cg = 230; cb = 255; }
            else                   { cr = 255; cg = 248; cb = 232; }
            if (magBoost > 1.05f) {
                addRadialGlow(dl, p, r * 0.6f, r * 2.6f,
                              IM_COL32(cr, cg, cb, (int)(a * 110.0f)),
                              IM_COL32(cr, cg, cb, 0), 12);
            }
        }
        dl->AddCircleFilled(p, r, IM_COL32(cr, cg, cb, (int)(a * 255.0f)), 8);
    }
}

// Real Hipparcos stars. Positions are J2000; they are precessed to the equinox
// of date so they share the frame of the local sidereal time and of the
// planets drawn by drawGroundPlanets. The table is sorted by magnitude, so the
// density setting is a prefix. Wider fields pack more stars per pixel, so the
// faint end is dimmed and shrunk as the field widens instead of smearing into
// a white haze.
void drawHipparcosStars(ImDrawList* dl, const SkyProjection& proj, ImVec2 p0, ImVec2 p1,
                        float visibility, double lstDeg, double latDeg, float bodyScale,
                        double jd, int density, float fovDeg) {
    if (visibility <= 0.02f) return;
    const auto& cat = hipparcosStars();
    if (cat.empty()) return;
    static const float kLimits[4] = {5.0f, 6.5f, 8.0f, 99.0f};
    density = std::clamp(density, 0, 3);
    const int n = density >= 3 ? (int)cat.size()
                               : std::min((int)cat.size(), hipparcosCountToMag(kLimits[density]));

    double P[9];
    precessionMatrixJ2000ToDate(jd, P);
    const double lstRad = deg2rad(lstDeg);
    const double latRad = deg2rad(latDeg);
    const float magBoost = 1.0f + 0.45f * clamp01f((bodyScale - 1.0f) / 10.0f);
    // 1 at narrow fields (<= 20 deg), down to ~0.55 at 120 deg.
    const float wide = clamp01f((fovDeg - 20.0f) / 100.0f);
    const float faintScale = 1.0f - 0.45f * wide;
    const float uiScale = std::clamp(ImGui::GetFontSize() / 16.0f, 0.75f, 2.5f);

    for (int i = 0; i < n; ++i) {
        const CatalogStar& st = cat[(size_t)i];
        double e[3];
        applyPrecession(P, st.dir, e);
        double raRad = std::atan2(e[1], e[0]);
        double decRad = std::asin(std::clamp(e[2], -1.0, 1.0));
        double az, alt;
        eqToHoriz(raRad, decRad, lstRad, latRad, az, alt);
        if (alt <= 0.2) continue;
        double dAz = az - proj.viewAz;
        while (dAz < -180.0) dAz += 360.0;
        while (dAz >  180.0) dAz -= 360.0;
        if (std::fabs(dAz) > 89.0 && proj.viewAlt < 70.0) continue;
        ImVec2 p = proj.project(az, alt);
        if (p.x < p0.x - 4.0f || p.x > p1.x + 4.0f || p.y < p0.y - 4.0f || p.y > p1.y + 4.0f) continue;

        // Brightness falls with magnitude; below the horizon extinction is ignored.
        float b = std::clamp((6.8f - st.mag) / 7.6f, 0.0f, 1.0f);   // 1 at mag -0.8
        float r = (0.55f + 2.6f * std::pow(b, 1.2f)) * uiScale;
        float a = 0.22f + 0.78f * std::pow(b, 0.8f);
        if (st.mag > 4.0f) {
            float f = clamp01f((st.mag - 4.0f) / 4.0f);
            r *= 1.0f - (1.0f - faintScale) * f;
            a *= 1.0f - (1.0f - faintScale * 0.8f) * f;
        }
        r *= magBoost;
        a = clamp01f(visibility * a * (magBoost > 1.05f ? 1.1f : 1.0f));
        float rgb[3];
        starColourFromBV(st.bv, rgb);
        ImU32 col = IM_COL32((int)(rgb[0] * 255.0f), (int)(rgb[1] * 255.0f),
                             (int)(rgb[2] * 255.0f), (int)(a * 255.0f));
        if (st.mag < 1.6f && magBoost > 1.05f) {
            addRadialGlow(dl, p, r * 0.6f, r * 2.8f,
                          (col & 0x00FFFFFF) | ((ImU32)(a * 110.0f) << 24),
                          col & 0x00FFFFFF, 12);
        }
        if (r < 0.75f * uiScale) {
            dl->AddRectFilled(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), col);
        } else {
            dl->AddCircleFilled(p, r, col, r > 2.0f ? 10 : 6);
        }
    }
}

// Naked-eye planets (Mercury..Saturn) projected from Scene's heliocentric
// ecliptic positions into the observer's horizontal frame.
void drawGroundPlanets(ImDrawList* dl, const Scene& scene, const PanelState& ps,
                       const SkyProjection& proj, ImVec2 p0, ImVec2 p1,
                       float skyLight, double lstDeg, double latDeg, float bodyScale) {
    const auto& bodies = scene.bodies();
    const auto& states = scene.states();
    if (bodies.size() != states.size()) return;
    int earthIdx = -1;
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (!bodies[i].isSun && bodies[i].xt == 0) { earthIdx = (int)i; break; }
    }
    if (earthIdx < 0) return;

    const double* exyz = states[earthIdx].helioXYZ;
    const double kEpsRad = 23.4392911 * kPI / 180.0;
    const double cosEps = std::cos(kEpsRad), sinEps = std::sin(kEpsRad);
    const double lstRad = deg2rad(lstDeg);
    const double latRad = deg2rad(latDeg);
    const float magBoost = 1.0f + 0.65f * clamp01f((bodyScale - 1.0f) / 10.0f);

    for (size_t i = 0; i < bodies.size(); ++i) {
        const BodyInfo& b = bodies[i];
        if (b.isSun || b.xt <= 0 || b.xt > 5) continue; // Mercury(1)..Saturn(5)
        // Brightest planets (Venus=2, Jupiter=4) emerge earlier in twilight/totality.
        float thresh = (b.xt == 2 || b.xt == 4) ? 0.55f : 0.35f;
        float vis = clamp01f(1.0f - skyLight / thresh);
        if (vis <= 0.03f) continue;

        double gx = states[i].helioXYZ[0] - exyz[0];
        double gy = states[i].helioXYZ[1] - exyz[1];
        double gz = states[i].helioXYZ[2] - exyz[2];
        double eqx = gx;
        double eqy = gy * cosEps - gz * sinEps;
        double eqz = gy * sinEps + gz * cosEps;
        double dist = std::sqrt(eqx * eqx + eqy * eqy + eqz * eqz);
        if (dist < 1e-6) continue;
        double raRad  = std::atan2(eqy, eqx);
        double decRad = std::asin(std::clamp(eqz / dist, -1.0, 1.0));
        double az, alt;
        eqToHoriz(raRad, decRad, lstRad, latRad, az, alt);
        if (alt <= 0.5) continue;

        double dAz = az - proj.viewAz;
        while (dAz < -180.0) dAz += 360.0;
        while (dAz >  180.0) dAz -= 360.0;
        if (std::fabs(dAz) > 88.0 && proj.viewAlt < 70.0) continue;

        ImVec2 p = proj.project(az, alt);
        if (p.x < p0.x || p.x > p1.x || p.y < p0.y || p.y > p1.y) continue;

        float baseR = (b.xt == 2) ? 3.2f : (b.xt == 4 ? 2.9f : 2.3f);
        float r = baseR * magBoost;
        int cr = std::clamp((int)(b.color[0] * 180.0f + 75.0f), 140, 255);
        int cg = std::clamp((int)(b.color[1] * 180.0f + 75.0f), 140, 255);
        int cb = std::clamp((int)(b.color[2] * 180.0f + 75.0f), 140, 255);
        addRadialGlow(dl, p, r * 0.7f, r * 3.0f,
                      IM_COL32(cr, cg, cb, (int)(vis * 150.0f)),
                      IM_COL32(cr, cg, cb, 0), 16);
        dl->AddCircleFilled(p, r, IM_COL32(cr, cg, cb, (int)(vis * 255.0f)), 14);
        if (vis > 0.35f) {
            const char* lbl = ps.useChinese ? b.name.c_str() : b.pinyin.c_str();
            dl->AddText(ImVec2(p.x + r + 3.0f, p.y - r - 2.0f),
                        IM_COL32(cr, cg, cb, (int)(vis * 185.0f)), lbl);
        }
    }
}

// ---------------------------------------------------------------------------
//  Procedural 3-D ground scenes, clouds, and horizon compass
// ---------------------------------------------------------------------------
const GroundSceneMesh& cachedGroundScene(int sceneId) {
    sceneId = ClampGroundScene(sceneId);
    static int cachedId = -1;
    static GroundSceneMesh cachedMesh;
    if (cachedId != sceneId) {
        cachedMesh = BuildGroundScene(sceneId);
        cachedId = sceneId;
    }
    return cachedMesh;
}

// Soft elliptical cloud puff built with a centre vertex and transparent rim so
// clouds blend smoothly into the sky without hard circular edges.
void addSoftCloudPuff(ImDrawList* dl, ImVec2 c, float rx, float ry,
                      ImU32 centerCol, ImU32 edgeCol, int seg = 20) {
    if (rx < 1.0f || ry < 1.0f) return;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(seg * 3, seg + 2);
    unsigned int base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(c, uv, centerCol);
    const float TAU = 6.28318530718f;
    for (int i = 0; i <= seg; ++i) {
        float a = TAU * (float)i / (float)seg;
        dl->PrimWriteVtx(ImVec2(c.x + std::cos(a) * rx, c.y + std::sin(a) * ry), uv, edgeCol);
    }
    for (int i = 0; i < seg; ++i) {
        dl->PrimWriteIdx((ImDrawIdx)base);
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
        dl->PrimWriteIdx((ImDrawIdx)(base + 2 + i));
    }
}

void drawGroundClouds(ImDrawList* dl, const SkyProjection& proj,
                      const GroundSceneMesh& mesh, const GroundLighting& L,
                      ImVec2 p0, ImVec2 p1, double wallDriftDeg) {
    if (mesh.clouds.empty()) return;
    const float ppd = proj.pxPerDeg();
    // Fade clouds slightly in deep night so stars remain prominent, while keeping
    // faint moonlit/twilight structure visible.
    const float visScale = 0.30f + 0.70f * gsClamp01(L.dayFactor + L.twilightFactor * 0.7f + L.moonFactor * 0.4f);

    for (const CloudCluster& cl : mesh.clouds) {
        double clAz = std::fmod(cl.azDeg + wallDriftDeg, 360.0);
        if (clAz < 0.0) clAz += 360.0;
        double dAz = clAz - proj.viewAz;
        while (dAz < -180.0) dAz += 360.0;
        while (dAz >  180.0) dAz -= 360.0;
        if (std::fabs(dAz) > 85.0) continue;

        for (const CloudPuff& pf : cl.puffs) {
            double az = clAz + pf.azOffsetDeg;
            double alt = cl.altDeg + pf.altOffsetDeg;
            if (alt < 0.5) continue;
            ImVec2 c = proj.project(az, alt);
            float rx = pf.rxDeg * ppd;
            float ry = pf.ryDeg * ppd;
            if (c.x + rx < p0.x || c.x - rx > p1.x || c.y + ry < p0.y || c.y - ry > p1.y) continue;
            GsColor col = gsMix(L.cloudLit, L.cloudShadow, pf.shade);
            float alpha = clamp01f(cl.opacity * visScale * 0.85f);
            ImU32 cInner = toCol(RGB{col.r, col.g, col.b}, alpha);
            ImU32 cOuter = toCol(RGB{col.r, col.g, col.b}, 0.0f);
            addSoftCloudPuff(dl, c, rx, ry, cInner, cOuter, 18);
        }
    }
}

struct ProjectedTri {
    ImVec2  p0, p1, p2;
    ImU32   col;
    float   depth;
    uint8_t layer;
};

void drawGroundSceneMesh(ImDrawList* dl, const SkyProjection& proj,
                         const GroundSceneMesh& mesh, const GroundLighting& L,
                         ImVec2 p0, ImVec2 p1) {
    // Paint a solid horizon-to-bottom ground base first so even at extreme FOV
    // or grazing angles there is never a 1-pixel sky seam under the mesh.
    const float hy = proj.horizonY();
    if (hy < p1.y) {
        float top = std::max(hy, p0.y);
        GsColor nearBase = (mesh.id == GS_Blank)     ? GsColor{0.25f, 0.27f, 0.30f}
                         : (mesh.id == GS_PineNight) ? GsColor{0.18f, 0.22f, 0.14f}
                                                     : GsColor{0.24f, 0.36f, 0.17f};
        GroundTri sampleNear{};
        sampleNear.normal = {0.0f, 0.0f, 1.0f};
        sampleNear.albedo = nearBase;
        sampleNear.dist = 35.0f;
        sampleNear.layer = GL_Terrain;
        GsColor nearLit = ShadeGroundTri(sampleNear, L);

        GroundTri sampleFar = sampleNear;
        sampleFar.dist = 420.0f;
        GsColor farLit = ShadeGroundTri(sampleFar, L);

        dl->AddRectFilledMultiColor(ImVec2(p0.x, top), ImVec2(p1.x, p1.y),
                                    toCol(RGB{farLit.r, farLit.g, farLit.b}),
                                    toCol(RGB{farLit.r, farLit.g, farLit.b}),
                                    toCol(RGB{nearLit.r, nearLit.g, nearLit.b}),
                                    toCol(RGB{nearLit.r, nearLit.g, nearLit.b}));
    }

    // Camera basis matching SkyProjection::project exactly.
    const double va  = deg2rad(proj.viewAlt);
    const double vaz = deg2rad(proj.viewAz);
    const GsVec3 fwd{(float)(std::cos(va) * std::cos(vaz)),
                     (float)(std::cos(va) * std::sin(vaz)),
                     (float)(std::sin(va))};
    const GsVec3 right{(float)(-std::sin(vaz)), (float)(std::cos(vaz)), 0.0f};
    const GsVec3 up{(float)(-std::sin(va) * std::cos(vaz)),
                    (float)(-std::sin(va) * std::sin(vaz)),
                    (float)(std::cos(va))};

    const float zNear = 0.35f;
    const float eyeZ = mesh.eyeHeight;
    const float margin = 64.0f;

    static std::vector<ProjectedTri> visible;
    visible.clear();
    visible.reserve(1024);

    auto toCam = [&](const GsVec3& w) -> GsVec3 {
        GsVec3 d{w.x, w.y, w.z - eyeZ};
        return {gsDot(d, right), gsDot(d, up), gsDot(d, fwd)};
    };
    auto toScreen = [&](const GsVec3& c) -> ImVec2 {
        float invZ = proj.k / c.z;
        return ImVec2(proj.centre.x + c.x * invZ, proj.centre.y - c.y * invZ);
    };

    for (const GroundTri& tri : mesh.tris) {
        GsVec3 c[3] = {toCam(tri.v0), toCam(tri.v1), toCam(tri.v2)};
        // Sutherland-Hodgman near-plane clip against cz >= zNear.
        GsVec3 poly[4];
        int nOut = 0;
        for (int i = 0; i < 3; ++i) {
            const GsVec3& a = c[i];
            const GsVec3& b = c[(i + 1) % 3];
            bool inA = a.z >= zNear;
            bool inB = b.z >= zNear;
            if (inA) poly[nOut++] = a;
            if (inA != inB) {
                float t = (zNear - a.z) / (b.z - a.z);
                poly[nOut++] = {a.x + (b.x - a.x) * t,
                                a.y + (b.y - a.y) * t,
                                zNear};
            }
        }
        if (nOut < 3) continue;

        GsColor shaded = ShadeGroundTri(tri, L);
        ImU32 col = toCol(RGB{shaded.r, shaded.g, shaded.b});

        for (int t = 1; t < nOut - 1; ++t) {
            ImVec2 s0 = toScreen(poly[0]);
            ImVec2 s1 = toScreen(poly[t]);
            ImVec2 s2 = toScreen(poly[t + 1]);
            float minX = std::min({s0.x, s1.x, s2.x});
            float maxX = std::max({s0.x, s1.x, s2.x});
            float minY = std::min({s0.y, s1.y, s2.y});
            float maxY = std::max({s0.y, s1.y, s2.y});
            if (maxX < p0.x - margin || minX > p1.x + margin ||
                maxY < p0.y - margin || minY > p1.y + margin) continue;
            float avgDepth = (poly[0].z + poly[t].z + poly[t + 1].z) * (1.0f / 3.0f);
            visible.push_back({s0, s1, s2, col, avgDepth, tri.layer});
        }
    }

    if (visible.empty()) return;

    std::sort(visible.begin(), visible.end(), [](const ProjectedTri& a, const ProjectedTri& b) {
        if (a.layer != b.layer) return a.layer < b.layer;
        return a.depth > b.depth;
    });

    // Batch-write sorted triangles in chunks well within 16-bit ImDrawIdx limits.
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const size_t kChunkTris = 4096;
    for (size_t off = 0; off < visible.size(); off += kChunkTris) {
        size_t n = std::min(kChunkTris, visible.size() - off);
        dl->PrimReserve((int)(n * 3), (int)(n * 3));
        unsigned int base = dl->_VtxCurrentIdx;
        for (size_t i = 0; i < n; ++i) {
            const ProjectedTri& pt = visible[off + i];
            dl->PrimWriteVtx(pt.p0, uv, pt.col);
            dl->PrimWriteVtx(pt.p1, uv, pt.col);
            dl->PrimWriteVtx(pt.p2, uv, pt.col);
            ImDrawIdx idx = (ImDrawIdx)(base + i * 3);
            dl->PrimWriteIdx(idx);
            dl->PrimWriteIdx((ImDrawIdx)(idx + 1));
            dl->PrimWriteIdx((ImDrawIdx)(idx + 2));
        }
    }
}

void drawHorizonCompass(ImDrawList* dl, const SkyProjection& proj, const PanelState& ps,
                        ImVec2 p0, ImVec2 p1, bool drawHorizonLine) {
    float hy = proj.horizonY();
    if (hy < p0.y || hy > p1.y) return;

    if (drawHorizonLine) {
        dl->AddLine(ImVec2(p0.x, hy), ImVec2(p1.x, hy), IM_COL32(140, 150, 170, 90), 1.0f);
    }
    // Compass ticks along the horizon.
    for (int a = 0; a < 360; a += 15) {
        float x = proj.azimuthX(a);
        if (x < p0.x || x > p1.x) continue;
        // Only bearings in front of the observer; the tangent maps the ones
        // behind onto the same screen row.
        double d = a - proj.viewAz;
        while (d < -180.0) d += 360.0; while (d > 180.0) d -= 360.0;
        if (std::fabs(d) > 88.0) continue;
        bool cardinal = (a % 90) == 0;
        float len = cardinal ? UiS(9.0f) : UiS(4.5f);
        dl->AddLine(ImVec2(x, hy), ImVec2(x, hy - len), IM_COL32(190, 210, 232, cardinal ? 185 : 105), 1.0f);
        if (cardinal) {
            const char* zh[] = {"北", "东", "南", "西"};
            const char* en[] = {"N", "E", "S", "W"};
            const char* s = ps.useChinese ? zh[a / 90] : en[a / 90];
            ImVec2 ts = ImGui::CalcTextSize(s);
            ImVec2 tp(x - ts.x * 0.5f, hy + UiS(3.0f));
            // Subtle shadow keeps cardinal letters readable over bright snow or meadow.
            dl->AddText(ImVec2(tp.x + 1.0f, tp.y + 1.0f), IM_COL32(6, 10, 18, 175), s);
            dl->AddText(tp, IM_COL32(215, 230, 248, 225), s);
        }
    }
}

// ---------------------------------------------------------------------------
//  The Sun, eclipsed
// ---------------------------------------------------------------------------
void drawCorona(ImDrawList* dl, ImVec2 c, float rm, float strength) {
    if (strength <= 0.01f) return;
    // A soft halo first, then streamers over it, then the bright inner ring.
    // The corona is a glow with structure in it, not a starburst: the light
    // falls off steeply from the limb, so most of the brightness belongs to the
    // first half-radius and the rays only show against what is left.
    addGlare(dl, c, rm, 214, 226, 248, 0.72f * strength, 0.85f);
    for (int i = 0; i < 150; ++i) {
        float a = (float)(i / 150.0 * 6.28318530718);
        float len = 0.30f + 1.5f * std::pow(hash01(i * 7 + 5), 2.6f);
        // Streamers reach further round the equator than over the poles, as
        // they do at solar minimum; the axis here is arbitrary, the shape is not.
        len *= 0.45f + 0.85f * std::fabs(std::cos(a));
        // Fade each one along its length instead of ruling a hard line to its
        // tip, which is what made them read as spokes.
        const int steps = 5;
        for (int k = 0; k < steps; ++k) {
            float t0 = (float)k / steps, t1 = (float)(k + 1) / steps;
            float r0 = rm * (1.0f + len * t0), r1 = rm * (1.0f + len * t1);
            int alpha = (int)(26.0f * strength * (1.0f - t1) * (1.0f - t1) *
                              (0.5f + 0.9f * hash01(i * 7 + 6)));
            if (alpha <= 1) break;
            ImVec2 d{std::cos(a), std::sin(a)};
            dl->AddLine(ImVec2(c.x + d.x * r0, c.y + d.y * r0),
                        ImVec2(c.x + d.x * r1, c.y + d.y * r1),
                        IM_COL32(224, 232, 248, alpha), std::max(1.0f, rm * 0.045f));
        }
    }
    addRadialGlow(dl, c, rm * 0.99f, rm * 1.30f,
                  IM_COL32(244, 248, 254, (int)(190 * strength)),
                  IM_COL32(226, 236, 252, (int)(40 * strength)));
}

void drawSolarSky(ImDrawList* dl, const SkyView& sky, const SkyProjection& proj,
                  ImVec2 sunP, float bodyScale) {
    const float ppd = proj.pxPerDeg() * bodyScale;
    float rs = std::max((float)sky.sun.radiusDeg * ppd, 1.0f);
    float rm = std::max((float)sky.moon.radiusDeg * ppd, 1.0f);
    ImVec2 moonP{sunP.x + (float)sky.moonDx * ppd, sunP.y - (float)sky.moonDy * ppd};
    const float open = clamp01f((float)(1.0 - sky.obscuration));

    // Direction from the Sun's centre to the last of it still showing - the
    // side away from the Moon. Where the bead is, and which limb the
    // chromosphere is on.
    double ux = sky.moonDx, uy = sky.moonDy;
    double ul = std::sqrt(ux * ux + uy * uy);
    if (ul > 1e-9) { ux /= ul; uy /= ul; } else { ux = 1.0; uy = 0.0; }
    const float exposedAngle = std::atan2(-(float)uy, -(float)ux);

    // How much corona to show. It is only ever visible with the photosphere
    // gone, but the last seconds before that are the diamond ring, when the
    // inner corona is already out - so it fades in rather than switching on.
    float corona = 0.0f;
    if (sky.total) corona = 1.0f;
    else if (sky.magnitude > 0.985 && sky.moon.radiusDeg > sky.sun.radiusDeg)
        corona = clamp01f((float)((sky.magnitude - 0.985) / 0.015)) * 0.7f;

    // Order matters, and it is the order the light itself is in: the Sun, then
    // its corona, then the Moon in front of both, then what escapes past the
    // Moon's edge.
    if (!sky.total) {
        addGlare(dl, sunP, rs * (0.55f + 0.45f * open), 255, 243, 205,
                 0.35f + 0.65f * open, 1.15f);
        dl->AddCircleFilled(sunP, rs, IM_COL32(255, 250, 232, 255), 72);
    }
    if (corona > 0.0f) drawCorona(dl, moonP, rm, corona);

    // The Moon itself: a hole in the sky, not a grey disc. Darker than the
    // darkest sky, so its edge stays readable at every phase of the eclipse.
    dl->AddCircleFilled(moonP, rm, IM_COL32(6, 7, 12, 255), 72);

    if (sky.total) {
        // How near the edge of totality: 1 at second and third contact, 0 at
        // mid-eclipse. The chromosphere is the red rim that shows for a few
        // seconds either side, on the limb the Moon is about to leave.
        double room = sky.moon.radiusDeg - sky.sun.radiusDeg;
        float edge = room > 1e-6 ? clamp01f((float)(sky.separationDeg / room)) : 1.0f;
        if (edge > 0.55f) {
            float f = (edge - 0.55f) / 0.45f;
            dl->PathArcTo(moonP, rm * 1.02f, exposedAngle - 0.55f, exposedAngle + 0.55f, 24);
            dl->PathStroke(IM_COL32(255, 96, 84, (int)(200 * f)), 0, std::max(1.5f, rm * 0.05f));
            dl->AddCircleFilled(ImVec2(moonP.x + std::cos(exposedAngle) * rm,
                                       moonP.y + std::sin(exposedAngle) * rm),
                                rm * 0.10f * f + 1.0f, IM_COL32(255, 240, 220, (int)(230 * f)), 16);
        }
    } else if (sky.magnitude > 0.94 && sky.moon.radiusDeg > sky.sun.radiusDeg) {
        // The diamond ring: the last bead of photosphere before totality closes
        // over, and the first one out the other side.
        float f = clamp01f((float)((sky.magnitude - 0.94) / 0.06));
        ImVec2 bead{sunP.x + std::cos(exposedAngle) * rs * 0.97f,
                    sunP.y + std::sin(exposedAngle) * rs * 0.97f};
        addGlare(dl, bead, std::max(rs * 0.14f, 1.5f), 255, 248, 226, 0.5f * f, 1.5f);
        dl->AddCircleFilled(bead, std::max(1.5f, rs * 0.13f), IM_COL32(255, 253, 244, 255), 16);
    }
}

// ---------------------------------------------------------------------------
//  The Moon, in Earth's shadow
// ---------------------------------------------------------------------------
void drawLunarSky(ImDrawList* dl, const SkyView& sky, const SkyProjection& proj,
                  ImVec2 moonP, float bodyScale) {
    const float ppd = proj.pxPerDeg() * bodyScale;
    float rmoon = std::max((float)sky.moon.radiusDeg * ppd, 2.0f);
    ImVec2 shadowP{moonP.x + (float)sky.shadowDx * ppd, moonP.y - (float)sky.shadowDy * ppd};
    float rUmb = (float)sky.umbraRadiusDeg * ppd;
    float rPen = (float)sky.penumbraRadiusDeg * ppd;

    // Glow around a full Moon, dimming as the shadow takes it.
    float bright = clamp01f(1.0f - (float)sky.umbralMagnitude * 0.85f);
    addGlare(dl, moonP, rmoon, 198, 210, 236, 0.20f * bright, 1.1f);

    dl->AddCircleFilled(moonP, rmoon, IM_COL32(236, 232, 219, 255), 96);
    // Maria, so the disc reads as the Moon and not as a white counter. The dark
    // plains of the near side - the only side there is to see - laid out to
    // look like the Moon rather than to map it.
    const float maria[][3] = {
        {-0.30f, -0.42f, 0.21f}, {-0.11f, -0.31f, 0.18f},  // Imbrium
        { 0.12f, -0.36f, 0.15f}, { 0.24f, -0.17f, 0.13f},  // Serenitatis
        { 0.19f,  0.05f, 0.18f},                           // Tranquillitatis
        { 0.47f, -0.29f, 0.08f},                           // Crisium
        {-0.47f,  0.01f, 0.16f}, {-0.41f,  0.27f, 0.15f},  // Procellarum
        { 0.03f,  0.33f, 0.13f},                           // Nubium
    };
    for (const auto& m : maria) {
        ImVec2 c{moonP.x + m[0] * rmoon, moonP.y + m[1] * rmoon};
        dl->AddCircleFilled(c, m[2] * rmoon, IM_COL32(186, 183, 176, 130), 24);
        dl->AddCircleFilled(c, m[2] * rmoon * 0.72f, IM_COL32(176, 174, 168, 110), 24);
    }
    // A touch of shading at the very edge. A full Moon has almost no limb
    // darkening - that is why it looks flat - but a little of it is what keeps
    // the disc from reading as a paper cut-out.
    addRadialGlow(dl, moonP, rmoon * 0.86f, rmoon,
                  IM_COL32(120, 116, 108, 0), IM_COL32(120, 116, 108, 70));

    // Penumbra first: a wash rather than an edge, which is exactly how it looks
    // - most of it is invisible and only the inner part shades the disc.
    if (rPen > 0.0f)
        addDiscIntersection(dl, moonP, rmoon, shadowP, rPen, IM_COL32(24, 26, 40, 60), 96);
    // Umbra: not black. Earth's atmosphere bends red sunlight into its own
    // shadow, which is why a totally eclipsed Moon is copper and not missing.
    if (rUmb > 0.0f) {
        // The umbra is neither black nor even. Earth's atmosphere bends red
        // sunlight into its own shadow - which is why a totally eclipsed Moon
        // is copper and not missing - and the light that reaches the middle has
        // passed deepest through that atmosphere, so the shadow darkens inward.
        // None of the layers is opaque: the maria stay visible through the
        // colour, as they do to anyone actually looking.
        const struct { float r; int a; } layers[] =
            {{1.08f, 90}, {1.00f, 150}, {0.78f, 70}, {0.50f, 55}};
        for (const auto& L : layers)
            addDiscIntersection(dl, moonP, rmoon, shadowP, rUmb * L.r,
                                IM_COL32(96, 34, 22, L.a), 96);
        // The shadow's own outline, out where it falls on nothing: the circle
        // whose size is the whole reason a lunar eclipse takes hours.
        dl->AddCircle(shadowP, rUmb, IM_COL32(150, 90, 80, 60), 96, 1.0f);
    }
}

// ---------------------------------------------------------------------------
//  Where the observer stands
// ---------------------------------------------------------------------------
// Where to stand when the observer asks for the best seat rather than home.
//
// Held at one place for the whole run, not slid along with the shadow. An
// observer who moved with it would be under totality at every instant and would
// never see the eclipse happen - the hour of partial phases, the light going,
// the moment it comes back - which is the entire thing the ground view is for.
// A fixed home town has the opposite problem: it sees nothing at all for all
// but a few eclipses a century, which is why there are two points to choose
// between rather than one.
bool bestObserver(const PanelState& ps, const EclipseEvent& e,
                  double& lon, double& lat) {
    if (e.kind == EclipseEvent::Lunar) {
        // A lunar eclipse looks the same from everywhere it can be seen at all,
        // so the only thing worth choosing is somewhere the Moon is up: the
        // point it stands straight over at mid-eclipse.
        SubPoint p = subLunarPoint(e.maximumTd);
        if (!p.valid) return false;
        lon = p.lonDeg;
        lat = p.latDeg;
        return true;
    }
    if (e.hasCenter) {
        lon = e.centerLongitudeDeg;
        lat = e.centerLatitudeDeg;
        return true;
    }
    // A partial eclipse has no central line - the axis misses the Earth - so
    // the deepest point is taken as the middle of the penumbra at maximum,
    // averaged as directions rather than as numbers so a limit either side of
    // the date line does not average to the far side of the planet.
    double sx = 0.0, sy = 0.0, sz = 0.0;
    int n = 0;
    const EclipsePathSample* best = nullptr;
    for (const EclipsePathSample& s : ps.eclipsePath) {
        if (!s.penumbraNorth.valid && !s.penumbraSouth.valid) continue;
        if (!best || std::fabs(s.jdTd - e.maximumTd) < std::fabs(best->jdTd - e.maximumTd))
            best = &s;
    }
    if (!best) return false;
    for (const EclipseGeoPoint* p : {&best->penumbraNorth, &best->penumbraSouth}) {
        if (!p->valid) continue;
        double lo = deg2rad(p->longitudeDeg), la = deg2rad(p->latitudeDeg);
        sx += std::cos(la) * std::cos(lo);
        sy += std::cos(la) * std::sin(lo);
        sz += std::sin(la);
        ++n;
    }
    if (n == 0) return false;
    double len = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (len < 1e-9) return false;
    lon = std::atan2(sy, sx) * 180.0 / kPI;
    lat = std::asin(sz / len) * 180.0 / kPI;
    return true;
}

std::string localStamp(double jdTd, float tzHours) {
    Date d = setFromJD(eclipseTdToUtcJD(jdTd) + tzHours / 24.0 + 0.5 / 86400.0);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  d.Y, d.M, d.D, d.h, d.m, (int)d.s);
    return buf;
}

// A cache, because MSC::calc is a full ephemeris evaluation and this runs every
// frame. Recomputed when the clock or the place has actually moved.
SkyView cachedSkyView(double jdTd, double lon, double lat, double altKm) {
    static SkyView cache;
    static double cT = -1e30, cLon = 1e30, cLat = 1e30, cAlt = 1e30;
    if (std::fabs(jdTd - cT) > 0.2 / 86400.0 || lon != cLon || lat != cLat || altKm != cAlt) {
        cache = computeSkyView(jdTd, lon, lat, altKm);
        cT = jdTd; cLon = lon; cLat = lat; cAlt = altKm;
    }
    return cache;
}

} // namespace

// ---------------------------------------------------------------------------
//  Free ground view: the ordinary Sun and Moon
// ---------------------------------------------------------------------------
// Not an eclipse drawing: a plain bright disc with its glare, wherever the Sun
// happens to be. If the Moon is in front of it the Moon is drawn afterwards and
// covers it, as it does in the sky.
void drawOrdinarySun(ImDrawList* dl, const SkyView& sky, const SkyProjection& proj,
                     ImVec2 sunP, float bodyScale) {
    const float ppd = proj.pxPerDeg() * bodyScale;
    float rs = std::max((float)sky.sun.radiusDeg * ppd, 1.5f);
    addGlare(dl, sunP, rs * 0.9f, 255, 240, 200, 0.85f, 1.15f);
    dl->AddCircleFilled(sunP, rs, IM_COL32(255, 250, 232, 255), 72);
}

// The Moon at its current phase. The lit limb faces the Sun; the terminator is
// the half-ellipse whose width follows the illuminated fraction.
void drawOrdinaryMoon(ImDrawList* dl, const SkyView& sky, const SkyProjection& proj,
                      ImVec2 moonP, float bodyScale) {
    const float ppd = proj.pxPerDeg() * bodyScale;
    float r = std::max((float)sky.moon.radiusDeg * ppd, 2.0f);
    const float illum = clamp01f((float)sky.moonIllum);

    // Direction from the Moon to the Sun on screen.
    ImVec2 sunP = proj.project(sky.sun.azimuthDeg, sky.sun.altitudeDeg);
    float lx = sunP.x - moonP.x, ly = sunP.y - moonP.y;
    float ll = std::sqrt(lx * lx + ly * ly);
    if (ll < 1e-3f) { lx = 1.0f; ly = 0.0f; ll = 1.0f; }
    lx /= ll; ly /= ll;
    const float px = -ly, py = lx;   // perpendicular

    addGlare(dl, moonP, r, 198, 210, 236, 0.18f * (0.3f + 0.7f * illum), 1.1f);
    // Earthshine-dark disc, so the unlit part is still a disc and not a hole.
    dl->AddCircleFilled(moonP, r, IM_COL32(52, 54, 62, 255), 96);

    if (illum > 0.01f) {
        // Lit region: the bright half-limb, closed by the terminator.
        // Terminator offset along the Sun direction: +(1-2k) r at the centre
        // line... sign: lit side is towards the Sun (+), so the terminator
        // sits at -(2k-1) * sqrt(r^2 - y^2).
        const int N = 40;
        std::vector<ImVec2> pts;
        pts.reserve(2 * N + 2);
        auto put = [&](float u, float v) {
            pts.push_back(ImVec2(moonP.x + lx * u + px * v, moonP.y + ly * u + py * v));
        };
        for (int i = 0; i <= N; ++i) {
            float v = -r + 2.0f * r * (float)i / (float)N;
            float u = std::sqrt(std::max(0.0f, r * r - v * v));
            put(u, v);
        }
        for (int i = N; i >= 0; --i) {
            float v = -r + 2.0f * r * (float)i / (float)N;
            float u = std::sqrt(std::max(0.0f, r * r - v * v));
            put(-(2.0f * illum - 1.0f) * u, v);
        }
        dl->AddConcavePolyFilled(pts.data(), (int)pts.size(), IM_COL32(236, 232, 219, 255));
        // Maria, clipped to the lit part by drawing them only where lit.
        const float maria[][3] = {
            {-0.30f, -0.42f, 0.21f}, {-0.11f, -0.31f, 0.18f},
            { 0.12f, -0.36f, 0.15f}, { 0.24f, -0.17f, 0.13f},
            { 0.19f,  0.05f, 0.18f},
            { 0.47f, -0.29f, 0.08f},
            {-0.47f,  0.01f, 0.16f}, {-0.41f,  0.27f, 0.15f},
            { 0.03f,  0.33f, 0.13f},
        };
        dl->PushClipRect(ImVec2(moonP.x - r - 1, moonP.y - r - 1),
                         ImVec2(moonP.x + r + 1, moonP.y + r + 1), true);
        for (const auto& m : maria) {
            // Maria are laid out with screen-up = -y; keep them fixed on the disc.
            float mx = m[0] * r, my = m[1] * r;
            float u = mx * lx + my * ly;
            float v = mx * px + my * py;
            float limb = std::sqrt(std::max(0.0f, r * r - v * v));
            float term = -(2.0f * illum - 1.0f) * limb;
            if (u < term + m[2] * r * 0.5f) continue;
            if (std::sqrt(mx * mx + my * my) + m[2] * r > r) continue;
            ImVec2 c{moonP.x + mx, moonP.y + my};
            dl->AddCircleFilled(c, m[2] * r, IM_COL32(186, 183, 176, 130), 24);
        }
        dl->PopClipRect();
    }
    addRadialGlow(dl, moonP, r * 0.86f, r,
                  IM_COL32(120, 116, 108, 0), IM_COL32(120, 116, 108, 70));
}

bool DrawGroundEclipseView(Scene& scene, PanelState& ps, const EclipseEvent* e,
                           ImVec2 origin, float w, float h, bool hovered,
                           float topInset) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = origin, p1{origin.x + w, origin.y + h};
    const bool freeView = (e == nullptr);
    const bool solar = freeView || e->kind == EclipseEvent::Solar;
    float& fovDeg = freeView ? ps.freeGroundFovDeg : ps.groundFovDeg;

    double ut = scene.clock().jd - kJ2K;
    const double nowTd = ut + dt_T(ut);

    double lon = ps.observerLongitude, lat = ps.observerLatitude;
    bool followed = false;
    if (!freeView && ps.groundBestSeat && bestObserver(ps, *e, lon, lat)) followed = true;

    SkyView sky = cachedSkyView(nowTd, lon, lat, ps.observerAltitudeKm);

    // ---- Input: look around, and zoom the field of view ---------------------
    fovDeg = std::clamp(fovDeg, 0.6f, 110.0f);
    if (hovered) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            float ppd = (float)(0.5 * std::min(w, h) / std::tan(deg2rad(fovDeg * 0.5)))
                      * (float)(kPI / 180.0);
            ps.groundLookYawDeg   -= io.MouseDelta.x / std::max(ppd, 1e-3f);
            ps.groundLookPitchDeg += io.MouseDelta.y / std::max(ppd, 1e-3f);
        }
        if (io.MouseWheel != 0.0f)
            fovDeg *= std::pow(0.88f, std::clamp(io.MouseWheel, -8.0f, 8.0f));
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            ps.groundLookYawDeg = ps.groundLookPitchDeg = 0.0f;
            ps.groundResetAnchor = true;
        }
    }
    fovDeg = std::clamp(fovDeg, 0.6f, 110.0f);
    ps.groundLookYawDeg = std::clamp(ps.groundLookYawDeg, -180.0f, 180.0f);
    ps.groundLookPitchDeg = std::clamp(ps.groundLookPitchDeg, -89.0f, 89.0f);

    const SkyBodyView& target = solar ? sky.sun : sky.moon;
    // Free view: face south, 25 degrees up, so sky and horizon share the frame.
    const int anchorKey = freeView ? -2 : ps.selectedEclipse;
    // Anchor the observer's horizontal camera orientation once on entry,
    // eclipse/observer switch, or explicit recentre. During playback the
    // camera stays fixed to the ground so terrain, trees, and mountains never
    // move or spin with simulation time.
    static GroundCameraAnchor s_anchor;
    if (ps.groundResetAnchor ||
        GroundAnchorNeedsReset(s_anchor, anchorKey, ps.groundBestSeat, lon, lat)) {
        s_anchor.valid = true;
        s_anchor.eclipseIndex = anchorKey;
        s_anchor.bestSeat = ps.groundBestSeat;
        s_anchor.observerLon = lon;
        s_anchor.observerLat = lat;
        s_anchor.baseAzDeg = freeView ? 180.0 : target.azimuthDeg;
        s_anchor.baseAltDeg = freeView ? 25.0 : std::clamp(target.altitudeDeg, -89.8, 89.8);
        ps.groundResetAnchor = false;
    }

    SkyProjection proj;
    proj.centre = ImVec2(origin.x + w * 0.5f, origin.y + h * 0.5f);
    proj.k = (float)(0.5 * std::min(w, h) / std::tan(deg2rad(fovDeg * 0.5)));
    ComputeGroundViewOrientation(s_anchor, ps.groundLookYawDeg, ps.groundLookPitchDeg,
                                 proj.viewAz, proj.viewAlt);

    // Two independent terms: how much of the Sun is left (the eclipse) and where
    // the Sun is (the ordinary day and night). A lunar eclipse leaves the first
    // alone - it is the Moon being eclipsed, not the sky - and lets the second
    // decide, which is why the Moon can be in the umbra before the sky is dark.
    const float light = solar ? (float)sky.daylight : 1.0f;
    const float sunLight = clamp01f((float)((sky.sun.altitudeDeg + 6.0) / 10.0));
    const float skyLight = light * sunLight;

    // ---- Sky ---------------------------------------------------------------
    dl->PushClipRect(p0, p1, true);
    const int bands = 44;
    for (int i = 0; i < bands; ++i) {
        float y0 = p0.y + (h * i) / bands, y1 = p0.y + (h * (i + 1)) / bands;
        RGB c0 = skyColour(proj.altitudeAtRow(y0), sky.sun.altitudeDeg, light);
        RGB c1 = skyColour(proj.altitudeAtRow(y1), sky.sun.altitudeDeg, light);
        dl->AddRectFilledMultiColor(ImVec2(p0.x, y0), ImVec2(p1.x, y1),
                                    toCol(c0), toCol(c0), toCol(c1), toCol(c1));
    }
    const float bodyScale = ComputeGroundBodyScale(fovDeg, ps.groundMagnifyBodies);
    const double lstDeg = localSiderealDeg(ut, lon);
    float starVis = clamp01f(1.0f - skyLight * 2.4f);
    if (ps.milkyWay)
        drawGroundMilkyWay(dl, proj, p0, p1, starVis, lstDeg, lat, scene.clock().jd,
                           ps.milkyWayBrightness);
    if (ps.realStars)
        drawHipparcosStars(dl, proj, p0, p1, starVis, lstDeg, lat, bodyScale,
                           scene.clock().jd, ps.starDensity, fovDeg);
    else
        drawStars(dl, proj, p0, p1, starVis, lstDeg, lat, bodyScale);
    drawGroundConstellations(dl, ps, proj, p0, p1, starVis, lstDeg, lat, scene.clock().jd);

    // ---- Procedural ground scene & clouds ----------------------------------
    const GroundSceneMesh& gMesh = cachedGroundScene(ps.groundScene);
    const GroundLighting gLight = ComputeGroundLighting(
        sky.sun.altitudeDeg, sky.sun.azimuthDeg, light,
        sky.moon.altitudeDeg, sky.moon.azimuthDeg,
        (float)sky.moonIllum, (solar || freeView) ? 0.0f : (float)sky.umbralMagnitude);

    // Clouds drift very gently with wall-clock time (never with celestial rotation).
    const double cloudDriftDeg = std::fmod(ImGui::GetTime() * 0.04, 360.0);
    drawGroundClouds(dl, proj, gMesh, gLight, p0, p1, cloudDriftDeg);
    drawGroundSceneMesh(dl, proj, gMesh, gLight, p0, p1);

    // ---- The bodies --------------------------------------------------------
    // Clipped at the mathematical horizon so the ground occludes anything below
    // the horizon, while above-horizon Sun, Moon, planets, and corona are never
    // wrongly blocked by procedural clouds, mountains, or trees.
    const bool targetUp = target.altitudeDeg > -target.radiusDeg;
    const bool sunUp  = sky.sun.altitudeDeg  > -sky.sun.radiusDeg;
    const bool moonUp = sky.moon.altitudeDeg > -sky.moon.radiusDeg;
    const float hy = proj.horizonY();
    if (hy > p0.y) {
        dl->PushClipRect(p0, ImVec2(p1.x, std::min(p1.y, hy)), true);
        drawGroundPlanets(dl, scene, ps, proj, p0, p1, skyLight, lstDeg, lat, bodyScale);
        if (freeView) {
            if (sunUp) {
                ImVec2 sp = proj.project(sky.sun.azimuthDeg, sky.sun.altitudeDeg);
                drawOrdinarySun(dl, sky, proj, sp, bodyScale);
            }
            if (moonUp) {
                ImVec2 mp = proj.project(sky.moon.azimuthDeg, sky.moon.altitudeDeg);
                drawOrdinaryMoon(dl, sky, proj, mp, bodyScale);
            }
        } else if (targetUp) {
            ImVec2 tp = proj.project(target.azimuthDeg, target.altitudeDeg);
            if (solar) drawSolarSky(dl, sky, proj, tp, bodyScale);
            else       drawLunarSky(dl, sky, proj, tp, bodyScale);
        }
        dl->PopClipRect();
    }
    if (ps.realStars && starVis > 0.02f && ps.selectedStar >= 0) {
        const auto& cat = hipparcosStars();
        if ((size_t)ps.selectedStar < cat.size() && hy > p0.y) {
            const CatalogStar& st = cat[(size_t)ps.selectedStar];
            double v[3] = {st.dir[0], st.dir[1], st.dir[2]};
            double az, alt;
            j2000ToHoriz(v, scene.clock().jd, lstDeg, lat, az, alt);
            const double a = deg2rad(alt), z = deg2rad(az);
            const double va = deg2rad(proj.viewAlt), vaz = deg2rad(proj.viewAz);
            const double along = std::cos(a) * std::cos(va) * std::cos(z - vaz) +
                                 std::sin(a) * std::sin(va);
            if (alt > 0.2 && along > 1e-4) {
                ImVec2 sp = proj.project(az, alt);
                const float b = std::clamp((6.8f - st.mag) / 7.6f, 0.0f, 1.0f);
                const float uiScale = std::clamp(ImGui::GetFontSize() / 16.0f, 0.75f, 2.5f);
                const float starRadius = (0.55f + 2.6f * std::pow(b, 1.2f)) * uiScale *
                                         (1.0f + 0.45f * clamp01f((bodyScale - 1.0f) / 10.0f));
                if (sp.x >= p0.x && sp.x <= p1.x && sp.y >= p0.y && sp.y <= p1.y) {
                    dl->PushClipRect(p0, ImVec2(p1.x, std::min(p1.y, hy)), true);
                    DrawStarSelectionRing(dl, sp, starRadius);
                    dl->PopClipRect();
                }
            }
        }
    }
    drawHorizonCompass(dl, proj, ps, p0, p1, gMesh.id == GS_Blank);
    dl->PopClipRect();

    // ---- Readout -----------------------------------------------------------
    // Same translucent slab as the body card in the orbital view: the view is
    // the subject, and a framed window would read as furniture.
    {
        std::vector<std::pair<std::string, std::string>> rows;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "%.3f°%s  %.3f°%s",
                      std::fabs(lon), lon >= 0 ? "E" : "W",
                      std::fabs(lat), lat >= 0 ? "N" : "S");
        rows.push_back({UI(ps, "观测地", "Observer"),
                        std::string(buf) + (followed ? UI(ps, "  最佳观测点", "  best seat")
                                                     : UI(ps, "  本地", "  local"))});
        rows.push_back({UI(ps, "时刻", "Time"), localStamp(nowTd, ps.timezoneHours)});
        if (freeView) {
            // Observer and local time only: no eclipse magnitude or phase.
        } else if (solar) {
            std::snprintf(buf, sizeof(buf), "%.3f", sky.magnitude);
            rows.push_back({UI(ps, "食分", "Magnitude"), buf});
            // A hair under total is not total, and rounding it up to 100%
            // contradicts the phase on the line below.
            double pct = sky.obscuration * 100.0;
            if (!sky.total && pct > 99.9) pct = 99.9;
            std::snprintf(buf, sizeof(buf), "%.1f%%", pct);
            rows.push_back({UI(ps, "面积食分", "Obscuration"), buf});
            std::snprintf(buf, sizeof(buf), "%.1f° / %.1f°",
                          sky.sun.altitudeDeg, sky.sun.azimuthDeg);
            rows.push_back({UI(ps, "高度/方位", "Alt / Az"), buf});
            const char* state = sky.total   ? UI(ps, "全食", "Totality")
                              : sky.annular ? UI(ps, "环食", "Annular")
                              : sky.obscuration > 0.0 ? UI(ps, "偏食中", "Partial")
                                                      : UI(ps, "未开始 / 已结束", "Not in progress");
            rows.push_back({UI(ps, "阶段", "Phase"), state});
        } else {
            std::snprintf(buf, sizeof(buf), "%.3f", sky.umbralMagnitude);
            rows.push_back({UI(ps, "本影食分", "Umbral mag."), buf});
            std::snprintf(buf, sizeof(buf), "%.3f", sky.penumbralMagnitude);
            rows.push_back({UI(ps, "半影食分", "Penumbral mag."), buf});
            std::snprintf(buf, sizeof(buf), "%.1f° / %.1f°",
                          sky.moon.altitudeDeg, sky.moon.azimuthDeg);
            rows.push_back({UI(ps, "高度/方位", "Alt / Az"), buf});
            const char* state = sky.umbralMagnitude >= 1.0 ? UI(ps, "月全食", "Total")
                              : sky.umbralMagnitude > 0.0  ? UI(ps, "月偏食", "Partial")
                              : sky.penumbralMagnitude > 0.0 ? UI(ps, "半影食", "Penumbral")
                                                             : UI(ps, "未开始 / 已结束", "Not in progress");
            rows.push_back({UI(ps, "阶段", "Phase"), state});
        }

        float labelW = 0.0f, valueW = 0.0f;
        for (auto& r : rows) {
            labelW = std::max(labelW, ImGui::CalcTextSize(r.first.c_str()).x);
            valueW = std::max(valueW, ImGui::CalcTextSize(r.second.c_str()).x);
        }
        float lineH = ImGui::GetTextLineHeightWithSpacing();
        float padX = UiS(11.0f), padY = UiS(9.0f), gap = UiS(12.0f);
        ImVec2 c0{p0.x + UiS(12.0f), p0.y + std::max(topInset, UiS(46.0f))};
        ImVec2 c1{c0.x + padX * 2 + labelW + gap + valueW, c0.y + padY * 2 + lineH * rows.size()};
        dl->AddRectFilled(c0, c1, IM_COL32(8, 12, 22, 170), UiS(6.0f));
        dl->AddRect(c0, c1, IM_COL32(120, 160, 210, 70), UiS(6.0f), 0, 1.0f);
        float ty = c0.y + padY;
        for (auto& r : rows) {
            dl->AddText(ImVec2(c0.x + padX, ty), IM_COL32(158, 186, 220, 225), r.first.c_str());
            dl->AddText(ImVec2(c0.x + padX + labelW + gap, ty), IM_COL32(232, 240, 250, 245),
                        r.second.c_str());
            ty += lineH;
        }

        // When the body is under the horizon there is nothing to look at, and
        // saying why is more use than an empty sky.
        if (!targetUp && !freeView) {
            // Which is not a failure but the ordinary case: most of the planet
            // is facing the wrong way during any given eclipse. Say where the
            // button is rather than leaving an empty sky to be puzzled over.
            const char* msg;
            if (followed)
                msg = solar ? UI(ps, "此刻太阳在地平线下", "The Sun is below the horizon")
                            : UI(ps, "此刻月亮在地平线下", "The Moon is below the horizon");
            else
                msg = solar ? UI(ps, "此地看不到：太阳在地平线下，试试「最佳观测点」",
                                     "Not visible here: the Sun is below the horizon - try the best seat")
                            : UI(ps, "此地看不到：月亮在地平线下，试试「最佳观测点」",
                                     "Not visible here: the Moon is below the horizon - try the best seat");
            ImVec2 ts = ImGui::CalcTextSize(msg);
            ImVec2 mp{proj.centre.x - ts.x * 0.5f, proj.centre.y - ts.y * 0.5f};
            dl->AddRectFilled(ImVec2(mp.x - UiS(10.0f), mp.y - UiS(6.0f)),
                              ImVec2(mp.x + ts.x + UiS(10.0f), mp.y + ts.y + UiS(6.0f)),
                              IM_COL32(10, 14, 24, 190), UiS(5.0f));
            dl->AddText(mp, IM_COL32(240, 214, 170, 240), msg);
        }
    }

    // ---- Hint --------------------------------------------------------------
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s  %.1f°",
                      GetTouchMode()
                          ? UI(ps, "拖动看四周，双指开合缩放，双击归位。视场",
                                   "Drag to look around, pinch to zoom, double-tap to recentre. FOV")
                          : UI(ps, "拖动看四周，滚轮缩放，双击归位。视场",
                                   "Drag to look around, wheel to zoom, double-click to recentre. FOV"),
                      fovDeg);
        ImVec2 ts = ImGui::CalcTextSize(buf);
        ImVec2 hp{p0.x + UiS(12.0f), p1.y - ts.y - UiS(14.0f)};
        dl->AddRectFilled(ImVec2(hp.x - UiS(8.0f), hp.y - UiS(5.0f)),
                          ImVec2(hp.x + ts.x + UiS(8.0f), hp.y + ts.y + UiS(5.0f)),
                          IM_COL32(6, 10, 20, 140), UiS(4.0f));
        dl->AddText(hp, IM_COL32(150, 178, 208, 210), buf);
    }


    // ---- Pick a bright star ------------------------------------------------
    if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        ImVec2 dd = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
        if (dd.x * dd.x + dd.y * dd.y < 25.0f && starVis > 0.05f) {
            const auto& cat = hipparcosStars();
            static const float kLimits[4] = {5.0f, 6.5f, 8.0f, 99.0f};
            int density = std::clamp(ps.starDensity, 0, 3);
            int n = ps.realStars ? (density >= 3 ? (int)cat.size()
                                    : std::min((int)cat.size(), hipparcosCountToMag(kLimits[density])))
                                 : 0;
            // Prefer named / bright stars: search up to naked-eye limit at least.
            if (ps.realStars && n < hipparcosCountToMag(6.5f)) n = std::min((int)cat.size(), hipparcosCountToMag(6.5f));
            float best = StarPickRadius();
            int bestIdx = -1;
            ImVec2 m = io.MousePos;
            for (int i = 0; i < n; ++i) {
                const CatalogStar& st = cat[(size_t)i];
                if (st.mag > 6.5f) break;
                double v[3] = {st.dir[0], st.dir[1], st.dir[2]};
                double az, alt;
                j2000ToHoriz(v, scene.clock().jd, lstDeg, lat, az, alt);
                if (alt < 0.2) continue;
                double dAz = az - proj.viewAz;
                while (dAz < -180) dAz += 360;
                while (dAz > 180) dAz -= 360;
                if (std::fabs(dAz) > 89.0 && proj.viewAlt < 70.0) continue;
                ImVec2 sp = proj.project(az, alt);
                float dx = sp.x - m.x, dy = sp.y - m.y;
                float d = std::sqrt(dx*dx + dy*dy);
                if (d < best) { best = d; bestIdx = i; }
            }
            if (bestIdx >= 0) ps.selectedStar = bestIdx;
        }
    }

    return true;
}

bool GroundEclipseViewActive(const PanelState& ps) {
    const bool selected = ps.selectedEclipse >= 0 &&
                          ps.selectedEclipse < (int)ps.eclipseEvents.size();
    if (!selected) return ps.groundFreeView;
    return ps.selectedEclipse >= 0 &&
           ps.selectedEclipse < (int)ps.eclipseEvents.size() &&
           ps.vpEclipseView == PanelState::EV_Ground;
}

void ApplyGroundViewZoom(PanelState& ps, float factor) {
    if (!(factor > 0.0f) || !std::isfinite(factor)) return;
    // Spreading the fingers is factor < 1 and should narrow the field, matching
    // the solar-system camera where the same gesture flies closer.
    const bool selected = ps.selectedEclipse >= 0 &&
                          ps.selectedEclipse < (int)ps.eclipseEvents.size();
    float& fov = (ps.groundFreeView && !selected) ? ps.freeGroundFovDeg : ps.groundFovDeg;
    fov = std::clamp(fov * factor, 0.6f, 110.0f);
}

void SetGroundSkyTexture(unsigned int tex) { g_groundSkyTex = tex; }

} // namespace sx
