/**
 ******************************************************************************
 * @file    AboutScreen.hpp
 * @brief   What this app is, which build it is, and whose data it shows.
 *
 * Reached from Settings (L2). A watch app has no store page behind it and no
 * "help" somewhere else to look: this one screen is where a wearer finds out
 * what they are wearing, which build it is (the single fact worth quoting in a
 * bug report), and whom the schedule and the artwork come from.
 *
 * OPEN: the support link the settings screen should carry is not drawn yet. A
 * link a wearer cannot type has to be a QR, and a QR has to encode a real URL -
 * so this waits for the exact one rather than painting a guessed handle.
 ******************************************************************************/

#ifndef ABOUT_SCREEN_HPP
#define ABOUT_SCREEN_HPP

#include "gui/screens/Screen.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

class AboutScreen : public Screen
{
public:
    explicit AboutScreen(Model& model);
    ~AboutScreen() override;

    AboutScreen(const AboutScreen&)            = delete;
    AboutScreen& operator=(const AboutScreen&) = delete;

    void onShow() override;
    void onKey(uint8_t code) override;

protected:
    void build() override;

private:
    lv_obj_t* mTitle    = nullptr;
    lv_obj_t* mDivider  = nullptr;
    lv_obj_t* mName     = nullptr;
    lv_obj_t* mVersion  = nullptr;
    lv_obj_t* mDesc     = nullptr;
    lv_obj_t* mDescNext = nullptr;
    lv_obj_t* mCredit   = nullptr;
    lv_obj_t* mArt      = nullptr;
    lv_obj_t* mHintR2   = nullptr;

    SDK::LVGL::Buttons* mButtons = nullptr;
};

#endif // ABOUT_SCREEN_HPP
