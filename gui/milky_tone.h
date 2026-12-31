#pragma once

// Shared dark-sky tone for the 3-D and ground views. Fade faint haze to black,
// suppress warm photographic colours, and keep the galactic band a dim blue-grey.
#define SXWNL_MILKY_TONE_GLSL \
    "vec3 darkMilkyWay(vec3 c){\n" \
    "  float lum = dot(clamp(c, 0.0, 1.0), vec3(0.2126, 0.7152, 0.0722));\n" \
    "  float x = clamp((lum - 0.035) / 0.965, 0.0, 1.0);\n" \
    "  float glow = pow(x, 1.55) * smoothstep(0.035, 0.22, lum);\n" \
    "  return glow * vec3(0.23, 0.28, 0.37);\n" \
    "}\n"
