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
 * TWO PAGES, because the support link and the credits do not fit at once. L1 turns
 * the page; page 1 is the credits above, page 2 is the QR the owner's URL becomes
 * ("support Freiheitsrechte", 2026-12-07). A watch has no touch and no keyboard, so
 * a link can only be a QR - and a QR has to encode a real URL, which is why page 2
 * waited for the exact one instead of painting a guessed handle.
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
    /// Show page 0 (credits) or page 1 (the support QR). One page is visible at a
    /// time; the hint names the other one, so the two cannot drift apart.
    void showPage(int page);

    lv_obj_t* mTitle    = nullptr;
    lv_obj_t* mDivider  = nullptr;
    lv_obj_t* mName     = nullptr;
    lv_obj_t* mVersion  = nullptr;
    lv_obj_t* mDesc     = nullptr;
    lv_obj_t* mDescNext = nullptr;
    lv_obj_t* mCredit   = nullptr;
    lv_obj_t* mArt      = nullptr;
    lv_obj_t* mHint     = nullptr;

    // Page 2: the support link. mQr is the owner's URL as an A8 mask; the caption
    // names the cause, because a QR alone does not say who it is for.
    lv_obj_t* mSupportTitle   = nullptr;
    lv_obj_t* mQr             = nullptr;
    lv_obj_t* mSupportCaption = nullptr;

    int mPage = 0;

    SDK::LVGL::Buttons* mButtons = nullptr;
};

#endif // ABOUT_SCREEN_HPP
