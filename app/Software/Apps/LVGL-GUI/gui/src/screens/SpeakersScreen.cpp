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

constexpr int32_t kTalkX = 25, kTalkY = 84, kTalkW = 190;

constexpr int32_t kNamesX = 25, kNamesY = 108, kNamesW = 190;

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

    // The names. WRAP, not dots: the point of the submenu is that the names fit here, and
    // three lines of the body face hold about 60 characters - more than the 40 the message
    // carries. The track colour is NOT used here: a credit is not a filter, and this app
    // spends its one accent on state (see the Tricolore note in Palette.hpp).
    mNames = Draw::label(mRoot, &hack_regular_16, "", kNamesX, kNamesY, kNamesW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_label_set_long_mode(mNames, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(mNames, 76);   // four lines at ~19 px; past that the circle runs out

    // R2 is the way back to the talk, and it is the only lit arc: the other three do
    // nothing here, and leaving them dark says so. R1 is deliberately dark even though it
    // opened this screen - it has no act on the credit itself.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::WHITE);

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
