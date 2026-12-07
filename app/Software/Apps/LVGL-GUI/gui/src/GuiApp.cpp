/**
 ******************************************************************************
 * @file    GuiApp.cpp
 * @brief   Fahrplan GUI entry: builds the model and shows the first screen.
 *
 * una_lvgl_app_init() is the hook the SDK's LVGL entry point calls once LVGL and
 * the display are up. It owns the model for the life of the process; screens after
 * the first are created and destroyed on demand by the ScreenManager.
 *
 * The first screen is Boot, not Home: it is the one that knows whether the wearer
 * wants the 40C3 Citizens at app start, and it hands over to Home either way - see
 * BootScreen.
 ******************************************************************************
 */

#include <new>

#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/model/Model.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace
{
alignas(Model) uint8_t sModelStorage[sizeof(Model)];
} // namespace

/// LVGL's default font: one of the app's own, so the built-in font stays out of
/// the link.
extern "C" const lv_font_t* una_lvgl_default_font(void)
{
    return &hack_regular_16;
}

extern "C" void una_lvgl_app_init(void)
{
    SDK::LVGL::Draw::init();
    Model* model = new (sModelStorage) Model();
    ScreenManager::instance().start(*model, ScreenId::Boot);
}
