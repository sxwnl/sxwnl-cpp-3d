// Hipparcos star catalogue used for the real star background.
//
// Data: ESA Hipparcos main catalogue (CDS VizieR I/239), reduced by
// tools/gen_hipparcos.py to 12 bytes per star and embedded in
// gui/hipparcos_data.cpp. Positions are J2000.0 (proper motion carried from
// the catalogue epoch J1991.25). The planets in this program are referred to
// the mean equinox and ecliptic of date, so both star views rotate the J2000
// directions to the equinox of date (IAU 1976 precession) before drawing.
#pragma once

#include <vector>

namespace sx {

struct CatalogStar {
    float raDeg = 0.0f;    // J2000.0 right ascension, degrees
    float decDeg = 0.0f;   // J2000.0 declination, degrees
    float mag = 0.0f;      // Johnson V (Hp when V is missing)
    float bv = 0.65f;      // B-V colour index (0.65 when missing)
    float dir[3] = {1.0f, 0.0f, 0.0f};  // J2000 equatorial unit vector
};

// All stars, sorted by magnitude (brightest first). Decoded once on first use.
const std::vector<CatalogStar>& hipparcosStars();

// Number of stars (prefix of the sorted table) with mag <= limit.
int hipparcosCountToMag(float magLimit);

// Default naked-eye limit.
constexpr float kStarMagLimitDefault = 6.5f;

// Approximate sRGB colour of a star from its B-V index, components in [0, 1].
void starColourFromBV(float bv, float rgb[3]);

// Row-major 3x3 rotation taking J2000 equatorial vectors to the mean equinox
// and equator of date (jd = Julian day, UTC is fine at this precision).
void precessionMatrixJ2000ToDate(double jd, double m[9]);

// Rotate a J2000 equatorial unit vector to equatorial of date.
void applyPrecession(const double m[9], const float v[3], double out[3]);

// Equatorial of date -> ecliptic of date -> the renderer's world frame
// (Y up, ecliptic = XZ), the same mapping Scene::toWorld() applies.
void equatorialDateToWorld(double raRad, double decRad, double jd, float out[3]);

}  // namespace sx
