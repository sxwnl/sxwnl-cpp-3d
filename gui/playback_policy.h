// Pure simulation playback speed policy shared by the GUI panels and unit tests.
//
// Keeps three invariants independent of the rendering backend:
//   1. Default startup / "live now" runs at 1:1 real time (1 s / real s).
//   2. Playing inside a selected eclipse window [first - 2h, last] paces the
//      eclipse into ~45 real seconds (clamped to 0.5-15 min / real s).
//   3. Ground view never runs automatically at orbital/day-scale rates (which
//      would strobe day and night); fast rates are clamped to a smooth
//      minute-scale ground rate until returning to orbital view (or until the
//      reader explicitly chooses a rate in ground view).
#ifndef SXWNL_GUI_PLAYBACK_POLICY_H
#define SXWNL_GUI_PLAYBACK_POLICY_H

#include <algorithm>
#include <cmath>
#include "scene.h"

namespace sx {

constexpr double kRealtimeDaysPerSecD    = 1.0 / 86400.0;
constexpr double kEclipseDemoSeconds     = 45.0;
constexpr double kEclipseMinDaysPerSec   = 0.5 / 1440.0;   // 0.5 min / real s
constexpr double kEclipseMaxDaysPerSec   = 15.0 / 1440.0;  // 15 min / real s
constexpr double kEclipseWindowLeadDays  = 2.0 / 24.0;     // 2 hours before first contact
// Any automatic rate faster than 5 min / real s makes the ground-view sky cycle
// through day and night too fast (and day-scale speeds strobe violently).
constexpr double kGroundMaxAutoDaysPerSec = 5.0 / 1440.0;  // 5 min / real s
constexpr double kGroundSafeDaysPerSec    = 2.0 / 1440.0;  // 2 min / real s

struct PlaybackPolicyState {
    int   speedUnit = 0;            // 0=seconds, 1=hours, 2=days per real second
    float speedAmount = 1.0f;       // 1 s / real s (live real-time)

    bool  eclipseDemoActive = false;
    bool  eclipseSpeedManual = false;
    bool  eclipseHoldAtEnd = false;
    float eclipseSavedSpeed = (float)kRealtimeDaysPerSecD;
    int   eclipseSavedUnit = 0;
    float eclipseSavedAmount = 1.0f;

