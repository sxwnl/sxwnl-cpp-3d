// ImGui panels: menu bar, left sidebar, 3D viewport, and a single tabbed
// "tools" window that hosts all the calendar/ephemeris/terms/bazi/moonphase
// content panels.
#ifndef SXWNL_GUI_PANELS_H
#define SXWNL_GUI_PANELS_H

#include <string>
#include <vector>
#include "camera.h"
#include "renderer.h"
#include "scene.h"
#include "ground_scene.h"
#include "imgui.h"
#include <cmath>
#include "../eph/astro_events.h"
#include "../eph/eclipse.h"
#include "../lunar/lunar_ob.h"

namespace sx {

// Icon drawing helpers.
// All icons are drawn via ImDrawList so no external font or SVG file is needed.

// Play triangle (pointing right)
inline void DrawIconPlay(ImDrawList* dl, ImVec2 p, float sz, ImU32 col) {
    dl->AddTriangleFilled(
        ImVec2(p.x + sz*0.18f, p.y + sz*0.12f),
        ImVec2(p.x + sz*0.18f, p.y + sz*0.88f),
        ImVec2(p.x + sz*0.88f, p.y + sz*0.50f), col);
}
// Pause (two vertical bars)
inline void DrawIconPause(ImDrawList* dl, ImVec2 p, float sz, ImU32 col) {
    float bw = sz * 0.22f, g = sz * 0.18f;
    float x1 = p.x + sz*0.18f, x2 = p.x + sz*0.60f;
    float y0 = p.y + sz*0.14f, y1 = p.y + sz*0.86f;
    dl->AddRectFilled(ImVec2(x1, y0), ImVec2(x1+bw, y1), col);
    dl->AddRectFilled(ImVec2(x2, y0), ImVec2(x2+bw, y1), col);
}
// Home / "today" icon (house silhouette)
inline void DrawIconHome(ImDrawList* dl, ImVec2 p, float sz, ImU32 col) {
    float cx = p.x + sz*0.50f;
    // roof triangle
    dl->AddTriangleFilled(
        ImVec2(cx,         p.y + sz*0.12f),
        ImVec2(p.x+sz*0.10f, p.y + sz*0.52f),
        ImVec2(p.x+sz*0.90f, p.y + sz*0.52f), col);
    // body rectangle
    dl->AddRectFilled(
        ImVec2(p.x+sz*0.22f, p.y+sz*0.50f),
        ImVec2(p.x+sz*0.78f, p.y+sz*0.88f), col);
    // door cutout (slightly darker / transparent)
    ImU32 door = IM_COL32(0, 0, 0, 90);
    dl->AddRectFilled(
        ImVec2(cx-sz*0.11f, p.y+sz*0.60f),
        ImVec2(cx+sz*0.11f, p.y+sz*0.88f), door);
}
// Jump-to-date: an arrow pointing right into a vertical line
inline void DrawIconJump(ImDrawList* dl, ImVec2 p, float sz, ImU32 col) {
    float my = p.y + sz*0.50f;
    // shaft
    dl->AddLine(ImVec2(p.x+sz*0.12f, my), ImVec2(p.x+sz*0.68f, my), col, sz*0.14f);
    // arrowhead
    dl->AddTriangleFilled(
        ImVec2(p.x+sz*0.55f, my - sz*0.28f),
        ImVec2(p.x+sz*0.55f, my + sz*0.28f),
        ImVec2(p.x+sz*0.88f, my), col);
    // vertical bar at right
    dl->AddRectFilled(
        ImVec2(p.x+sz*0.82f, p.y+sz*0.16f),
        ImVec2(p.x+sz*0.94f, p.y+sz*0.84f), col);
}

// Reset / restore: a circular arrow, drawn as an arc with a head on one end.
inline void DrawIconReset(ImDrawList* dl, ImVec2 p, float sz, ImU32 col) {
    const float cx = p.x + sz*0.50f, cy = p.y + sz*0.52f;
    const float r  = sz*0.30f, th = sz*0.11f;
    // Open arc, with the gap where the arrowhead goes.
    dl->PathArcTo(ImVec2(cx, cy), r, -2.55f, 2.05f, 20);
    dl->PathStroke(col, 0, th);
    // Head at the arc's start, pointing along the sweep (anticlockwise = undo).
    const float a = -2.55f;
    const ImVec2 tip{cx + std::cos(a)*r, cy + std::sin(a)*r};
    const ImVec2 t{-std::sin(a), std::cos(a)};          // tangent
    const ImVec2 n{ std::cos(a), std::sin(a)};          // radial
    const float h = sz*0.20f, w = sz*0.15f;
    dl->AddTriangleFilled(
        ImVec2(tip.x - t.x*h, tip.y - t.y*h),
        ImVec2(tip.x + n.x*w, tip.y + n.y*w),
        ImVec2(tip.x - n.x*w, tip.y - n.y*w), col);
}

// Render a button whose content is drawn by a callback.
// Returns true if clicked (same semantics as ImGui::Button).
template<typename DrawFn>
inline bool IconButton(const char* id, float sz, ImU32 iconColor, DrawFn draw) {
    ImVec2 pos  = ImGui::GetCursorScreenPos();
    bool   hit  = ImGui::InvisibleButton(id, ImVec2(sz, sz));
    bool   hov  = ImGui::IsItemHovered();
    bool   act  = ImGui::IsItemActive();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 bg = act ? IM_COL32(60,90,150,220)
             : hov ? IM_COL32(45,70,120,200)
                   : IM_COL32(28,42,75, 180);
    float rnd = 4.0f;
    dl->AddRectFilled(pos, ImVec2(pos.x+sz, pos.y+sz), bg, rnd);
    dl->AddRect      (pos, ImVec2(pos.x+sz, pos.y+sz),
                      IM_COL32(80,120,200,120), rnd, 0, 1.0f);
    draw(dl, pos, sz, hov ? IM_COL32(200,220,255,255) : iconColor);
    return hit;
}


// Text-size range shared by the settings slider, the pinch gesture and the
// clamp applied when the saved settings are read back.
constexpr float kFontScaleMin = 0.60f;
constexpr float kFontScaleMax = 2.20f;

// Desktop-only text density (independent of mobile fontScale and the locked
// mobile bottom navigation bar). Base font is rasterized at 16px, so 0.875
// yields ~14px equivalent on 1x and HiDPI desktop displays.
constexpr float kDesktopFontScaleDefault = 0.875f;
constexpr float kDesktopFontScaleMin     = 0.70f;
constexpr float kDesktopFontScaleMax     = 1.40f;

// Layout preference shared by desktop, web, and Android. Auto keeps desktop
// on wide screens and mobile on phones; Desktop / Mobile let the user switch
// freely in either direction and persist the choice.
enum UiLayoutMode {
    LM_Auto    = 0,
    LM_Desktop = 1,
    LM_Mobile  = 2,
};

inline int ClampUiLayoutMode(int mode) {
    if (mode < LM_Auto || mode > LM_Mobile) return LM_Auto;
    return mode;
}

inline bool ResolveUseMobileShell(int uiLayoutMode, bool isMobileDeviceViewport) {
    switch (ClampUiLayoutMode(uiLayoutMode)) {
        case LM_Desktop: return false;
        case LM_Mobile:  return true;
        case LM_Auto:
        default:         return isMobileDeviceViewport;
    }
}

struct PanelState {
    // Shared date inputs
    int year = 2024, month = 1, day = 1, hour = 12, minute = 0;
    int calYear = 2024, calMonth = 1;
    int selectedCalendarDay = 1;
    int termYear = 2024;
    int ephBodyIdx = 0;
    bool ephFollowSelection = false;
    int selectedBody = 3;
    bool useChinese = true;
    bool leftCollapsed = false;
    bool toolsCollapsed = false;
    float leftPanelWidth = 250.0f;
    float toolsPanelWidth = 380.0f;
    float moonPhaseYaw = 0.0f;
    float moonPhasePitch = 0.0f;
    // Draw the phase at its real bright-limb angle rather than upright.
    bool moonRealOrientation = true;

