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

namespace Draw  = SDK::LVGL::Draw;
namespace Color = SDK::GUI::Color;
namespace Btn   = SDK::GUI::Button;

namespace {

// Inside the 216 px circle, top to bottom: a title, a divider, the row, what the row
// means, and the button hint at the foot. At y=44 the circle leaves 153 px and at
// y=190 it leaves 164, so every band is comfortably inside it.
constexpr int32_t kTitleX = 20, kTitleY = 44, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 80, kDividerW = 100;

constexpr int32_t kRowX = 34, kRowY = 100, kRowW = 100;
constexpr int32_t kValueX = 146, kValueY = 96, kValueW = 60, kValueH = 26;

// The hints are one label per button, so each carries that button's arc colour: both acts
// are amber, and both hints take it. The vision review asked for exactly this - naming a
// button in a colour other than its arc leaves the wearer to map one onto the other.
// Measured at Hack Italic 14: "L1 filter" and "R1 toggle" are 76 px each. Centring a 168 px
// pair inside the 170 px the circle leaves at y=186 gives x=36..204 - and the first attempt,
// at x=30/130, put "L1"'s first pixel and "toggle"'s last one just under the bezel. A census
// of that band caught it; the round-safety script did not, because 3 px of text is smaller
// than its threshold.
constexpr int32_t kHintL1X = 36, kHintR1X = 124, kHintY = 186, kHintH = 20;

// A filled block is read at a glance on a 64-colour panel where a word is read letter
// by letter, so the pill carries the state and the word only confirms it.
//
// OFF is the MID grey (Palette::kMuted), not the dark surface the Home screen's
// inactive pill uses. Two reasons, and the second is the one that decided it: a big
// enough block of the dark surface (#555555 on this panel) measures 2.82:1 against the
// background, under the 3:1 floor - the deterministic design check calls it a FAIL, and
// it is right that a wearer should not have to read a state that dim. The mid grey is
// 7.4:1, and both states then take dark type on a light fill, which is the same pairing
// the green ON state uses.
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

    // The hints name L1 and R1 in ONE grammar: <key> <verb>, the form the picker uses
    // ("L1/L2 scroll"). L1's used to sit alone at y=136 as a sentence - "L1 picks a track" -
    // which read as a caption for the MASCOTS row above it and matched neither of the two
    // hints beside it. R2 is not named on any other screen here, because back is the one
    // input a wearer does not have to be told, so it gives up its place and the two acts
    // share the row.
    //
    // The label NAMES the arc, so it wears the arc's own colour rather than the app's
    // nearest palette entry: the SDK's Buttons draws AMBER as Color::YELLOW_DARK
    // (0xC08000), one blue level below Palette::kOrange (0xC08040, the guide's amber
    // snapped to the panel). The vision review measured the difference on the render -
    // #FFAA55 against the arc's #FFAA00 - and it is visible. Both acts are amber now, so
    // both hints take it.
    mHintL1 = Draw::label(mRoot, &hack_italic_14, "L1 filter", kHintL1X, kHintY, 80,
                          LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);
    mHintR1 = Draw::label(mRoot, &hack_italic_14, "R1 toggle", kHintR1X, kHintY, 80,
                          LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);

    lv_obj_set_height(mHintL1, kHintH);
    lv_obj_set_height(mHintR1, kHintH);
    lv_obj_set_height(mTitle, 24);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    // L1 opens the track picker, so it gets the act colour. It was left dark, which made
    // the only route to the picker the one input the screen did not point at.
    mButtons->set(SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::NONE,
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

        case Btn::L1:
            // The track picker lives here because there is nowhere else to put it: the
            // list uses all four buttons plus the one chord the SDK defines (L1R2), so a
            // picker reached from the list would have to displace something the wearer
            // already relies on. Settings has a free button and is where a filter belongs
            // anyway.
            ScreenManager::instance().goTo(ScreenId::Filter);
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

    const uint32_t fill = off ? Palette::kMuted : Palette::kHighlight;
    lv_obj_set_style_bg_color(mValueBox, Draw::rgb(fill), LV_PART_MAIN);
    // Dark type on both fills: green and mid grey are the two brightest things on this
    // screen, and white on either is under 3:1.
    lv_obj_set_style_text_color(mValueText, Draw::rgb(Palette::kDark), LV_PART_MAIN);
}
