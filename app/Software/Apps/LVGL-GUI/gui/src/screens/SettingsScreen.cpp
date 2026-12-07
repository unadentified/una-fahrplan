/**
 ******************************************************************************
 * @file    SettingsScreen.cpp
 * @brief   One row, one toggle: the boot-screen mascots.
 ******************************************************************************/

#include "gui/screens/SettingsScreen.hpp"

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw = SDK::LVGL::Draw;
namespace Btn  = SDK::GUI::Button;

namespace {

// Inside the 216 px circle, top to bottom: a title, a divider, the row, what the row
// means, and the button hint at the foot. At y=44 the circle leaves 153 px and at
// y=190 it leaves 164, so every band is comfortably inside it.
constexpr int32_t kTitleX = 20, kTitleY = 44, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 80, kDividerW = 100;

constexpr int32_t kRowX = 34, kRowY = 100, kRowW = 100;
constexpr int32_t kValueX = 146, kValueY = 96, kValueW = 60, kValueH = 26;

constexpr int32_t kExplainX = 20, kExplainY = 136, kExplainW = 200;
constexpr int32_t kHintX = 30, kHintY = 188, kHintW = 180;

// A filled block is read at a glance on a 64-colour panel where a word is read letter
// by letter, so ON is the guide's green and OFF is a surface that recedes - the same
// language the Home screen's state pill uses.
constexpr const char* kOnText  = "ON";
constexpr const char* kOffText = "OFF";

}  // namespace

SettingsScreen::SettingsScreen(Model& model)
    : Screen(model)
{
}

SettingsScreen::~SettingsScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

void SettingsScreen::build()
{
    Draw::applyScreen(mRoot);

    mTitle = Draw::label(mRoot, &jersey10_24, "SETTINGS", kTitleX, kTitleY, kTitleW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);

    mDivider = Draw::hline(mRoot, kDividerX, kDividerY, kDividerW, Palette::kHighlight);

    mRowLabel = Draw::label(mRoot, &hack_regular_16, "MASCOTS", kRowX, kRowY, kRowW,
                            LV_TEXT_ALIGN_CENTER, Palette::kText);

    // Created before its label: LVGL draws in creation order, so a label made first
    // would sit under the pill that is meant to carry it.
    mValueBox = Draw::box(mRoot, kValueX, kValueY, kValueW, kValueH, Palette::kHighlight,
                          LV_RADIUS_CIRCLE);
    mValueText = Draw::label(mRoot, &hack_bold_16, kOnText, kValueX, kValueY + 4, kValueW,
                             LV_TEXT_ALIGN_CENTER, Palette::kDark);
    lv_obj_set_height(mRowLabel, 22);
    lv_obj_set_height(mValueText, kValueH);

    mExplain = Draw::label(mRoot, &hack_italic_14, "Citizens at app start", kExplainX,
                           kExplainY, kExplainW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    mHint = Draw::label(mRoot, &hack_italic_14, "R1 toggle, R2 back", kHintX, kHintY,
                        kHintW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    lv_obj_set_height(mExplain, 20);
    lv_obj_set_height(mHint, 20);
    lv_obj_set_height(mTitle, 24);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);

    redraw();
}

void SettingsScreen::onShow()
{
    redraw();
}

void SettingsScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::R1:
            // The value is the SERVICE's, so this only asks: the pill moves when the
            // snapshot comes back. A toggle drawn optimistically would hide a
            // preference that failed to save, which is the one thing this screen
            // exists to make visible.
            mModel.setMascots(mModel.mascotsOff());
            break;

        case Btn::R2:
            ScreenManager::instance().goTo(ScreenId::Home);
            break;

        default:
            break;
    }
}

void SettingsScreen::onSnapshot(const fahrplan::Message::Snapshot&)
{
    redraw();
}

void SettingsScreen::redraw()
{
    if (mValueBox == nullptr) {
        return;
    }

    const bool off = mModel.mascotsOff();
    lv_label_set_text(mValueText, off ? kOffText : kOnText);

    const uint32_t fill = off ? Palette::kSurface : Palette::kHighlight;
    lv_obj_set_style_bg_color(mValueBox, Draw::rgb(fill), LV_PART_MAIN);
    lv_obj_set_style_text_color(mValueText, Draw::rgb(off ? Palette::kText : Palette::kDark),
                                LV_PART_MAIN);
}