    // Local-time display and continuous playback preset.
    // Defaults to live 1:1 real-time (1 s / real s).
    float timezoneHours = 8.0f;
    int speedUnit = 0;              // 0=seconds, 1=hours, 2=days per real second
    float speedAmount = 1.0f;

    // Active tab index in DrawToolsPanel (0=params, 1=calendar, 5=moonphase, 6=eclipse)
    int activeTab = 0;

    // ---- Mobile shell -------------------------------------------------------
    // Which mobile page is showing, and whether the solar-system page's control
    // sheet is expanded. Persisted so the app reopens where it was left.
    int  mobilePage = 0;
    bool mobileSheetOpen = false;
    // Layout preference (LM_Auto / LM_Desktop / LM_Mobile), persisted across
    // runs. mobilePreview is kept in sync for backward compatibility.
    int  uiLayoutMode = LM_Auto;
    bool mobilePreview = false;
    // True for the current frame when DrawMobileUI is the shell, including
    // Android, a narrow wasm viewport, and the desktop phone-layout preview.
    // Shared controls use this to open the matching phone page.
    bool mobileShell = false;
    // Mobile-shell text density, applied through style.FontScaleMain when
    // mobileShell is active.
    float fontScale = 1.0f;
    // Desktop-shell text density, applied through style.FontScaleMain when
    // mobileShell is false. Independent of mobile fontScale.
    float desktopFontScale = kDesktopFontScaleDefault;
    // Almanac (黄历) mode: adds 宜忌 / 吉神凶煞 and the classical day markers to
    // the day details, and relabels the calendar accordingly.
    bool showAlmanac = false;

