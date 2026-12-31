#pragma once

#include <algorithm>
#include <cmath>
#include "imgui.h"
#include "panels.h"

namespace sx {

// Shared click / tap tolerance for stars in the orbital and ground sky views.
inline float StarPickRadius() {
    return UiS(GetTouchMode() ? 38.0f : 28.0f);
}

// An open ring: the star itself remains visible in the centre.
inline void DrawStarSelectionRing(ImDrawList* dl, ImVec2 centre, float starRadius) {
    if (!std::isfinite(centre.x) || !std::isfinite(centre.y)) return;
    const float radius = std::max(UiS(GetTouchMode() ? 13.0f : 11.0f), starRadius + UiS(5.0f));
    const float thickness = std::max(1.5f, UiS(1.5f));
    dl->AddCircle(centre, radius, IM_COL32(4, 10, 20, 190), 48, thickness + UiS(2.0f));
    dl->AddCircle(centre, radius, IM_COL32(90, 220, 255, 245), 48, thickness);
}

} // namespace sx
