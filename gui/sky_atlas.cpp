#include "sky_atlas.h"

#include "sky_data.h"
#include "star_catalog.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sx {

namespace {
const double kPi = 3.14159265358979323846;
const double kDeg = kPi / 180.0;

// J2000 equatorial -> galactic (Hipparcos documentation, eq. 1.5.11).
const double kEqToGal[9] = {
    -0.0548755604, -0.8734370902, -0.4838350155,
     0.4941094279, -0.4448296300,  0.7469822445,
    -0.8676661490, -0.1980763734,  0.4559837762,
};

// B1875.0 in Julian days (boundaries are defined in B1875 equatorial coords).
const double kJD1875 = 2405889.25855;

struct Poly {
    int con = 0;
    std::vector<double> v;  // xyz triples, B1875 equatorial
};

const std::vector<Poly>& boundaryPolys() {
    static std::vector<Poly> polys = [] {
        std::vector<Poly> out;
        for (int i = 0; i < kSkyBoundaryCount; ++i) {
            int c = kSkyBoundaryCon[i];
            if (out.empty() || out.back().con != c) {
                Poly p; p.con = c; out.push_back(p);
            }
            double ra = kSkyBoundaryRa[i] * kDeg, de = kSkyBoundaryDec[i] * kDeg;
            out.back().v.push_back(std::cos(de) * std::cos(ra));
            out.back().v.push_back(std::cos(de) * std::sin(ra));
            out.back().v.push_back(std::sin(de));
        }
        return out;
    }();
    return polys;
}

// Spherical winding of polygon around p. The stored outlines wind clockwise
// around their constellation, so inside gives about -2 pi.
double winding(const double p[3], const std::vector<double>& poly) {
    const int n = (int)(poly.size() / 3);
    double s = 0.0;
    for (int i = 0; i < n; ++i) {
        const double* a = &poly[(size_t)i * 3];
        const double* b = &poly[(size_t)((i + 1) % n) * 3];
        double da = a[0]*p[0] + a[1]*p[1] + a[2]*p[2];
        double db = b[0]*p[0] + b[1]*p[1] + b[2]*p[2];
        double ta[3] = {a[0]-da*p[0], a[1]-da*p[1], a[2]-da*p[2]};
        double tb[3] = {b[0]-db*p[0], b[1]-db*p[1], b[2]-db*p[2]};
        double cx = ta[1]*tb[2] - ta[2]*tb[1];
        double cy = ta[2]*tb[0] - ta[0]*tb[2];
        double cz = ta[0]*tb[1] - ta[1]*tb[0];
        double sn = p[0]*cx + p[1]*cy + p[2]*cz;
        double cs = ta[0]*tb[0] + ta[1]*tb[1] + ta[2]*tb[2];
        s += std::atan2(sn, cs);
    }
    return s;
}
}  // namespace

void j2000ToGalactic(const double v[3], double& lDeg, double& bDeg) {
    double g[3];
    for (int r = 0; r < 3; ++r)
        g[r] = kEqToGal[r*3]*v[0] + kEqToGal[r*3+1]*v[1] + kEqToGal[r*3+2]*v[2];
    double l = std::atan2(g[1], g[0]) / kDeg;
    if (l < 0) l += 360.0;
    lDeg = l;
    bDeg = std::asin(std::clamp(g[2], -1.0, 1.0)) / kDeg;
}

void galacticToPanoramaUV(double lDeg, double bDeg, double& u, double& v) {
    double l = std::fmod(lDeg, 360.0);
    if (l > 180.0) l -= 360.0;
    if (l < -180.0) l += 360.0;
    u = 0.5 - l / 360.0;
    if (u >= 1.0) u -= 1.0;
    if (u < 0.0) u += 1.0;
    v = 0.5 + bDeg / 180.0;
}

void skyJ2000ToDateMatrix(double jd, double m[9]) {
    precessionMatrixJ2000ToDate(jd, m);
}

void skyDateToJ2000(double jd, const double vDate[3], double out[3]) {
    double m[9];
    precessionMatrixJ2000ToDate(jd, m);
    // transpose = inverse
    out[0] = m[0]*vDate[0] + m[3]*vDate[1] + m[6]*vDate[2];
    out[1] = m[1]*vDate[0] + m[4]*vDate[1] + m[7]*vDate[2];
    out[2] = m[2]*vDate[0] + m[5]*vDate[1] + m[8]*vDate[2];
}

int constellationOfJ2000(const double v[3]) {
    double m[9];
    precessionMatrixJ2000ToDate(kJD1875, m);
    float f[3] = {(float)v[0], (float)v[1], (float)v[2]};
    double p[3];
    applyPrecession(m, f, p);
    double n = std::sqrt(p[0]*p[0] + p[1]*p[1] + p[2]*p[2]);
    if (n > 0) { p[0] /= n; p[1] /= n; p[2] /= n; }
    for (const Poly& poly : boundaryPolys()) {
        if (winding(p, poly.v) < -kPi) return poly.con;
    }
    return -1;
}

void skyLineEndpoint(int id, double out[3]) {
    if (id < 0) {
        int k = -1 - id;
        if (k < kSkyExtraVertexCount) {
            for (int i = 0; i < 3; ++i) out[i] = kSkyExtraVertex[k][i];
            return;
        }
        out[0] = 1; out[1] = 0; out[2] = 0;
        return;
    }
    const auto& s = hipparcosStars();
    if (id < (int)s.size()) {
        for (int i = 0; i < 3; ++i) out[i] = s[(size_t)id].dir[i];
        return;
    }
    out[0] = 1; out[1] = 0; out[2] = 0;
}

bool starInfo(int index, StarInfo& out) {
    const auto& s = hipparcosStars();
    if (index < 0 || index >= (int)s.size()) return false;
    const CatalogStar& c = s[(size_t)index];
    out = StarInfo{};
    out.index = index;
    out.hip = (int)kSkyHip[index];
    out.raDeg = c.raDeg;
    out.decDeg = c.decDeg;
    out.mag = c.mag;
    out.bv = c.bv;
    int plx = kSkyParallaxCentiMas[index];
    if (plx != -32768) { out.hasParallax = true; out.parallaxMas = plx / 100.0f; }
    out.spectral = kSkySpectral[kSkySpectralIndex[index]];
    int lo = 0, hi = kSkyNameCount;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if ((int)kSkyNames[mid].star < index) lo = mid + 1; else hi = mid;
    }
    if (lo < kSkyNameCount && (int)kSkyNames[lo].star == index) {
        out.iauName = kSkyNames[lo].iau;
        out.zhName = kSkyNames[lo].zh;
    }
    double v[3] = {c.dir[0], c.dir[1], c.dir[2]};
    out.constellation = constellationOfJ2000(v);
    return true;
}

}  // namespace sx
