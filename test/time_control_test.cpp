#include <cmath>
#include <iostream>

#include "../gui/scene.h"
#include "../gui/playback_policy.h"

static bool near(double a, double b, double epsilon)
{
    return std::fabs(a - b) <= epsilon;
}

static bool require(bool condition, const char* message)
{
    if (condition) return true;
    std::cerr << "FAILED: " << message << "\n";
    return false;
}

int main()
{
    bool ok = true;
    Date local{2026, 7, 16, 20, 30, 15.0};
    double utc = sx::utcJDFromLocalDate(local, 8.0);
    Date roundTrip = sx::localDateFromUtcJD(utc, 8.0);
    ok &= require(roundTrip.Y == local.Y && roundTrip.M == local.M && roundTrip.D == local.D,
                  "UTC+8 date round trip");
    ok &= require(roundTrip.h == local.h && roundTrip.m == local.m,
                  "UTC+8 time round trip");
    Date greenwich = sx::localDateFromUtcJD(utc, 0.0);
    ok &= require(greenwich.h == 12 && greenwich.m == 30,
                  "same instant differs by eight hours");

    ok &= require(near(sx::speedToDaysPerSecond(0, 1.0), 1.0 / 86400.0, 1e-14),
                  "one second preset is realtime");
    ok &= require(near(sx::speedToDaysPerSecond(1, 24.0), 1.0, 1e-14),
                  "24 hours per second equals one day per second");
    ok &= require(near(sx::speedToDaysPerSecond(2, 2.0), 2.0, 1e-14),
                  "two days preset");
    ok &= require(near(sx::speedToDaysPerSecond(1, -12.0), -0.5, 1e-14),
                  "negative speed runs backward");

    sx::SimClock clock{utc, false, 2.0f};
    clock.advance(3.0);
    ok &= require(near(clock.jd, utc, 1e-14), "paused clock does not advance");
    clock.playing = true;
    clock.advance(3.0);
    ok &= require(near(clock.jd, utc + 6.0, 1e-10), "playing clock advances by preset speed");

    // Default startup clock is live 1:1 real-time (playing = true, 1 s / real s).
    {
        sx::SimClock liveClock{};
        liveClock.jd = utc;
        ok &= require(liveClock.playing, "default SimClock starts playing in live mode");
        ok &= require(near(liveClock.speedDaysPerSec, 1.0 / 86400.0, 1e-10),
                      "default SimClock speed is 1 s / real s (no fast-forward)");
        liveClock.advance(60.0);
        ok &= require(near(liveClock.jd, utc + 60.0 / 86400.0, 1e-10),
                      "default live clock advances 60 simulated seconds in 60 real seconds");
    }

    // Ground view + eclipse playback policy: never jump back to 5 d/s in ground view.
    {
        const double firstTd = 10000.0;
        const double lastTd  = firstTd + 4.0 / 24.0; // 4-hour eclipse

        sx::SimClock clk{utc, true, 5.0f};
        sx::PlaybackPolicyState st{};
        st.speedUnit = 2;
        st.speedAmount = 5.0f;

        // 1) Entering ground view before the eclipse window clamps 5 d/s -> ground-safe rate.
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, firstTd - 1.0, true);
        ok &= require(st.groundSpeedActive, "ground speed guard activates for 5 d/s");
        ok &= require(clk.speedDaysPerSec <= (float)sx::kGroundMaxAutoDaysPerSec + 1e-7f,
                      "ground view clamps fast orbital speed to prevent day/night strobing");

        // 2) Entering eclipse window while playing paces the eclipse into ~45 real seconds.
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, firstTd + 1.0 / 24.0, true);
        ok &= require(st.eclipseDemoActive, "eclipse demo speed activates inside window");
        const double expectedDemo = sx::ComputeEclipseDemoDaysPerSec(firstTd, lastTd);
        ok &= require(near(clk.speedDaysPerSec, expectedDemo, 1e-6),
                      "eclipse demo speed matches span/45s clamped to 0.5-15 min/s");

        // 3) Crossing past last contact while STILL in ground view must NOT restore 5 d/s!
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, lastTd + 0.01, true);
        ok &= require(!st.eclipseDemoActive, "eclipse demo ends after last contact");
        ok &= require(st.groundSpeedActive, "ground guard stays active after eclipse ends");
        ok &= require(clk.speedDaysPerSec <= (float)sx::kGroundMaxAutoDaysPerSec + 1e-7f,
                      "ground view stays at safe rate after eclipse ends (no 5 d/s strobe)");

        // 4) Returning to orbital view restores the reader's original 5 d/s rate.
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, lastTd + 0.02, false);
        ok &= require(!st.groundSpeedActive, "ground guard releases on orbital view");
        ok &= require(near(clk.speedDaysPerSec, 5.0, 1e-5),
                      "orbital view restores original 5 d/s rate");
        ok &= require(st.speedUnit == 2 && near(st.speedAmount, 5.0, 1e-4),
                      "orbital view restores original speed preset");

        // 5) Manual speed override in ground view is respected.
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, lastTd + 0.03, true);
        ok &= require(clk.speedDaysPerSec <= (float)sx::kGroundMaxAutoDaysPerSec + 1e-7f,
                      "re-entering ground view clamps 5 d/s again");
        sx::ApplyManualRateChange(clk, st, 1, 1.0f, true); // user explicitly chooses 1 h/s
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, lastTd + 0.04, true);
        ok &= require(near(clk.speedDaysPerSec, 1.0 / 24.0, 1e-6),
                      "manual speed override in ground view is respected");

        // 6) "From C1" (holdAtEnd) pauses at last contact.
        sx::BeginEclipseDemoSpeed(clk, st, firstTd, lastTd);
        st.eclipseHoldAtEnd = true;
        clk.playing = true;
        sx::TickPlaybackPolicy(clk, st, true, firstTd, lastTd, lastTd + 0.01, true);
        ok &= require(!clk.playing, "play-from-start pauses at last contact");

        // 7) Resetting to live now restores 1:1 real-time playing state.
        sx::ResetPolicyToLiveRealtime(clk, st, utc);
        ok &= require(clk.playing && near(clk.jd, utc, 1e-10) &&
                      near(clk.speedDaysPerSec, 1.0 / 86400.0, 1e-10) &&
                      st.speedUnit == 0 && near(st.speedAmount, 1.0, 1e-5),
                      "ResetPolicyToLiveRealtime restores live 1:1 playback");
    }

    if (!ok) return 1;
    std::cout << "time control tests passed\n";
    return 0;
}
