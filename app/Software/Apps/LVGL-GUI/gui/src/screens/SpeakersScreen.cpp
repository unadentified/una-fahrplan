/**
 ******************************************************************************
 * @file    SpeakersScreen.cpp
 * @brief   The speaker credit for one talk: a heading, the talk, the names.
 ******************************************************************************
 */

#include "gui/screens/SpeakersScreen.hpp"

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw  = SDK::LVGL::Draw;
namespace Btn   = SDK::GUI::Button;

namespace {

// Bands, top to bottom inside the 216 px circle: heading, divider, the talk, the names.
// The widths are the ones the other screens already prove: at y=44 the circle leaves
// 153 px, at y=88 it leaves 175, and the name band (y=112..182) stays inside the bezel at
// 190 px wide, which is the width the detail screen uses for its own wrapped text.
constexpr int32_t kTitleX = 20, kTitleY = 40, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 72, kDividerW = 100;

// The talk is ONE line, clamped to one line's height, and that is the fix the render
// asked for rather than a preference. Draw::label gives a label a width and no height, so
// a label in the dot mode keeps growing: the first render wrapped a 56-character title
// onto TWO lines and the second one landed on top of the names band - a collision the
// deterministic design check cannot see (it measures colour, glass containment and ink
// extents, and every one of those was fine). A probe frame settled it: a 45-character
// title drew as two 180 px lines. One line of italic 14 is 18 px, so the height is set to
// that and the ellipsis does the rest.
//
// The talk is a POINTER, not the content - the detail screen is where a title is read -
// so one line is the right budget for it. The names get three.
constexpr int32_t kTalkX = 25, kTalkY = 84, kTalkW = 190;
constexpr int32_t kTalkH = 18;   // one line of hack_italic_14

constexpr int32_t kNamesX = 25, kNamesY = 112, kNamesW = 190;
constexpr int32_t kNamesH = 58;  // three lines of hack_regular_16 at ~19 px

}  // namespace

SpeakersScreen::SpeakersScreen(Model& model)
    : Screen(model)
{
}

SpeakersScreen::~SpeakersScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

void SpeakersScreen::build()
{
    Draw::applyScreen(mRoot);

    mHeading = Draw::label(mRoot, &jersey10_24, "SPEAKERS", kTitleX, kTitleY, kTitleW,
                           LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_obj_set_height(mHeading, 24);

    Draw::hline(mRoot, kDividerX, kDividerY, kDividerW, Palette::kHighlight);

    // The talk, in the face the detail screen uses for its own meta line. WHICH talk this
    // credit belongs to is the question a credit line usually fails to answer, and it is
    // the one thing this screen can say for nothing: the title came with the message.
    mTalk = Draw::label(mRoot, &hack_italic_14, "", kTalkX, kTalkY, kTalkW,
                        LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    lv_label_set_long_mode(mTalk, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(mTalk, kTalkH);

    // The names. WRAP, not dots: the point of the submenu is that the names fit here, and
    // three lines of the body face hold about 60 characters - more than the 40 the message
    // carries. The track colour is NOT used here: a credit is not a filter, and this app
    // spends its one accent on state (see the Tricolore note in Palette.hpp).
    mNames = Draw::label(mRoot, &hack_regular_16, "", kNamesX, kNamesY, kNamesW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_label_set_long_mode(mNames, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(mNames, kNamesH);

    // R2 is the way back to the talk, and it is the only lit arc: the other three do
    // nothing here, and leaving them dark says so. R1 is deliberately dark even though it
    // opened this screen - it has no act on the credit itself.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::WHITE);

    // Three of the four buttons do nothing here, so the screen has to say which one does.
    // It sits at the foot, in the band the names leave free (y=190..204 is inside the
    // glass at 12 characters - measured, "BACK to the talk" at 16 overran it), and in the
    // white the BACK arc is drawn in, so the word and the arc are the same colour.
    mHint = Draw::label(mRoot, &hack_italic_14, "BACK to talk", 20, 190, 200,
                        LV_TEXT_ALIGN_CENTER, Palette::kText);

    redraw();
}

void SpeakersScreen::onShow()
{
    redraw();
}

void SpeakersScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::R2:
            // Back to the talk, not to the list: this screen was reached FROM the detail,
            // and a back press that skipped a level would make the credit feel like a
            // detour. The detail re-requests its talk on show, which is how it already
            // behaves when the list hands it over.
            ScreenManager::instance().goTo(ScreenId::Detail);
            break;

        default:
            // Clicks only: the press/release codes would double-fire every press.
            break;
    }
}

void SpeakersScreen::onDetail(const fahrplan::Message::Detail&)
{
    // A fresh answer for the talk (the detail re-requested it, or the service pushed one
    // with a reload). The names live in the model, which is where this reads them.
    redraw();
}

void SpeakersScreen::redraw()
{
    if (mNames == nullptr) {
        return;
    }

    const fahrplan::Message::Detail& d = mModel.detail();

    lv_label_set_text(mTalk, d.title[0] != '\0' ? d.title : "");

    if (d.speakers[0] == '\0') {
        // Said rather than left blank. A talk with no speakers on the feed is normal (4 of
        // 141 in the fixture), and an empty screen would read as an unfinished one.
        lv_label_set_text(mNames, "No speakers listed");
        lv_obj_set_style_text_color(mNames, Draw::rgb(Palette::kTextDim), LV_PART_MAIN);
        return;
    }

    lv_label_set_text(mNames, d.speakers);
    lv_obj_set_style_text_color(mNames, Draw::rgb(Palette::kText), LV_PART_MAIN);
}