    // Cached engine outputs
    long long calSig  = -1;   std::string calErr;
    long long ephSig  = -1;   std::string ephText;
    long long termSig = -1;   std::string termText;
    long long baziSig = -1;   std::string baziText, shengjiangText;
    int baziJSIdx = 0;   std::vector<std::string> baziJSItems;

    // Eclipse search, observer and visualization state.
    int eclipseYear = 2026, eclipseMonth = 1, eclipseCount = 12;
    int eclipseFilter = 0; // 0=all, 1=solar, 2=lunar
    int selectedEclipse = -1;
    double observerLongitude = 116.383333;
    double observerLatitude = 39.9;
    double observerAltitudeKm = 0.0;
    bool eclipseNasaRadius = false;
    std::vector<EclipseEvent> eclipseEvents;
    std::vector<EclipsePathSample> eclipsePath;
    EclipseLimits eclipseLimits;   // 界线图: 南北界/日出日没食甚线/初亏复圆闭合环
    float eclipseGlobeYaw = 0.0f;
    float eclipseGlobePitch = 0.0f;
    float eclipseSpaceYaw = -10.0f;
    float eclipseSpacePitch = 12.0f;
    int eclipseViewMode = 0; // 0=globe/shadow, 1=three-body light cone
    bool eclipseDemoActive = false;
    // Set when the reader changes the rate during an eclipse demo, so the
    // automatic crawl does not fight a speed they just chose.
    bool eclipseSpeedManual = false;
    // "Play from start" holds the clock when the eclipse ends. Ordinary
    // playback that merely slowed down for the eclipse keeps running.
    bool eclipseHoldAtEnd = false;
    float eclipseSavedSpeed = 1.0f / 86400.0f;
    int   eclipseSavedUnit = 0;      // speed preset to restore when the demo ends
    float eclipseSavedAmount = 1.0f;
    // Ground-view speed guard: prevents orbital/day-scale rates from strobing
    // day and night when watching from the surface, while restoring the
    // reader's orbital rate upon returning to orbital view.
    bool  groundSpeedActive = false;
    bool  groundSpeedManual = false;
    float groundSavedSpeed = 1.0f / 86400.0f;
    int   groundSavedUnit = 0;
    float groundSavedAmount = 1.0f;
    bool eclipseShowTexture    = true;   // 3D textured Earth in globe view
    bool eclipseShowBoundaries = false;  // admin boundary overlay (needs world_b.bin)
    bool eclipseShowLimits     = true;   // 界线图曲线(初亏/复圆闭合环等)

    // ---- 3-D viewport: selected body ---------------------------------------
    // The Moon is not in Scene::bodies(), so it needs its own selection flag
    // rather than another index into that list.
    bool selectedMoon = false;
    // Upcoming-events card next to the selected body. Cached per body per
    // simulated day: one search costs a few ms, which is fine once a day but
    // not once a frame.
    int  eventCacheXt = -999;
    long long eventCacheDay = 0;
    bool eventCacheValid = false;
    std::vector<AstroEvent> eventCache;

