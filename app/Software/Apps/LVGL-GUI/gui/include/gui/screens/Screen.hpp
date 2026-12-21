/**
 ******************************************************************************
 * @file    Screen.hpp
 * @brief   Base for the app's screens: owns one LVGL root object and receives
 *          the button codes the port delivers as LV_EVENT_KEY.
 *
 * A screen is created on demand and destroyed on leaving, so exactly one screen's
 * widgets exist at a time. That is not just tidiness on a device with tens of KB
 * of LVGL pool: the pool is shared with every leftover object, and a screen that
 * leaked its widgets would take the next one down with it.
 ******************************************************************************
 */

#ifndef SCREEN_HPP
#define SCREEN_HPP

#include <cstdint>

#include "lvgl.h"

#include "HoldTiming.hpp"
#include "SDK/GUI/Button.hpp"
#include "gui/model/Model.hpp"
#include "gui/model/ModelListener.hpp"

class Screen : public ModelListener
{
public:
    explicit Screen(Model& model);
    virtual ~Screen();

    Screen(const Screen&)            = delete;
    Screen& operator=(const Screen&) = delete;

    void create();
    void destroy();

    lv_obj_t* root() const { return mRoot; }

    virtual void onShow() {}
    virtual void onHide() {}
    virtual void onKey(uint8_t code) { (void)code; }

    /// A button held past kLongPressMs. The platform sends press and release as their own
    /// codes and deliberately withholds a long-press code of its own, so the timing has to
    /// happen here. A release that ends a hold is NOT passed on as a click: the user's
    /// finger coming up is not a tap, and letting it through would fire the short action
    /// and the long one from one gesture.
    virtual void onLongPress(uint8_t clickCode) { (void)clickCode; }

    /// Opt-in HOLD-TO-ACT duration for `clickCode` in milliseconds, or 0 for the default
    /// 600 ms long-press-on-release path. Asked at press time, so a screen can allow it
    /// only on a row that has something to act on (the list's talk rows, not its empty
    /// states). A timed hold matures on the timer while the button is still down and does
    /// not also fire onLongPress; releasing before the duration is a normal click.
    virtual uint32_t timedHoldMs(uint8_t clickCode) { (void)clickCode; return 0; }

    /// Timed-hold lifecycle. Progress is called with real elapsed milliseconds from
    /// lv_tick, so the ring follows the clock rather than the frame count.
    virtual void onTimedHoldStart(uint8_t clickCode, uint32_t durationMs)
    {
        (void)clickCode; (void)durationMs;
    }
    virtual void onTimedHoldProgress(uint8_t clickCode, uint32_t heldMs, uint32_t durationMs)
    {
        (void)clickCode; (void)heldMs; (void)durationMs;
    }
    virtual void onTimedHoldFire(uint8_t clickCode) { (void)clickCode; }
    virtual void onTimedHoldCancel(uint8_t clickCode) { (void)clickCode; }
    virtual void onTimedHoldRelease(uint8_t clickCode) { (void)clickCode; }

    enum class HoldResult : uint8_t {
        Pass,      ///< not consumed; pass the original code to onKey
        Consumed,  ///< hold/long-press consumed this code; never also a click
        Click,     ///< timed hold cancelled early: run onKey(syntheticClick)
    };

    /// Feed one key code and learn what the caller must do with it. `syntheticClick` is
    /// set for HoldResult::Click (an early release of a timed hold is a SELECT, even
    /// though the platform sends no click code after 500 ms).
    HoldResult trackHold(uint8_t code, uint8_t& syntheticClick);

protected:
    /// Build the widgets. Called once, with mRoot already created.
    virtual void build() = 0;

    Model&    mModel;

    /// Timing for the press/release pair, one slot per button (L1, L2, R1, R2).
    uint32_t  mHoldFrom[4] = {};
    bool      mHoldLive[4] = {};
    /// A chord (L1+R2) has been seen: its touches are not holds, and its releases are
    /// swallowed instead of being read as one.
    bool      mChord = false;

    /// Per-button timed-hold state and the one LVGL timer that polls them. A timer is
    /// created on the first timed press and deleted as soon as no hold is still filling
    /// AND on destroy - ScreenManager deletes the screen on every switch, so a timer
    /// holding `this` into freed memory is the same class as the hint timer that
    /// outlived its screen.
    fahrplan::TimedHold mTimed[4] {};
    lv_timer_t* mHoldTimer = nullptr;

    lv_obj_t* mRoot = nullptr;

private:
    static void keyEventCb(lv_event_t* e);
    static void holdTimerCb(lv_timer_t* timer);
    void startHoldTimer();
    void stopHoldTimer();
    void stopHoldTimerIfIdle();
    void tickTimedHolds();
};

#endif // SCREEN_HPP
