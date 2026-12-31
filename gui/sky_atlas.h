// Sky atlas helpers shared by the 3-D solar-system view and the ground view:
// Milky Way panorama coordinates, constellation lines / names, and star info.
#pragma once

#include <cstdint>
#include <string>

namespace sx {

// Resource path of the Milky Way panorama, relative to resources/.
constexpr const char* kMilkyWayTexture = "sky/milkyway_gal_2k.jpg";

// J2000 equatorial unit vector -> galactic longitude/latitude (degrees).
void j2000ToGalactic(const double v[3], double& lDeg, double& bDeg);

// Panorama UV for a galactic position. The NASA map is centred on l = 0 with
// longitude increasing to the left, north galactic pole at the top; textures
// are uploaded flipped vertically, so v = 0 is the south galactic pole.
void galacticToPanoramaUV(double lDeg, double bDeg, double& u, double& v);

// Row-major rotation taking J2000 equatorial vectors to equatorial vectors of
// date (jd = Julian day).
void skyJ2000ToDateMatrix(double jd, double m[9]);

// Star information for the info card. Index is into hipparcosStars().
struct StarInfo {
    int index = -1;
    int hip = 0;
    float raDeg = 0, decDeg = 0;   // J2000
    float mag = 0, bv = 0;
    bool hasParallax = false;
    float parallaxMas = 0;
    const char* spectral = "";
    const char* iauName = "";
    const char* zhName = "";
    int constellation = -1;        // index into kSkyConstellations
};
bool starInfo(int index, StarInfo& out);

// Constellation containing a J2000 equatorial unit vector, or -1.
int constellationOfJ2000(const double v[3]);

// Line endpoints: returns J2000 unit vector for a line endpoint id.
void skyLineEndpoint(int id, double out[3]);

// Direction of date -> J2000 (inverse precession), both unit vectors.
void skyDateToJ2000(double jd, const double vDate[3], double out[3]);

}  // namespace sx
