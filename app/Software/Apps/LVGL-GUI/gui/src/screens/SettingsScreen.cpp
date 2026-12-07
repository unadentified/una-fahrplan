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

// The second row keeps the first row's two columns, so the right-hand column reads as
// "what this row does" on both. It holds the BUTTON rather than a state: About has no
// state to show, and the alternative - a third hint label at the foot, beside R1 and
// R2 - does not fit inside the circle at that height.
constexpr int32_t kAboutX = 34, kAboutY = 122, kAboutW = 100;
// Wider than the pill above it, and offset left by the same 10 px, so "L2 open" fits
// without moving the column: the review read a bare "L2" as a value, and the foot hints
// name a verb ("R1 toggle"), so this one does too.
constexpr int32_t kAboutHintX = 136, kAboutHintY = 122, kAboutHintW = 80;

constexpr int32_t kExplainX = 20, kExplainY = 152, kExplainW = 200;

// The hint is two labels, not one, so each button's name carries that button's arc
// colour: R1 amber, R2 white. The vision review asked for exactly this - the words
// alone left the wearer to map "R1" onto a lit arc of a different colour. Measured at
// Hack Italic 14: "R1 toggle" is 76 px, "R2 back" 59 px, so the pair is centred with a
// 10 px gap and still 5 px narrower than the single line it replaces.
constexpr int32_t kHintR1X = 47, kHintR2X = 131, kHintY = 186, kHintH = 20;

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

    // The second row. "ABOUT" is the app's own name for the screen behind it, and the
    // hint beside it names the button in that button's arc colour, exactly as the foot
    // hints do - one vocabulary for "which button" everywhere on this screen.
    mAboutLabel = Draw::label(mRoot, &hack_regular_16, "ABOUT", kAboutX, kAboutY,
                              kAboutW, LV_TEXT_ALIGN_CENTER, Palette::kText);
    mAboutHint = Draw::label(mRoot, &hack_italic_14, "L2 open", kAboutHintX, kAboutHintY,
                             kAboutHintW, LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);

    mExplain = Draw::label(mRoot, &hack_italic_14, "Citizens at app start", kExplainX,
                           kExplainY, kExplainW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // The label NAMES the arc, so it wears the arc's own colour rather than the app's
    // nearest palette entry: the SDK's Buttons draws AMBER as Color::YELLOW_DARK
    // (0xC08000), one blue level below Palette::kOrange (0xC08040, the guide's amber
    // snapped to the panel). The vision review measured the difference on the render -
    // #FFAA55 against the arc's #FFAA00 - and it is visible. White needs no such care:
    // the arc's Color::WHITE is 0xC0C0C0, which IS Palette::kText.
    mHintR1 = Draw::label(mRoot, &hack_italic_14, "R1 toggle", kHintR1X, kHintY, 78,
                          LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);
    mHintR2 = Draw::label(mRoot, &hack_italic_14, "R2 back", kHintR2X, kHintY, 62,
                          LV_TEXT_ALIGN_CENTER, Palette::kText);

    lv_obj_set_height(mAboutLabel, 22);
    lv_obj_set_height(mAboutHint, 16);
    lv_obj_set_height(mExplain, 20);
    lv_obj_set_height(mHintR1, kHintH);
    lv_obj_set_height(mHintR2, kHintH);
    lv_obj_set_height(mTitle, 24);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::AMBER,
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

        case Btn::L2:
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