    // ---- 3-D viewport: eclipse mode ----------------------------------------
    // Which of the two ways to watch the selected eclipse the viewport is
    // showing. Orbital keeps the normal camera and lays the shadow geometry
    // into the solar system; Ground stands the observer under it. Both live in
    // the viewport, so neither is a page to switch to.
    enum EclipseView { EV_Orbital = 0, EV_Ground = 1 };
    int  vpEclipseView = EV_Orbital;
    // The study view frames itself once, on the way in, and then leaves the
    // camera alone: it is a starting point to look from, not a rail.
    bool vpEclipseFocusPlaced = false;
    // Eclipse geometry drawn into the solar-system scene: shadow cones from
    // the occulting body, and the limit/path curves laid on Earth.
    bool vpEclipseGeometry = true;
    // Which of the two seats the ground view uses: the best one - on the centre
    // line for a solar eclipse, under the Moon for a lunar one - or the
    // observer's own longitude and latitude from the eclipse page. Defaults to
    // the best seat: from home, most eclipses are not visible at all.
    bool groundBestSeat = true;
    // Field of view of the ground view, in degrees, and where the observer is
    // looking relative to the eclipsed body. The Sun is half a degree across,
    // so the default is a telephoto field; widening it brings in the horizon
    // and the darkening sky around it.
    float groundFovDeg = 6.0f;
    float groundLookYawDeg = 0.0f;
    float groundLookPitchDeg = 0.0f;
    // Active procedural ground scene (GS_Blank .. GS_PineNight). Default: 草地远山.
    int   groundScene = GS_Meadow;
    // Visually magnify Sun/Moon/planets/bright stars in wide-FOV ground view
    // while keeping relative eclipse geometry exact. Default: ON.
    bool  groundMagnifyBodies = true;
    // Star background (3-D view and ground view): Hipparcos catalogue when
    // true, the old procedural random stars when false.
    bool  realStars = true;
    // 0 bright (<=5.0), 1 naked eye (<=6.5, default), 2 deep (<=8.0), 3 all.
    int   starDensity = 1;
    // Milky Way panorama behind the stars (3-D view and ground view).
    bool  milkyWay = true;
    float milkyWayBrightness = 1.0f;   // 0..2
    // Constellation stick figures and names.
    bool  constellationLines = true;
    bool  constellationNames = false;
    // Star info card: index into hipparcosStars(), -1 = none.
    int   selectedStar = -1;
    // One-shot trigger to re-anchor the fixed ground camera to the target body.
    bool  groundResetAnchor = false;
    // Free ground view (星空地面视角) entered from the solar-system viewport
    // without any eclipse selected. Runtime only, never saved, so every launch
    // starts in the solar-system view. Ignored while an eclipse is selected.
    bool  groundFreeView = false;
    // Field of view of the free ground view; kept apart from groundFovDeg so
    // the eclipse ground view keeps its own (persisted) telephoto field.
    float freeGroundFovDeg = 75.0f;
};

// Top menu bar (call before any window so it sits above the dockspace).
void DrawMainMenuBar(Scene& scene, RenderOptions& ropt, PanelState& ps);

// Left collapsible control sidebar.
void DrawSidebar(Scene& scene, RenderOptions& ropt, PanelState& ps, gx::OrbitCamera& cam);

// 3D viewport panel (unchanged from v1).
void DrawViewportPanel(Renderer& renderer, Scene& scene, gx::OrbitCamera& cam,
                       RenderOptions& ropt, PanelState& ps);

// Single window with tab bar containing all tool panels.
// Renderer is needed so the moon-phase tab can call renderMoonPhase().
void DrawToolsPanel(Renderer& renderer, Scene& scene, PanelState& ps);

// Transparent splitters drawn above panels so side widths can be dragged reliably.
void DrawPanelSplitters(PanelState& ps);

// ---------------------------------------------------------------------------
//  Shared building blocks
// ---------------------------------------------------------------------------
// The desktop shell (DrawSidebar / DrawToolsPanel / DrawViewportPanel) and the
// mobile shell (DrawMobileUI, ui_mobile.cpp) are two different arrangements of
// the same content functions below. Layout differs per platform; everything
// these draw - and every engine call behind them - stays common.

const char* UI(const PanelState& ps, const char* zh, const char* en);
void SectionHeader(const PanelState& ps, const char* zh, const char* en);
std::string FormatSpeed(const PanelState& ps, double daysPerSec);

// Control blocks lifted out of the desktop sidebar.
void DrawClockCard(Scene& scene, PanelState& ps);
void DrawTimeControls(Scene& scene, PanelState& ps);
void DrawJumpDate(Scene& scene, PanelState& ps);
// Compact simulation time + transport + rate, for any page that animates.
void DrawTransportBar(Scene& scene, PanelState& ps);
// Slow the clock while a selected eclipse is on screen, and give the reader's
// own rate back afterwards. Call once per frame before the clock advances.
void TickEclipsePlayback(Scene& scene, PanelState& ps);
void DrawDisplaySettings(Scene& scene, RenderOptions& ropt, PanelState& ps);
void DrawSelectedBodyInfo(Scene& scene, PanelState& ps, gx::OrbitCamera& cam);

// Tool page bodies. Each assumes it is inside an already-open window and fills
// the current content region.
void DrawParamsContent(Scene& scene, PanelState& ps);
void DrawCalendarContent(PanelState& ps);
void DrawCalendarDayDetails(const PanelState& ps, const OB_DAY& d);
// The same day details as plain text, for the clipboard.
std::string CalendarDayText(const PanelState& ps, const OB_DAY& d);
// Copies `text` to the system clipboard and acknowledges it for a moment.
// `id` only has to be unique among the copy buttons on screen.
void DrawCopyButton(const PanelState& ps, const char* id, const std::string& text);
// 宜忌 / 吉神凶煞 block, appended to the day details when showAlmanac is on.
void DrawAlmanacDetails(const PanelState& ps, const OB_DAY& d);
// "农历" or "黄历", depending on the mode.
const char* CalendarLabel(const PanelState& ps);
void DrawEphemerisContent(PanelState& ps, const Scene& scene);
void DrawTermsContent(PanelState& ps);
void DrawBaziContent(PanelState& ps);
void DrawMoonPhaseContent(Renderer& renderer, Scene& scene, PanelState& ps);
void DrawEclipseContent(Renderer& renderer, Scene& scene, PanelState& ps);

// 3-D scene + overlays, filling the current window's content region.
void DrawViewportContent(Renderer& renderer, Scene& scene, gx::OrbitCamera& cam,
                         RenderOptions& ropt, PanelState& ps);

// Scale a base-density metric by the global UI scale (see SetUiScale).
float UiS(float v);

// Eased 0..1 ramp since `startTime` (an ImGui::GetTime() stamp). Movement in
// this app is meant to be noticed and then forgotten: quick out of the gate,
// settling at the end, and over before anyone would call it a wait.
float UiAnimEase(double startTime, float seconds);
// Frame-rate independent approach: the fraction of the remaining distance to
// cover this frame for a given time constant.
float UiAnimApproach(float tau);

// Fonts. Desktop leaves these unset and uses the single default font; Android
// registers three sizes so dense readouts can drop to the smaller face.
void SetUiFonts(ImFont* body, ImFont* small_, ImFont* title);
ImFont* UiFontBody();
ImFont* UiFontSmall();
ImFont* UiFontTitle();

// Merge the bundled astronomy/zodiac symbol face (resources/fonts/
// NotoSansSymbols-Astro.ttf) into the font added just before this call, so
// 星座 names and planet signs render instead of falling back to "?".
// Call once per face, straight after that face is added. Returns false if the
// file is missing, in which case the text simply keeps the old fallback.
bool AddAstroSymbolFont(const char* path, float sizePixels);
const ImWchar* AstroSymbolGlyphRange();

// Suppress hover-only affordances (tooltips) that misbehave under touch.
void SetTouchMode(bool on);
bool GetTouchMode();

// Global UI scale for layout metrics. 1.0 on desktop; set >1 on high-DPI
// Android so panels, rails, controls and fixed-size cards grow with the font.
// Must be set before LoadAppSettings so persisted panel widths clamp correctly.
void SetUiScale(float scale);
float GetUiScale();

// Project-specific settings persisted beside imgui's layout ini.
void LoadAppSettings(RenderOptions& ropt, PanelState& ps);
void SaveAppSettings(const RenderOptions& ropt, const PanelState& ps);

} // namespace sx
#endif
