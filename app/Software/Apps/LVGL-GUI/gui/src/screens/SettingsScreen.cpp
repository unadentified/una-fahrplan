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

// Inside the 216 px circle, top to bottom: a title, a divider, two rows, what the rows
// mean, and the button hints at the foot. Two rows rather than one moved the stack up
// by 8 px: at y=40 the circle leaves 160 px and at y=192 it leaves 161, so every band
// is still comfortably inside it.
constexpr int32_t kTitleX = 20, kTitleY = 40, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 72, kDividerW = 100;

constexpr int32_t kRowX = 34, kRowY = 92, kRowW = 100;
constexpr int32_t kValueX = 146, kValueY = 88, kValueW = 60, kValueH = 26;

// The hints are one label per button, so each carries that button's arc colour: both acts
// are amber, and both hints take it. The vision review asked for exactly this - naming a
// button in a colour other than its arc leaves the wearer to map one onto the other.
// Measured at Hack Italic 14: "L1 filter" and "R1 toggle" are 76 px each. Centring a 168 px
// pair inside the 170 px the circle leaves at y=186 gives x=36..204 - and the first attempt,
// at x=30/130, put "L1"'s first pixel and "toggle"'s last one just under the bezel. A census
// of that band caught it; the round-safety script did not, because 3 px of text is smaller
// than its threshold.
//
// That 168 px in a 170 px gap is a 1 px margin, and a render through the design pipeline
// showed it was not enough: the label's glyphs sit below its origin, so the ink lands at
// y=196..197 where the glass leaves only x=43..197 - measured 3.3 px out on the left and
// 2.3 px on the right. Raising the band 4 px to y=182 puts the ink at y=192..193, where the
// glass leaves x=39..201, so the pair now clears the bezel with room to spare rather than
// relying on a pixel of luck.
constexpr int32_t kHintL1X = 36, kHintR1X = 124, kHintY = 182, kHintH = 20;

// The second row keeps the first row's two columns, so the right-hand column reads as
// "what this row does" on both. It holds the BUTTON rather than a state: About has no
// state to show, and the alternative - a third hint label at the foot, beside L1 and
// R1 - does not fit inside the circle at that height: three 76 px strings are 228 px
// against the 170 px the glass leaves there, which is why the acts are two rows and
// not three columns.
constexpr int32_t kAboutX = 34, kAboutY = 122, kAboutW = 100;
// Wider than the pill above it, and offset left by the same 10 px, so "L2 open" fits
// without moving the column: the review read a bare "L2" as a value, and the foot hints
// name a verb ("R1 toggle"), so this one does too.
constexpr int32_t kAboutHintX = 136, kAboutHintY = 122, kAboutHintW = 80;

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

    // The hints name the acts in ONE grammar: <key> <verb>, the form the picker uses
    // ("L1/L2 scroll"). L1's used to sit alone at y=136 as a sentence - "L1 picks a track" -
    // which read as a caption for the MASCOTS row above it and matched neither of the two
    // hints beside it. R2 is not named on any other screen here, because back is the one
    // input a wearer does not have to be told, so it gives up its place.
    //
    // The second row. "ABOUT" is the app's own name for the screen behind it, and the
    // hint beside it names the button in that button's arc colour, exactly as the foot
    // hints do - one vocabulary for "which button" everywhere on this screen.
    mAboutLabel = Draw::label(mRoot, &hack_regular_16, "ABOUT", kAboutX, kAboutY,
                              kAboutW, LV_TEXT_ALIGN_CENTER, Palette::kText);
    mAboutHint = Draw::label(mRoot, &hack_italic_14, "L2 open", kAboutHintX, kAboutHintY,
                             kAboutHintW, LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);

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
    lv_obj_set_height(mAboutLabel, 22);
    lv_obj_set_height(mAboutHint, 16);
    lv_obj_set_height(mHintR1, kHintH);
    lv_obj_set_height(mTitle, 24);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    // Both acts take the act colour. L1 was left dark by one branch and L2 by the other,
    // and in each case the only route to the screen behind the button was the one input
    // the screen did not point at. Three amber arcs on Settings now name three acts:
    // L1 filter, L2 about, R1 toggle. R2 stays white because back is the one input a
    // wearer does not have to be told.
    mButtons->set(SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::AMBER,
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

        case Btn::L2:
            // About is reached from here for the same reason the picker is: it is a
            // screen about the app, and this is the screen about the app.
            ScreenManager::instance().goTo(ScreenId::About);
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
