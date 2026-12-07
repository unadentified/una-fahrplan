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

protected:
    /// Build the widgets. Called once, with mRoot already created.
    virtual void build() = 0;

    Model&    mModel;
    lv_obj_t* mRoot = nullptr;

private:
    static void keyEventCb(lv_event_t* e);
};

#endif // SCREEN_HPP
