// 地面视角: the selected eclipse as it looks from a place on the ground.
//
// Drawn into the 3-D viewport rather than into a page of its own. The solar
// system view and this one are the same subject seen from two distances - the
// shadow cone from outside, and standing in it - so switching between them is a
// change of viewpoint, not a change of page.
#ifndef SXWNL_GUI_GROUND_VIEW_H
#define SXWNL_GUI_GROUND_VIEW_H

#include "panels.h"

namespace sx {

// Fills the viewport rectangle at `origin` with the sky over the observer.
// `topInset` is how much of the top the viewport chrome has already claimed, so
// the readout can start below it rather than under it. Returns true when it has
// taken the pointer, so the caller leaves the orbit camera alone.
// `e` is the selected eclipse, or null for the free ground view: the same sky
// over the local observer at the current time, facing south, drawing the Sun
// and the Moon wherever each is up and without any eclipse readout.
bool DrawGroundEclipseView(Scene& scene, PanelState& ps, const EclipseEvent* e,
                           ImVec2 origin, float w, float h, bool hovered,
                           float topInset = 0.0f);

// True when the 3-D viewport is standing on the ground: the selected eclipse's
// ground view, or the free ground view with no eclipse selected.
bool GroundEclipseViewActive(const PanelState& ps);

// GL texture of the Milky Way panorama, supplied by the viewport before drawing.
void SetGroundSkyTexture(unsigned int tex);

// Pinch / wheel zoom for the ground view. `factor` is the same camera pinch
// factor the solar-system page uses: below 1 when the fingers spread.
void ApplyGroundViewZoom(PanelState& ps, float factor);

} // namespace sx

#endif
