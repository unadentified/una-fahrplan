/**
 ******************************************************************************
 * @file    AboutScreen.cpp
 * @brief   The credits line the app had nowhere else to put.
 ******************************************************************************/

#include "gui/screens/AboutScreen.hpp"

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw = SDK::LVGL::Draw;
namespace Btn  = SDK::GUI::Button;

// The build's version, as the app build derives it from git (cmake/una-app.cmake,
// una_app_setup_version: apps-<tag>, else 1.0.0, "-dirty" when the tree is not clean).
// The simulator passes its own. The fallback is here so a build that does not define it
// still compiles and still says something true, rather than an empty line.
#ifndef BUILD_VERSION
#define BUILD_VERSION "1.0.0"
#endif

namespace {

// Inside the 216 px circle, top to bottom: a heading, a rule, the name and its version,
// the two lines that say what this is, and the two credits lines. The widest row is the
// name at y=72, where the glass still allows 193 px; every line below it is narrower than
// the one above, so nothing can clip - and the credits sit at y=182, where 177 px remain
// against the ~156 px the longer of the two needs.
constexpr int32_t kTitleX = 20, kTitleY = 34, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 62, kDividerW = 100;

constexpr int32_t kNameX = 20, kNameY = 72, kNameW = 200;
constexpr int32_t kVersionX = 20, kVersionY = 100, kVersionW = 200;

constexpr int32_t kDescX = 20, kDescY = 122, kDescW = 200, kDescNextY = 140;

constexpr int32_t kCreditX = 20, kCreditY = 166, kCreditW = 200, kArtY = 182;

// The hint sits lower than any other screen's: every band above it is spoken for here.
// y=204 rather than 200, which is the vision review's finding: at 200 it sat 6 px under
// the credits - closer than the 11-14 px that separates the other blocks - so it read as
// a third credit line. It still clears the glass by 8 px, which the script confirms.
constexpr int32_t kHintX = 90, kHintY = 204, kHintW = 60, kHintH = 18;

// Said once, here, so the version line cannot drift from the build it describes.
const char* const kNameText = "FAHRPLAN";

}  // namespace

AboutScreen::AboutScreen(Model& model)
    : Screen(model)
{
}

AboutScreen::~AboutScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

void AboutScreen::build()
{
    Draw::applyScreen(mRoot);

    mTitle = Draw::label(mRoot, &jersey10_24, "ABOUT", kTitleX, kTitleY, kTitleW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);

    mDivider = Draw::hline(mRoot, kDividerX, kDividerY, kDividerW, Palette::kHighlight);

    // Green, like the boot screen's wordmark: this is the app's own name, and the guide's
    // rule is that the one colour in a screen belongs on the thing it is about.
    mName = Draw::label(mRoot, &jersey10_24, kNameText, kNameX, kNameY, kNameW,
                        LV_TEXT_ALIGN_CENTER, Palette::kHighlight);

    mVersion = Draw::label(mRoot, &hack_italic_14, "version " BUILD_VERSION, kVersionX,
                           kVersionY, kVersionW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // "schedule on your wrist" was too wide for its row: at y=140 the glass is narrower
    // than a line of Hack 16 twenty-two characters long, and the review measured the
    // clearance at 4 px a side. The same sentence in two shorter lines clears it by 34.
    mDesc = Draw::label(mRoot, &hack_regular_16, "The 40C3 schedule", kDescX, kDescY,
                        kDescW, LV_TEXT_ALIGN_CENTER, Palette::kText);
    mDescNext = Draw::label(mRoot, &hack_regular_16, "on your wrist", kDescX,
                            kDescNextY, kDescW, LV_TEXT_ALIGN_CENTER, Palette::kText);

    // Dim, and deliberately so: a credit is not news, and the guide's "less is more"
    // leaves the bright type for what the wearer came for.
    // The credits are the two longest lines on the screen and they sit where the glass is
    // narrowest, so they are the two the measurement decides. As first written they
    // cleared it by 6 px and 4 px, which the review called thin; both lost two characters
    // ("Data: c3voc/pretalx", "Art: 40C3 (CC0)") and now clear it by 15 and 10. The
    // licence's version number went with the two characters: this screen is a credit, not
    // a licence notice, and the app does not ship the guide's assets under any other.
    mCredit = Draw::label(mRoot, &hack_italic_14, "Data: c3voc/pretalx", kCreditX,
                          kCreditY, kCreditW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    mArt = Draw::label(mRoot, &hack_italic_14, "Art: 40C3 (CC0)", kCreditX, kArtY,
                       kCreditW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // One action, so one lit arc. The other three are inert here and their arcs stay
    // dark, exactly as on the boot screen: a lit arc promises a button that does
    // something.
    mHintR2 = Draw::label(mRoot, &hack_italic_14, "R2 back", kHintX, kHintY, kHintW,
                          LV_TEXT_ALIGN_CENTER, Palette::kText);

    lv_obj_set_height(mTitle, 24);
    lv_obj_set_height(mName, 24);
    lv_obj_set_height(mVersion, 16);
    lv_obj_set_height(mDesc, 18);
    lv_obj_set_height(mDescNext, 18);
    lv_obj_set_height(mCredit, 16);
    lv_obj_set_height(mArt, 16);
    lv_obj_set_height(mHintR2, kHintH);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::WHITE);
}

void AboutScreen::onShow()
{
    // Static screen: nothing to refresh. It carries no preference, so it never asks the
    // service for one, and a snapshot arriving while it is up changes nothing here.
}

void AboutScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::R2:
            ScreenManager::instance().goTo(ScreenId::Settings);
            break;

        default:
            // Clicks only: press and release codes arrive too, and leaving on one of
            // those would fire the switch twice.
            break;
    }
}
