#include "star_catalog.h"
#include "hipparcos_data.h"

#include <algorithm>
#include <cmath>

namespace sx {

namespace {
const double kPi = 3.14159265358979323846;
const double kDeg = kPi / 180.0;
const double kArcsec = kDeg / 3600.0;

std::uint32_t rdU32(const std::uint8_t* p) {
    return (std::uint32_t)p[0] | ((std::uint32_t)p[1] << 8) |
           ((std::uint32_t)p[2] << 16) | ((std::uint32_t)p[3] << 24);
}
std::int32_t rdI32(const std::uint8_t* p) { return (std::int32_t)rdU32(p); }
std::int16_t rdI16(const std::uint8_t* p) {
    return (std::int16_t)((std::uint16_t)p[0] | ((std::uint16_t)p[1] << 8));
}
}  // namespace

const std::vector<CatalogStar>& hipparcosStars() {
    static std::vector<CatalogStar> stars = [] {
        std::vector<CatalogStar> v;
        const int n = kHipparcosStarCount;
        if (kHipparcosDataSize < (std::size_t)n * 12) return v;
        v.reserve((std::size_t)n);
        for (int i = 0; i < n; ++i) {
            const std::uint8_t* p = kHipparcosData + (std::size_t)i * 12;
            CatalogStar s;
            s.raDeg  = (float)(rdU32(p) / 3.6e6);
            s.decDeg = (float)(rdI32(p + 4) / 3.6e6);
            s.mag    = rdI16(p + 8) / 1000.0f;
            s.bv     = rdI16(p + 10) / 1000.0f;
            double ra = s.raDeg * kDeg, de = s.decDeg * kDeg;
            s.dir[0] = (float)(std::cos(de) * std::cos(ra));
            s.dir[1] = (float)(std::cos(de) * std::sin(ra));
            s.dir[2] = (float)(std::sin(de));
            v.push_back(s);
        }
        return v;
    }();
    return stars;
}

int hipparcosCountToMag(float magLimit) {
    const auto& s = hipparcosStars();
    auto it = std::upper_bound(s.begin(), s.end(), magLimit,
                               [](float m, const CatalogStar& c) { return m < c.mag; });
    return (int)(it - s.begin());
}

void starColourFromBV(float bv, float rgb[3]) {
    // Ballesteros (2012): B-V -> effective temperature, then a black-body
    // colour approximation (Tanner Helland), normalised to max = 1.
    bv = std::clamp(bv, -0.4f, 2.0f);
    double t = 4600.0 * (1.0 / (0.92 * bv + 1.7) + 1.0 / (0.92 * bv + 0.62));
    double x = t / 100.0;
    double r, g, b;
    if (x <= 66.0) {
        r = 255.0;
        g = 99.4708025861 * std::log(x) - 161.1195681661;
    } else {
        r = 329.698727446 * std::pow(x - 60.0, -0.1332047592);
        g = 288.1221695283 * std::pow(x - 60.0, -0.0755148492);
    }
    if (x >= 66.0) b = 255.0;
    else if (x <= 19.0) b = 0.0;
    else b = 138.5177312231 * std::log(x - 10.0) - 305.0447927307;
    r = std::clamp(r, 0.0, 255.0);
    g = std::clamp(g, 0.0, 255.0);
    b = std::clamp(b, 0.0, 255.0);
    double mx = std::max(r, std::max(g, b));
    if (mx < 1.0) mx = 1.0;
    // Keep the tint gentle: real stars look nearly white to the eye.
    auto soften = [&](double c) { return (float)(0.35 + 0.65 * c / mx); };
    rgb[0] = soften(r);
    rgb[1] = soften(g);
    rgb[2] = soften(b);
}

void precessionMatrixJ2000ToDate(double jd, double m[9]) {
    // Meeus, Astronomical Algorithms, ch. 21 (IAU 1976 precession).
    double T = (jd - 2451545.0) / 36525.0;
    double zeta  = (2306.2181 * T + 0.30188 * T * T + 0.017998 * T * T * T) * kArcsec;
    double z     = (2306.2181 * T + 1.09468 * T * T + 0.018203 * T * T * T) * kArcsec;
    double theta = (2004.3109 * T - 0.42665 * T * T - 0.041833 * T * T * T) * kArcsec;
    double cz = std::cos(zeta), sz = std::sin(zeta);
    double cZ = std::cos(z), sZ = std::sin(z);
    double ct = std::cos(theta), st = std::sin(theta);
    m[0] =  cz * ct * cZ - sz * sZ;
    m[1] = -sz * ct * cZ - cz * sZ;
    m[2] = -st * cZ;
    m[3] =  cz * ct * sZ + sz * cZ;
    m[4] = -sz * ct * sZ + cz * cZ;
    m[5] = -st * sZ;
    m[6] =  cz * st;
    m[7] = -sz * st;
    m[8] =  ct;
}

void applyPrecession(const double m[9], const float v[3], double out[3]) {
    out[0] = m[0] * v[0] + m[1] * v[1] + m[2] * v[2];
    out[1] = m[3] * v[0] + m[4] * v[1] + m[5] * v[2];
    out[2] = m[6] * v[0] + m[7] * v[1] + m[8] * v[2];
}

void equatorialDateToWorld(double raRad, double decRad, double jd, float out[3]) {
    double T = (jd - 2451545.0) / 36525.0;
    // Mean obliquity of date (same polynomial Scene uses for the Earth's tilt).
    double eps = (84381.448 - 46.8150 * T - 0.00059 * T * T + 0.001813 * T * T * T) * kArcsec;
    double x = std::cos(decRad) * std::cos(raRad);
    double y = std::cos(decRad) * std::sin(raRad);
    double zz = std::sin(decRad);
    double ce = std::cos(eps), se = std::sin(eps);
    double ex = x;
    double ey = y * ce + zz * se;
    double ez = -y * se + zz * ce;
    // ecliptic (X equinox, Y in plane, Z north) -> world (x, z, -y)
    out[0] = (float)ex;
    out[1] = (float)ez;
    out[2] = (float)(-ey);
}

}  // namespace sx
