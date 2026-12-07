/**
 ******************************************************************************
 * @file    DetailScreen.cpp
 * @brief   The whole title of one talk, wrapped, plus when, how long and where.
 ******************************************************************************
 */

#include "gui/screens/DetailScreen.hpp"

#include <cstdio>

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/Color.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw  = SDK::LVGL::Draw;
namespace Color = SDK::GUI::Color;
namespace Btn   = SDK::GUI::Button;

namespace {

// The panel is 216 px across. A wrapped title gets 190 px of it, which keeps every line
// inside the bezel rather than only the middle one.
constexpr lv_coord_t kTextW = 190;
constexpr lv_coord_t kTextX = (240 - kTextW) / 2;

}  // namespace

DetailScreen::DetailScreen(Model& model)
    : Screen(model)
{
}

DetailScreen::~DetailScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

void DetailScreen::build()
{
    Draw::applyScreen(mRoot);

    // The time leads, small and dim: it is how a wearer finds this talk again in the
    // list, so it is the label they arrived with rather than the thing they came to read.
    mWhenLabel = Draw::label(mRoot, &hack_italic_14, "", kTextX, 54, kTextW,
                             LV_TEXT_ALIGN_CENTER, Palette::kNow);

    // The title, centred and wrapped. LONG_WRAP is the whole point of this screen: the
    // list row has ~205 px at 30 px type and could only ever show one truncated line.
    // Jersey 10, the same face as the Home heading - the review's F2/F5: a talk title
    // should look the same wherever it appears, and one face used on one screen is
    // decoration rather than a system. It also gives the title the weight it needs: at
    // body size, hierarchy against the meta line rested on colour alone.
    mTitleLabel = Draw::label(mRoot, &jersey10_24, "", kTextX, 74, kTextW,
                              LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_label_set_long_mode(mTitleLabel, LV_LABEL_LONG_WRAP);

    // Duration and room. The room NAME only exists on this message - the list page has no
    // room for it and carries an index instead.
    mRoomLabel = Draw::label(mRoot, &hack_italic_14, "", kTextX, 158, kTextW,
                             LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    lv_label_set_long_mode(mRoomLabel, LV_LABEL_LONG_WRAP);

    // R2 is the only lit button here: it is the way out, and leaving the other three dark
    // says the other three do nothing on this screen.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::WHITE);
}

void DetailScreen::onShow()
{
    // Ask for the talk the list was showing. This screen holds no talk of its own and
    // cannot: the full title only exists in the service's schedule.
    mRequested = mModel.selected();
    mModel.requestDetail(mRequested);

    // Until the answer lands, say so rather than leaving the previous talk on screen -
    // a detail view showing the WRONG talk is worse than one admitting it is loading.
    lv_label_set_text(mWhenLabel, "");
    lv_label_set_text(mTitleLabel, "Loading...");
    lv_label_set_text(mRoomLabel, "");
}

void DetailScreen::onHide()
{
}

void DetailScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::R2:
            // Back to the list. It re-reads the page it holds and lands on its first
            // item; returning to the exact row would mean carrying the wheel's index
            // across screens, which is not worth the extra state for a five-item page.
            ScreenManager::instance().goTo(ScreenId::List);
            break;

        default:
            // Clicks only: the press/release codes would double-fire every press.
            break;
    }
}

void DetailScreen::formatWhen(char* out, std::size_t n, uint16_t whenMin)
{
    if (whenMin == fahrplan::Message::kWhenNone) {
        out[0] = '\0';
        return;
    }
    std::snprintf(out, n, "%02u:%02u",
                  static_cast<unsigned>(whenMin / 60u),
                  static_cast<unsigned>(whenMin % 60u));
}

void DetailScreen::onDetail(const fahrplan::Message::Detail& d)
{
    // Ignore an answer to a question we are no longer asking: a reply can be in flight
    // when the wearer has already gone back and opened a different row.
    if (d.index != mRequested) {
        return;
    }

    if (d.title[0] == '\0') {
        // The service answered "no such talk" - the index was past the end of the filtered
        // schedule. Better to say that than to leave "Loading..." forever.
        lv_label_set_text(mWhenLabel, "");
        lv_label_set_text(mTitleLabel, "Talk not found");
        lv_label_set_text(mRoomLabel, "");
        return;
    }

    formatWhen(mWhenBuf, sizeof mWhenBuf, d.whenMin);
    lv_label_set_text(mWhenLabel, mWhenBuf);

    // The FULL title: this message is not bounded by the five-per-page pool limit, so
    // kTitleChars worth of it arrives rather than the page's 22-character preview.
    lv_label_set_text(mTitleLabel, d.title);

    // "45 min - Saal 3", or just the duration when the talk names no room.
    if (d.room[0] != '\0') {
        std::snprintf(mRoomBuf, sizeof mRoomBuf, "%u min - %s",
                      static_cast<unsigned>(d.durMin), d.room);
    } else {
        std::snprintf(mRoomBuf, sizeof mRoomBuf, "%u min", static_cast<unsigned>(d.durMin));
    }
    lv_label_set_text(mRoomLabel, mRoomBuf);
}
