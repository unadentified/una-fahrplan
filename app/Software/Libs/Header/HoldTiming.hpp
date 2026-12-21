/**
 ******************************************************************************
 * @file    HoldTiming.hpp
 * @brief   Pure timing state for a hold-to-act gesture, with the clock injected.
 *
 * Screen owns the LVGL timer that polls a held button, but the arithmetic and the
 * one-shot rule live here so a host test can drive them at arbitrary milliseconds
 * without a display, an LVGL tick, or a watch. `now` is always a parameter: the
 * watch's tick wraps, and unsigned subtraction keeps `now - from` right across it.
 ******************************************************************************
 */

#ifndef HOLD_TIMING_HPP
#define HOLD_TIMING_HPP

#include <cstdint>

namespace fahrplan {

/// 600 ms, not 500: a tap is anything the platform still calls a click, and the
/// simulator draws that line at 500 ms. Ten milliseconds of daylight keeps a short
/// long-press (Home's held DOWN, Filter's held DOWN) from ever being read as a tap.
inline constexpr uint32_t kLongPressMs = 600;

/// One button's timed hold: press starts it, ticks advance it, it matures exactly once,
/// and a release tells whether it had already matured. No LVGL and no clock read.
class TimedHold
{
public:
    void start(uint32_t nowMs, uint32_t durationMs)
    {
        mFrom     = nowMs;
        mDuration = durationMs;
        mStarted  = durationMs > 0;
        mFired    = false;
    }

    void cancel()
    {
        mStarted  = false;
        mFired    = false;
        mDuration = 0;
    }

    bool     started() const { return mStarted; }
    bool     fired() const { return mFired; }
    uint32_t duration() const { return mDuration; }

    /// Milliseconds held at `nowMs`, wrap-safe for a 32-bit tick.
    uint32_t elapsed(uint32_t nowMs) const { return nowMs - mFrom; }

    /// Advance with the injected clock. True exactly once, on the tick that reaches the
    /// duration; later calls and cancelled holds return false.
    bool tick(uint32_t nowMs)
    {
        if (!mStarted || mFired) {
            return false;
        }
        if (elapsed(nowMs) < mDuration) {
            return false;
        }
        mFired = true;
        return true;
    }

    /// Release ends the hold. True when it had already matured; the caller then swallows
    /// the release instead of treating it as a tap.
    bool release()
    {
        const bool wasFired = mFired;
        cancel();
        return wasFired;
    }

    /// The ring's sweep in degrees, 0..360 (12 o'clock clockwise), from the injected
    /// elapsed time. Rounded down so the ring never leads the clock.
    uint32_t progressDegrees(uint32_t nowMs) const
    {
        return progressDegreesAt(elapsed(nowMs), mDuration);
    }

    static uint32_t progressDegreesAt(uint32_t heldMs, uint32_t durationMs)
    {
        if (durationMs == 0) {
            return 0;
        }
        if (heldMs >= durationMs) {
            return 360;
        }
        return static_cast<uint32_t>((static_cast<uint64_t>(heldMs) * 360u) / durationMs);
    }

private:
    uint32_t mFrom     = 0;
    uint32_t mDuration = 0;
    bool     mStarted  = false;
    bool     mFired    = false;
};

}  // namespace fahrplan

#endif // HOLD_TIMING_HPP