    bool  groundSpeedActive = false;
    bool  groundSpeedManual = false;
    float groundSavedSpeed = (float)kRealtimeDaysPerSecD;
    int   groundSavedUnit = 0;
    float groundSavedAmount = 1.0f;
};

inline double ComputeEclipseDemoDaysPerSec(double firstTd, double lastTd) {
    const double span = (lastTd > firstTd) ? (lastTd - firstTd) : (3.0 / 24.0);
    return std::clamp(span / kEclipseDemoSeconds,
                      kEclipseMinDaysPerSec, kEclipseMaxDaysPerSec);
}

inline bool IsClockInEclipseWindow(double nowTd, double firstTd, double lastTd) {
    return nowTd >= firstTd - kEclipseWindowLeadDays && nowTd <= lastTd;
}

inline void ApplyPolicyDaysPerSec(SimClock& clk, PlaybackPolicyState& st, double daysPerSec) {
    clk.speedDaysPerSec = (float)daysPerSec;
    st.speedUnit = 0;
    st.speedAmount = (float)(daysPerSec * 86400.0);
}

inline void ResetPolicyToLiveRealtime(SimClock& clk, PlaybackPolicyState& st, double liveUtcJd) {
    st.eclipseDemoActive = false;
    st.eclipseSpeedManual = false;
    st.eclipseHoldAtEnd = false;
    st.groundSpeedActive = false;
    st.groundSpeedManual = false;
    clk.jd = liveUtcJd;
    clk.playing = true;
    ApplyPolicyDaysPerSec(clk, st, kRealtimeDaysPerSecD);
}

inline void RestoreGroundSavedSpeed(SimClock& clk, PlaybackPolicyState& st) {
    if (!st.groundSpeedActive) return;
    if (!st.groundSpeedManual) {
        clk.speedDaysPerSec = st.groundSavedSpeed;
        st.speedUnit   = st.groundSavedUnit;
        st.speedAmount = st.groundSavedAmount;
    }
    st.groundSpeedActive = false;
    st.groundSpeedManual = false;
}

inline void BeginEclipseDemoSpeed(SimClock& clk, PlaybackPolicyState& st,
                                  double firstTd, double lastTd) {
    if (!st.eclipseDemoActive) {
        if (st.groundSpeedActive && !st.groundSpeedManual) {
            // Preserve the original orbital speed rather than the clamped ground rate.
            st.eclipseSavedSpeed  = st.groundSavedSpeed;
            st.eclipseSavedUnit   = st.groundSavedUnit;
            st.eclipseSavedAmount = st.groundSavedAmount;
            st.groundSpeedActive  = false;
        } else {
            st.eclipseSavedSpeed  = clk.speedDaysPerSec;
            st.eclipseSavedUnit   = st.speedUnit;
            st.eclipseSavedAmount = st.speedAmount;
        }
    }
    st.eclipseDemoActive = true;
    st.eclipseSpeedManual = false;
    ApplyPolicyDaysPerSec(clk, st, ComputeEclipseDemoDaysPerSec(firstTd, lastTd));
}

inline void EndEclipseDemoSpeed(SimClock& clk, PlaybackPolicyState& st, bool pause) {
    if (!st.eclipseDemoActive) return;
    if (pause) clk.playing = false;
    if (!st.eclipseSpeedManual) {
        clk.speedDaysPerSec = st.eclipseSavedSpeed;
        st.speedUnit   = st.eclipseSavedUnit;
        st.speedAmount = st.eclipseSavedAmount;
    }
    st.eclipseDemoActive = false;
    st.eclipseSpeedManual = false;
    st.eclipseHoldAtEnd = false;
}

inline void ApplyManualRateChange(SimClock& clk, PlaybackPolicyState& st,
                                  int unit, float amount, bool inGroundView) {
    st.speedUnit = std::clamp(unit, 0, 2);
    st.speedAmount = std::isfinite(amount) ? amount : 0.0f;
    clk.speedDaysPerSec = (float)speedToDaysPerSecond(st.speedUnit, st.speedAmount);
    if (st.eclipseDemoActive) st.eclipseSpeedManual = true;
    if (inGroundView) st.groundSpeedManual = true;
}

// Call once per frame before advancing the clock.
inline void TickPlaybackPolicy(SimClock& clk, PlaybackPolicyState& st,
                               bool hasEclipse, double firstTd, double lastTd,
                               double nowTd, bool groundView) {
    if (!hasEclipse) {
        if (st.eclipseDemoActive && !st.eclipseSpeedManual)
            EndEclipseDemoSpeed(clk, st, st.eclipseHoldAtEnd);
        // The free ground view (no eclipse selected) gets the same speed cap
        // as the eclipse ground view, and leaving it restores the saved rate.
        if (!groundView) {
            RestoreGroundSavedSpeed(clk, st);
            return;
        }
    } else if (st.eclipseDemoActive && nowTd > lastTd) {
        EndEclipseDemoSpeed(clk, st, st.eclipseHoldAtEnd);
        // Fall through: if we are still in ground view, the guard below
        // immediately prevents restoring a fast orbital/day-scale rate.
    } else if (clk.playing && !st.eclipseSpeedManual &&
               IsClockInEclipseWindow(nowTd, firstTd, lastTd)) {
        if (!st.eclipseDemoActive) {
            BeginEclipseDemoSpeed(clk, st, firstTd, lastTd);
            st.eclipseHoldAtEnd = false;
        } else {
            ApplyPolicyDaysPerSec(clk, st, ComputeEclipseDemoDaysPerSec(firstTd, lastTd));
        }
        return;
    }

    if (groundView) {
        if (!st.groundSpeedManual &&
            std::fabs((double)clk.speedDaysPerSec) > kGroundMaxAutoDaysPerSec) {
            if (!st.groundSpeedActive) {
                st.groundSavedSpeed  = clk.speedDaysPerSec;
                st.groundSavedUnit   = st.speedUnit;
                st.groundSavedAmount = st.speedAmount;
                st.groundSpeedActive = true;
            }
            const double sign = clk.speedDaysPerSec < 0.0f ? -1.0 : 1.0;
            ApplyPolicyDaysPerSec(clk, st, sign * kGroundSafeDaysPerSec);
        }
    } else {
        RestoreGroundSavedSpeed(clk, st);
    }
}

} // namespace sx
#endif
