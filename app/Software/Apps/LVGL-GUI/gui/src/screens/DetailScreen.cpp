/**
 ******************************************************************************
 * @file    DetailScreen.cpp
 * @brief   The whole title of one talk, wrapped, plus when, how long and where.
 ******************************************************************************
 */

#include "gui/screens/DetailScreen.hpp"

#include <cstdio>
#include <cstring>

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

/// The longest prefix of `src` that fits `width` px in `fit`'s CURRENT font, cut at a
/// space so a line never ends mid-word. Writes it to `out` and returns its length.
///
/// Measured, not counted: jersey10_24 is proportional, so characters are not a width (see
/// gui/TextFit.hpp). At kTitleMax (64) this is at most a dozen short measurements.
std::size_t fitFirstLine(gui::TextFit& fit, const char* src, int32_t width,
                         char* out, std::size_t cap)
{
    out[0] = '\0';
    if (src == nullptr || cap < 2) {
        return 0;
    }

    const std::size_t n = std::strlen(src);
    std::size_t best = 0;
    std::size_t i    = 0;

    while (i < n) {
        std::size_t j = i;
        while (j < n && src[j] != ' ') {
            ++j;                                  // the end of this word
        }
        if (j >= cap - 1) {
            break;
        }
        char probe[96];
        std::memcpy(probe, src, j);
        probe[j] = '\0';
        if (fit.widthOf(probe) > width) {
            break;                                // this word would overflow the line
        }
        best = j;
        i    = j;
        while (i < n && src[i] == ' ') {
            ++i;                                  // skip the separator
        }
    }

    if (best == 0) {
        // Not even the first word fits. Hand the whole thing to the hero label, whose dot
        // mode marks the cut; a mid-word break here would look like a typo.
        std::size_t k = (n < cap - 1) ? n : cap - 1;
        std::memcpy(out, src, k);
        out[k] = '\0';
        return k;
    }

    std::memcpy(out, src, best);
    out[best] = '\0';
    return best;
}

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
    // WRAP with dots, the same mode the Home heading uses: a title longer than the three
    // lines this band holds now ends in "...". It used to be cut silently at 40 characters,
    // so "Wie wir die Demokratie vor dem Algorithmus retten" read "...vor dem Algorithm" -
    // which looks like a complete title rather than a shortened one. Home already marked
    // the same talk; the detail did not.
    lv_label_set_long_mode(mTitleLabel, LV_LABEL_LONG_MODE_DOTS);

    // The tail of a long title, in the body face. It starts below one hero line and runs
    // to just above the meta line; three body lines fit in that gap, which is what makes a
    // whole 64-character title show.
    mTitleRest = Draw::label(mRoot, &hack_regular_16, "", kTextX, 104, kTextW,
                             LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_label_set_long_mode(mTitleRest, LV_LABEL_LONG_MODE_DOTS);
    mFit.init(mRoot, &jersey10_24);

    // Duration and room. The room NAME only exists on this message - the list page has no
    // room for it and carries an index instead.
    mRoomLabel = Draw::label(mRoot, &hack_italic_14, "", kTextX, 168, kTextW,
                             LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    lv_label_set_long_mode(mRoomLabel, LV_LABEL_LONG_WRAP);

    // The talk's track, at the bottom. Green is this app's track colour on every screen -
    // the filter header on the list, the committed value in the picker - so a wearer who
    // has seen a filter sees the same mark here. It sits below the meta line rather than
    // beside it because the title can reach three lines (to about y145), and beside the
    // time because at y=60 the circle leaves only ~180 px - not enough for both the time
    // and a track name, and cutting the track name is the worst of the three options.
    mTrackLabel = Draw::label(mRoot, &hack_italic_14, "", kTextX, 196, kTextW,
                              LV_TEXT_ALIGN_CENTER, Palette::kHighlight);

    // R2 is the way out (white) and R1 now has an act - the speaker credit, which the
    // owner asked for as a submenu OF the talk rather than a line on this screen. R1 is
    // amber on every other screen ("act"), so it is the button a wearer already reads as
    // "do the thing here"; L1 and L2 stay dark, as before.
    //
    // There is no text hint for it: this screen's bands are already full (the title alone
    // can reach three lines) and the app's other screens name an act only when there is a
    // free band to name it in. The amber arc is the signal, and the credit is one press
    // away on all 141 talks of the real programme.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);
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
        case Btn::R1:
            // The speaker credit, as a submenu: this screen is about the talk, and the
            // names are the one thing it has no room for. The submenu reads the speakers
            // the service sent with the SAME detail message - no second request, no second
            // copy of the talk in flight.
            ScreenManager::instance().goTo(ScreenId::Speakers);
            break;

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
        lv_label_set_text(mTitleRest, "");
        lv_label_set_text(mRoomLabel, "");
        lv_label_set_text(mTrackLabel, "");
        return;
    }

    // "Day 2, 11:30" when the bridge counted a day. On a four-day conference the time of
    // day alone cannot say which day, and "is this today or Thursday" is the one question
    // this screen exists to answer. A single-day programme sends no day, so the time is
    // shown alone rather than with a "Day 1" that would be noise on every talk.
    if (d.day > 0) {
        char timeOnly[8];
        formatWhen(timeOnly, sizeof timeOnly, d.whenMin);
        std::snprintf(mWhenBuf, sizeof mWhenBuf, "Day %u, %s",
                      static_cast<unsigned>(d.day), timeOnly);
    } else {
        formatWhen(mWhenBuf, sizeof mWhenBuf, d.whenMin);
    }
    lv_label_set_text(mWhenLabel, mWhenBuf);

    // The title, in TWO faces when it is long. The band holds about 39 characters at the hero
    // face; one hero line plus three body lines holds about 70, which is more than the 64
    // the wire can send - so a whole title shows instead of being cut, and the dot mode is
    // left as the backstop it should have been.
    {
        char hero[96];
        const std::size_t used = fitFirstLine(mFit, d.title, kTextW, hero, sizeof hero);
        lv_label_set_text(mTitleLabel, hero);
        lv_label_set_text(mTitleRest, d.title[used] != '\0' ? d.title + used : "");
    }

    // "45 min - Saal 3", or just the duration when the talk names no room.
    if (d.room[0] != '\0') {
        std::snprintf(mRoomBuf, sizeof mRoomBuf, "%u min - %s",
                      static_cast<unsigned>(d.durMin), d.room);
    } else {
        std::snprintf(mRoomBuf, sizeof mRoomBuf, "%u min", static_cast<unsigned>(d.durMin));
    }
    lv_label_set_text(mRoomLabel, mRoomBuf);

    // The track, when the feed named one. Empty rather than a placeholder: a programme
    // with no tracks, or a bridge older than the field, should show nothing here rather
    // than an empty-looking label where a value is expected.
    lv_label_set_text(mTrackLabel, d.track[0] != '\0' ? d.track : "");
}
