// Checks the embedded Hipparcos table and the precession used by the star
// backgrounds. Reference positions are the SIMBAD/Hipparcos J2000 values.
#include "../gui/star_catalog.h"
#include "../gui/hipparcos_data.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace sx;

static int failures = 0;
#define CHECK(cond, ...)                                   \
    do {                                                   \
        if (!(cond)) {                                     \
            ++failures;                                    \
            std::printf("FAIL: " __VA_ARGS__);             \
            std::printf("\n");                             \
        }                                                  \
    } while (0)

static double sepArcsec(double ra1, double de1, double ra2, double de2) {
    const double d = 3.14159265358979323846 / 180.0;
    double a1 = ra1 * d, d1 = de1 * d, a2 = ra2 * d, d2 = de2 * d;
    double c = std::sin(d1) * std::sin(d2) + std::cos(d1) * std::cos(d2) * std::cos(a1 - a2);
    c = std::fmax(-1.0, std::fmin(1.0, c));
    return std::acos(c) / d * 3600.0;
}

static const CatalogStar* nearest(double ra, double de) {
    const auto& s = hipparcosStars();
    const CatalogStar* best = nullptr;
    double bd = 1e9;
    for (const auto& c : s) {
        double d = sepArcsec(ra, de, c.raDeg, c.decDeg);
        if (d < bd) { bd = d; best = &c; }
    }
    return best;
}

int main() {
    const auto& stars = hipparcosStars();
    std::printf("Hipparcos stars: %zu, bytes: %zu\n", stars.size(), kHipparcosDataSize);
    CHECK(kHipparcosStarCount == 117955, "expected 117955 stars, got %d", kHipparcosStarCount);
    CHECK(stars.size() == (size_t)kHipparcosStarCount, "decoded count mismatch");
    CHECK(kHipparcosDataSize == (size_t)kHipparcosStarCount * 12, "data size mismatch");

    bool sorted = true;
    for (size_t i = 1; i < stars.size(); ++i)
        if (stars[i].mag < stars[i - 1].mag) { sorted = false; break; }
    CHECK(sorted, "table is not sorted by magnitude");

    int n65 = hipparcosCountToMag(6.5f);
    std::printf("stars <= 6.5: %d, <= 5.0: %d, <= 8.0: %d\n", n65,
                hipparcosCountToMag(5.0f), hipparcosCountToMag(8.0f));
    CHECK(n65 > 8000 && n65 < 9500, "naked-eye count unexpected: %d", n65);
    CHECK(hipparcosCountToMag(99.0f) == (int)stars.size(), "all-sky count mismatch");

    struct Ref { const char* name; double ra; double de; double mag; double bv; };
    // J2000 positions (deg), V, B-V.
    const Ref refs[] = {
        {"Sirius",    101.287155, -16.716116, -1.46,  0.009},
        {"Vega",      279.234735,  38.783689,  0.03, -0.001},
        {"Polaris",    37.954561,  89.264109,  1.98,  0.60 },
        {"Betelgeuse", 88.792939,   7.407064,  0.42,  1.85 },
        {"Rigel",      78.634467,  -8.201638,  0.13, -0.03 },
        {"Arcturus",  213.915300,  19.182409, -0.05,  1.23 },
        {"Aldebaran",  68.980163,  16.509302,  0.86,  1.54 },
    };
    for (const Ref& r : refs) {
        const CatalogStar* s = nearest(r.ra, r.de);
        if (!s) { CHECK(false, "%s not found", r.name); continue; }
        double sep = sepArcsec(r.ra, r.de, s->raDeg, s->decDeg);
        std::printf("%-10s RA %.5f Dec %.5f V %.2f B-V %.3f  sep %.2f\"\n",
                    r.name, s->raDeg, s->decDeg, s->mag, s->bv, sep);
        // Proper motion is large for Sirius/Arcturus; after carrying it from
        // J1991.25 to J2000 the match should be within a few arcseconds.
        CHECK(sep < 5.0, "%s position off by %.2f arcsec", r.name, sep);
        CHECK(std::fabs(s->mag - r.mag) < 0.15, "%s magnitude %.2f vs %.2f", r.name, s->mag, r.mag);
        CHECK(std::fabs(s->bv - r.bv) < 0.4, "%s B-V %.3f vs %.3f", r.name, s->bv, r.bv);
    }

    // Precession: J2000 -> J2000 is identity; the pole moves ~0.32 deg by 2026.
    double P[9];
    precessionMatrixJ2000ToDate(2451545.0, P);
    CHECK(std::fabs(P[0] - 1) < 1e-12 && std::fabs(P[4] - 1) < 1e-12 && std::fabs(P[8] - 1) < 1e-12,
          "precession at J2000 is not identity");
    const CatalogStar* pol = nearest(37.954561, 89.264109);
    double jd2026 = 2461041.5;  // 2026-01-01
    precessionMatrixJ2000ToDate(jd2026, P);
    double e[3];
    applyPrecession(P, pol->dir, e);
    double ra = std::atan2(e[1], e[0]) * 180.0 / 3.14159265358979323846;
    if (ra < 0) ra += 360.0;
    double de = std::asin(e[2]) * 180.0 / 3.14159265358979323846;
    double moved = sepArcsec(pol->raDeg, pol->decDeg, ra, de);
    std::printf("Polaris of-date 2026: RA %.5f Dec %.5f (moved %.1f\")\n", ra, de, moved);
    // Polaris J2026 approx RA 02h 31m ... Dec about +89.35 (precession carries it poleward? actually declination increases toward 2100)
    CHECK(moved > 300.0 && moved < 1500.0, "precession shift unexpected: %.1f\"", moved);
    CHECK(de > pol->decDeg, "Polaris declination should increase toward the pole's approach");

    // World frame: north celestial pole of date should land where the Earth
    // pole is drawn: (0, cos eps, -sin eps).
    float w[3];
    equatorialDateToWorld(0.0, 3.14159265358979323846 / 2.0, jd2026, w);
    double T = (jd2026 - 2451545.0) / 36525.0;
    double eps = (23.4392911 - 0.0130041667 * T) * 3.14159265358979323846 / 180.0;
    std::printf("NCP world: %.5f %.5f %.5f expected 0 %.5f %.5f\n", w[0], w[1], w[2],
                std::cos(eps), -std::sin(eps));
    CHECK(std::fabs(w[0]) < 1e-4 && std::fabs(w[1] - std::cos(eps)) < 1e-3 &&
          std::fabs(w[2] + std::sin(eps)) < 1e-3, "north celestial pole not aligned with Earth axis");
    // Vernal equinox of date -> world +X.
    equatorialDateToWorld(0.0, 0.0, jd2026, w);
    CHECK(std::fabs(w[0] - 1) < 1e-5 && std::fabs(w[1]) < 1e-5 && std::fabs(w[2]) < 1e-5,
          "equinox not on +X");

    if (failures) { std::printf("%d check(s) failed\n", failures); return 1; }
    std::printf("hipparcos checks passed\n");
    return 0;
}
