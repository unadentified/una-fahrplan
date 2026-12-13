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
    /// happen here. A release that ends a hold is NOT passed on as a click: the wearer's
    /// finger coming up is not a tap, and letting it through would fire the short action
    /// and the long one from one gesture.
    virtual void onLongPress(uint8_t clickCode) { (void)clickCode; }

    /// True when `code` is a release that completed a hold; the caller then skips onKey().
    bool trackHold(uint8_t code);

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
    lv_obj_t* mRoot = nullptr;

private:
    static void keyEventCb(lv_event_t* e);
};

#endif // SCREEN_HPP
