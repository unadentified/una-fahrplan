/**
 ******************************************************************************
 * @file    DetailScreen.cpp
 * @brief   The whole title of one talk, wrapped, plus when, how long and where.
 ******************************************************************************
 */

#include "gui/screens/DetailScreen.hpp"

#include "TitleSplit.hpp"

#include <cmath>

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

// The layout circle is 216 px across - the app's own content circle, inside a Ø238 glass
// (DEVICE.md). A wrapped title gets 190 px of it, which keeps every line inside the
// circle rather than only the middle one.
constexpr lv_coord_t kTextW = 190;
constexpr lv_coord_t kTextX = (240 - kTextW) / 2;

/// The META column - time, room, track - is narrower than the body column, and that is a
/// geometry result, not taste: DEVICE.md puts the app's layouts inside a content circle of
/// r=108, and a 190 px line whose corners are at (25,54) or (215,182) is 108-116 px from the
/// centre. Measured per corner, 150 px at x=45 puts all three inside. The body column can
/// stay 190 only because it sits high enough that its corners clear the circle.
/// The widest a line may be at vertical span [y, y+h] and still sit inside the content
/// circle. Every width on this screen is DERIVED from this instead of being a constant that
/// was guessed once: a fixed 150 px left "Ethics, Society..." truncated while the circle at
/// that height was still ~170 px wide, and the guess is different for every row.
constexpr int kCircleR = 108;          // DEVICE.md: the app lays out inside Ø216
constexpr int kScreenMid = 120;

void animTitleY(void* var, int32_t value)
{
    lv_obj_set_y(static_cast<lv_obj_t*>(var), static_cast<lv_coord_t>(value));
}

inline lv_coord_t lineWidthAt(int y, int h)
{
    const int dyTop = (y > kScreenMid) ? (y - kScreenMid) : (kScreenMid - y);
    const int dyBot = ((y + h) > kScreenMid) ? ((y + h) - kScreenMid) : (kScreenMid - (y + h));
    const int dy = (dyTop > dyBot) ? dyTop : dyBot;
    if (dy >= kCircleR) {
        return 40;                     // degenerate slot: something narrow rather than none
    }
    // 4 px of breathing room per side so glyph edges do not touch the curve.
    return static_cast<lv_coord_t>(2 * static_cast<int>(std::sqrt(
        static_cast<double>(kCircleR * kCircleR - dy * dy))) - 8);
}

constexpr lv_coord_t kMetaW = 150;     // kept for the room/time rows' default
constexpr lv_coord_t kMetaX = (240 - kMetaW) / 2;
constexpr lv_coord_t kTrackW = kMetaW;
constexpr lv_coord_t kTrackX = kMetaX;
constexpr lv_coord_t kTitleViewH = 62;   // 116..178: up to the room row

/// The band a title too long for the two-face layout gets: no hero line, so the whole title
/// is body text. 98 px is seven 14 px lines, and the WIDTH is what the circle still offers at
/// the band's lowest line - lineWidthAt(182, 14) = 169 px - because a box wider than the
/// circle at its bottom line clips that line at both ends (the "t, Culture and Beau" report).
/// Seven lines of ~20 characters is 140: more than the longest title in the programme (132),
/// so the marquee stays off for real data.
constexpr lv_coord_t kLongX     = 35;    // (240 - 169) / 2
constexpr lv_coord_t kLongY     = 84;    // below the time label, which ends at 82
constexpr lv_coord_t kLongW     = 169;
constexpr lv_coord_t kLongH     = 118;   // 84..202: eight 14 px lines
/// Where the hint (and the empty track label) sit while a long title has the band: below it,
/// where the circle still gives 122 px - enough for the room and nothing more.
constexpr lv_coord_t kLongHintY = 206;

/// The reading column. Not the title band's 169 px: that width was computed from the chord at
/// y=168 and then used down to y=202, where the circle is only 83 px wide, so a full line at
/// the bottom of the band lost its first and last glyph on hardware. 154 px is the chord at
/// y=191 - the last line this column can draw - at x=43.
///
/// Pitch is 21 px, not the font's own 19: at 19 the block reads as a grey mesh, and the eye
/// lands on the wrong line. Five lines a page, so the step is exactly 105 px and a page never
/// starts or ends inside a glyph.
constexpr lv_coord_t kReadX    = 43;     // (240 - 154) / 2
constexpr lv_coord_t kReadY    = 86;     // below the time line
constexpr lv_coord_t kReadW    = 154;
constexpr lv_coord_t kReadH    = 105;    // five 21 px lines
constexpr lv_coord_t kReadStep = 105;
// Below this much overflow the marquee is not used: a two- or ten-pixel shuffle reads as a
// glitch, not as scrolling. One line is the smallest move that carries meaning.
constexpr lv_coord_t kMinScrollTravel = 17;
constexpr lv_coord_t kTrackY = 194;   // one word at the very bottom

// The save state's pill, in the band above the time. The circle is 216 across centred at
// (120,120), so its half-width at row y is sqrt(108^2 - (y-120)^2): at the pill's deepest
// row (y=52) that is 84 px, which leaves x=36..204 - so a 96 px pill at x=72 clears the
// bezel by 36 px on each side. Same construction as Home's pill, and the same reason.
constexpr lv_coord_t kSavedX = 72;
constexpr lv_coord_t kSavedY = 44;
constexpr lv_coord_t kSavedW = 96;
constexpr lv_coord_t kSavedH = 22;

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

    // The save state, first and above everything: it is the one thing on this screen the
    // user can CHANGE, and on a watch the answer to "did that work?" has to be where the
    // eye already is. Box before label, because LVGL draws in creation order.
    mSavedBox = Draw::box(mRoot, kSavedX, kSavedY, kSavedW, kSavedH, Palette::kSurface,
                          LV_RADIUS_CIRCLE);
    mSavedLabel = Draw::label(mRoot, &hack_regular_16, "", kSavedX, kSavedY + 3, kSavedW,
                              LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_obj_set_height(mSavedLabel, kSavedH);

    // The time leads, small and dim: it is how a user finds this talk again in the
    // list, so it is the label they arrived with rather than the thing they came to read.
    // kText, not kNow. Teal is a FILL colour on this panel - as type on the dark background
    // it reads as a darker blue than the panel behind it, which is exactly how it looked on
    // the watch. The guide's own note calls the neutral "the most legible thing on it", and
    // the hierarchy here comes from the italic face and the size, not from the colour.
    mWhenLabel = Draw::label(mRoot, &hack_italic_14, "", (240 - lineWidthAt(68, 14)) / 2, 68,
                             lineWidthAt(68, 14), LV_TEXT_ALIGN_CENTER, Palette::kText);

    // The title, centred and wrapped. LONG_WRAP is the whole point of this screen: the
    // list row has ~205 px at 30 px type and could only ever show one truncated line.
    // Jersey 10, the same face as the Home heading - the review's F2/F5: a talk title
    // should look the same wherever it appears, and one face used on one screen is
    // decoration rather than a system. It also gives the title the weight it needs: at
    // body size, hierarchy against the meta line rested on colour alone.
    mTitleLabel = Draw::label(mRoot, &jersey10_24, "", (240 - lineWidthAt(88, 26)) / 2, 88,
                              lineWidthAt(88, 26),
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
    // THREE lines now. The category gave up its second line, so the subtitle - the part that
    // actually carries the talk's name - takes it: 116..172 instead of stopping at 154.
    {
        // Width from the MIDDLE of the block, not its top edge: taken at 116 the last lines
        // ran into the bezel ("Hacking" under the arc at the right rim).
        const lv_coord_t w = lineWidthAt(148, 16);
        mTitleBox = lv_obj_create(mRoot);
        lv_obj_remove_style_all(mTitleBox);
        lv_obj_set_size(mTitleBox, w, kTitleViewH);
        lv_obj_set_pos(mTitleBox, (240 - w) / 2, 116);
        lv_obj_clear_flag(mTitleBox, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(mTitleBox, LV_OBJ_FLAG_CLICKABLE);
    }
    mTitleRest = Draw::label(mTitleBox, &hack_regular_16, "", 0, 0, lineWidthAt(148, 16),
                             LV_TEXT_ALIGN_CENTER, Palette::kText);
    // WRAP, not DOTS. DOTS decides on its own how much text it will keep and appended "t..."
    // while the row still had ~150 px spare - measured, not guessed. WRAP lays every word out
    // and only clips what genuinely does not fit the height below.
    lv_label_set_long_mode(mTitleRest, LV_LABEL_LONG_MODE_WRAP);
    // Three 16 px lines at the default spacing need ~59 px and only 54 are free above the
    // room row, so the third line was clipped to "t..." while the words were perfectly
    // placeable. Tighten the leading instead of pushing the layout down: 3 x 16 - 2 x 4 = 40.
    // NORMAL leading, three lines. The -4 that squeezed four lines in also closed the gap
    // between them until "EU Digital Omnibus" and "targeting GDPR" looked stacked - the
    // user's report. Three lines at the font's own spacing read properly; a title that
    // needs a fourth is ellipsised rather than crammed.
    lv_obj_set_style_text_line_space(mTitleRest, 0, 0);
    // Tall enough for any title. The WINDOW clips; the label must not clip itself, because
    // LVGL resolved a content height of 59 px and cut the fourth line mid-glyph.
    lv_obj_set_height(mTitleRest, 240);
    mFit.init(mRoot, &jersey10_24);

    // Duration and room. The room NAME only exists on this message - the list page has no
    // room for it and carries an index instead.
    // Same reasoning as the time above: this line is read, not merely seen.
    mRoomLabel = Draw::label(mRoot, &hack_italic_14, "", (240 - lineWidthAt(178, 14)) / 2, 178,
                             lineWidthAt(178, 14),
                             LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_label_set_long_mode(mRoomLabel, LV_LABEL_LONG_WRAP);

    // The talk's track, at the bottom. Green is this app's track colour on every screen -
    // the filter header on the list, the committed value in the picker - so a user who
    // has seen a filter sees the same mark here. It sits below the meta line rather than
    // beside it because the title can reach three lines (to about y145), and beside the
    // time because at y=60 the circle leaves only ~180 px - not enough for both the time
    // and a track name, and cutting the track name is the worst of the three options.
    // 186, not 196, and narrower than the body column. The panel is a CIRCLE: at y=204 its
    // usable width is already down to x 34..206, and a centred 190 px line starting at 196
    // ran to x 29..210 - both ends outside the glass, which is exactly what the user
    // reported as "the bottom line is not fully visible". 160 px at y=186 ends at y=200,
    // where the circle still offers +-89 px.
    // ONE WORD. The user's call on the detail screen: the full category is not needed here
    // ("we don't have to render the category - at least not in full - one word maybe"). The
    // full name lives in the picker, where it is being chosen; here it only has to say which
    // strand the talk belongs to. Two lines at the bottom also read as a broken edge, which
    // is what he saw on the watch.
    mTrackLabel = Draw::label(mRoot, &hack_italic_14, "",
                              (240 - lineWidthAt(kTrackY, 14)) / 2, kTrackY,
                              lineWidthAt(kTrackY, 14),
                              LV_TEXT_ALIGN_CENTER, Palette::kHighlight);
    lv_label_set_long_mode(mTrackLabel, LV_LABEL_LONG_MODE_CLIP);

    // The bottom row is the HINT's from now on, not the track word's: DOWN opens the text and
    // nothing else on the screen says so, while the track is already the filter that led here.
    // Measured: a 14 px line at y=200 sits on top of the word at 194, and lower the circle
    // clips it, so the two cannot both have this row. A title over 96 characters is the one
    // exception - it puts the room here and the hint steps aside (see updateChrome).

    // The abstract: the same band the long title uses, because the two never appear at
    // once. Body face, not the hero face - this is prose to read, and a 24 px display face
    // at 169 px would give about eight characters a line. Height is CONTENT so LVGL can
    // say how tall the text really is; that height is what the scroll clamps against, and
    // the BOX is what clips it.
    {
        mSummaryBox = lv_obj_create(mRoot);
        lv_obj_remove_style_all(mSummaryBox);
        lv_obj_set_size(mSummaryBox, kReadW, kReadH);
        lv_obj_set_pos(mSummaryBox, kReadX, kReadY);
        lv_obj_clear_flag(mSummaryBox, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(mSummaryBox, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(mSummaryBox, LV_OBJ_FLAG_HIDDEN);
    }
    mSummaryLabel = Draw::label(mSummaryBox, &hack_regular_16, "", 0, 0, kReadW,
                                LV_TEXT_ALIGN_LEFT, Palette::kText);
    lv_label_set_long_mode(mSummaryLabel, LV_LABEL_LONG_MODE_WRAP);
    // 19 px line box + 2 = 21 px pitch (1.31 em). Measured: the reviewer counted 17 px on a
    // 16 px face in the old frames, which with only a 3-tone ramp read as one grey block.
    lv_obj_set_style_text_line_space(mSummaryLabel, 2, 0);
    lv_obj_set_height(mSummaryLabel, LV_SIZE_CONTENT);

    // The arcs and the hint are set by updateChrome(), not here: they depend on whether the
    // title or the text is on screen, and a lit arc must mean "this button does something" in
    // BOTH states. The wearer's report was the other way round - a lit arc over a button that
    // did nothing - because L1's act (the Speakers screen) had been removed from under it.
    mButtons = new SDK::LVGL::Buttons(mRoot);

    // The one line under the band. It replaced the track word: the track is already the
    // filter that led here, while "DOWN opens the text" is the only news on this screen.
    mHintLabel = Draw::label(mRoot, &hack_italic_14, "DOWN text", 0, kTrackY, 240,
                             LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    updateChrome();
}


void DetailScreen::onShow()
{
    // Ask for the talk the list was showing. This screen holds no talk of its own and
    // cannot: the full title only exists in the service's schedule.
    mRequested = mModel.selected();
    mTalkIdx   = fahrplan::Message::kNotInSequence;  // and it does not know WHICH talk yet
    mModel.requestDetail(mRequested);

    // The previous talk's text must not stand over this one while the answer is in flight.
    mHasSummary = false;
    showSummary(false);


    // Until the answer lands, say so rather than leaving the previous talk on screen -
    // a detail view showing the WRONG talk is worse than one admitting it is loading.
    lv_label_set_text(mWhenLabel, "");
    lv_label_set_text(mTitleLabel, "Loading...");
    lv_label_set_text(mRoomLabel, "");
}


void DetailScreen::updateChrome()
{
    if (mButtons == nullptr || mHintLabel == nullptr) {
        return;
    }

    const bool bottomRowTaken = (mLongTitle && !mSummaryShown);

    if (mSummaryShown) {
        // Reading: both left buttons move a page, which is navigation and therefore white,
        // as the list's scroll arcs are. SELECT still saves, BACK still leaves.
        mButtons->set(SDK::LVGL::Buttons::WHITE, SDK::LVGL::Buttons::WHITE,
                      SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);
        lv_label_set_text(mHintLabel, "UP DOWN page");
        lv_obj_clear_flag(mHintLabel, LV_OBJ_FLAG_HIDDEN);
    } else {
        // The title: UP does nothing (its view went with the Speakers screen), so its arc is
        // DARK. A lit arc that does nothing is the bug the wearer reported as "the upper
        // left button seems dead ... but still there's this half circle".
        mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::AMBER,
                      SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);
        lv_label_set_text(mHintLabel, "DOWN text");
        // A title too long for the two-face layout puts the room at the bottom row; the hint
        // gives way there rather than printing through it.
        if (bottomRowTaken) {
            lv_obj_add_flag(mHintLabel, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_flag(mHintLabel, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void DetailScreen::onHide()
{
    // Leaving with the text open must not leave the title hidden behind it for the next talk.
    showSummary(false);
}

void DetailScreen::showSummary(bool on)
{
    if (!mHasSummary && mRead[0] == '\0') {
        on = false;
    }
    mSummaryShown = on;

    if (on) {
        // The band is shared with the title page, so its furniture gives way. The duration
        // and room row sits at y=178 INSIDE the reading box: leaving it printed "45 min -
        // fork" across the third line of the first German abstract.
        mSummaryOffset = 0;
        mReadPage      = 0;
        lv_obj_set_y(mSummaryLabel, 0);
        lv_obj_clear_flag(mSummaryBox, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(mTitleLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(mTitleBox, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(mTrackLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(mRoomLabel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(mSummaryBox, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(mTitleLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(mTitleBox, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(mRoomLabel, LV_OBJ_FLAG_HIDDEN);
        // The track word keeps the bottom row only for a long title, where the hint is the
        // thing that gives way; in the normal case the hint owns that row.
        if (mLongTitle) {
            lv_obj_clear_flag(mTrackLabel, LV_OBJ_FLAG_HIDDEN);
        }
    }
    updatePager();
    updateChrome();
}

void DetailScreen::scrollSummary(int direction)
{
    if (!mSummaryShown || mSummaryLabel == nullptr) {
        return;
    }

    lv_obj_update_layout(mSummaryLabel);
    const lv_coord_t total  = lv_obj_get_height(mSummaryLabel);
    const lv_coord_t maxOff = (total > kReadH) ? (total - kReadH) : 0;

    lv_coord_t next = mSummaryOffset + (direction > 0 ? kReadStep : -kReadStep);
    if (next < 0) {
        // Above the first page is the talk itself: a state, not an empty page.
        showSummary(false);
        return;
    }
    if (next > maxOff) {
        next = maxOff;   // stop at the end; wrapping reads as "the text restarted"
    }
    mSummaryOffset = next;
    lv_obj_set_y(mSummaryLabel, -next);

    mReadPage = static_cast<uint16_t>((next + kReadStep - 1) / kReadStep);
    updatePager();
}

void DetailScreen::updatePager()
{
    if (mWhenLabel == nullptr) {
        return;
    }
    if (!mSummaryShown) {
        lv_label_set_text(mWhenLabel, mWhenBase);
        return;
    }

    lv_obj_update_layout(mSummaryLabel);
    const lv_coord_t total = lv_obj_get_height(mSummaryLabel);
    unsigned pages = static_cast<unsigned>((total + kReadStep - 1) / kReadStep);
    if (pages == 0) {
        pages = 1;
    }
    // The page count rides in the time line: the one row that is always on screen. A 25-page
    // abstract with no marker is most of what made reading feel broken.
    std::snprintf(mWhenBuf, sizeof mWhenBuf, "%s · %u/%u", mWhenBase,
                  static_cast<unsigned>(mReadPage + 1u), pages);
    lv_label_set_text(mWhenLabel, mWhenBuf);
}

void DetailScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::L1:
            // One screen, one scroll: UP is the page before. On the first page it returns to
            // the title, which is the state the talk arrives in.
            if (!mSummaryShown) {
                break;   // on the title page there is nothing above
            }
            scrollSummary(-1);
            break;

        case Btn::L2:
            // DOWN enters the text from the title, then pages. It does not wrap at the end:
            // a jump back to the top reads as "the text restarted".
            if (!mSummaryShown) {
                if (!mHasSummary && mRead[0] == '\0') {
                    break;
                }
                showSummary(true);
            } else {
                scrollSummary(1);
            }
            break;

        case Btn::R1:
            // Save this talk to the user's day, or take it out of it. The DESIRED state
            // travels rather than a toggle, so the service cannot be asked to flip
            // something it has already flipped - and the pill does not move here: it
            // moves when the service says so, which is what makes a failed write visible
            // instead of assumed.
            //
            // A save is named by the GUID, not the schedule index: the index is the talk's
            // place in a programme that can be revised, and the mark has to survive that.
            // The guid does NOT ride on the Detail message - that message RENDERS the talk
            // and must fit the pool - so it arrives alongside, on a DetailId, and is taken
            // only when it names the talk on screen (mTalkIdx). A talk with no identity, or
            // an identity that has not arrived, has a null guid and simply cannot be saved;
            // the button does nothing rather than storing a placeholder that would later
            // match some other identity-less talk.
            if (mTalkIdx != fahrplan::Message::kNotInSequence
                && mModel.detailGuidTalkIdx() == mTalkIdx
                && !mModel.detailGuid().isNull()) {
                mModel.setSaved(mModel.detailGuid(), !saved());
            }
            break;

        case Btn::R2:
            // Back out of the text first, then to the list. Two presses, in the order the
            // eyes went in: the talk, then the row it came from.
            if (mSummaryShown) {
                showSummary(false);
                break;
            }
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

void DetailScreen::onLongPress(uint8_t code)
{
    // Deliberately nothing. Holding DOWN used to move the day filter on and leave for the
    // list; DOWN is now the talk's text, and a held DOWN while reading would throw the
    // reader into another day's list. The day a talk belongs to cannot change - it is
    // stated above the title - and the filter's DAY row is where days are chosen.
    (void)code;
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
    // when the user has already gone back and opened a different row.
    //
    // Matched on talkIdx once there is one, because a save is answered in the schedule's
    // numbering and the list's numbering may have moved underneath it - in "my day",
    // unsaving the talk being read takes it out of the view being read from, and the reply
    // then carries kNotInSequence rather than a position that now holds another talk. The
    // first answer is the exception: it is the reply to `mRequested`, which is a filtered
    // index, and the screen has no talkIdx to compare until it arrives.
    if (mTalkIdx == fahrplan::Message::kNotInSequence) {
        if (d.index != mRequested) {
            return;
        }
    } else if (d.talkIdx != mTalkIdx) {
        return;
    }
    mTalkIdx = d.talkIdx;

    if (d.title[0] == '\0') {
        // The service answered "no such talk" - the index was past the end of the filtered
        // schedule. Better to say that than to leave "Loading..." forever.
        lv_label_set_text(mSavedLabel, "");
        lv_obj_add_flag(mSavedBox, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(mWhenLabel, "");
        lv_label_set_text(mTitleLabel, "Talk not found");
        lv_label_set_text(mTitleRest, "");
        lv_label_set_text(mRoomLabel, "");
        lv_label_set_text(mTrackLabel, "");
        return;
    }

    // The abstract, decoded ONCE per talk and kept in the store's buffer: scrolling must
    // not pay for an inflate, and this screen shows one talk at a time. A talk the feed had
    // no text for simply has none - the band is not offered, and nothing says "empty".
    {
        const auto summary = mAbstracts.text(d.talkIdx);
        mHasSummary = (summary.status == fahrplan::AbstractStore::Status::Ok);

        // The speakers USED to open the text here. They cannot: the Detail message's credit
        // field is 4 bytes (the pool is 216 and the title took 144), so the service can only
        // ever write "..." into it. A line reading "With ..." is worse than no line, so the
        // credit is absent until a companion message exists - which is a protocol change, not
        // a screen change. The separate Speakers screen is gone for the same reason: it had
        // nothing real to show either.
        mRead[0] = '\0';
        if (mHasSummary) {
            std::snprintf(mRead, sizeof mRead, "%s", summary.data);
        } else {
            std::snprintf(mRead, sizeof mRead, "No description in the programme");
        }
        lv_label_set_text(mSummaryLabel, mRead);
        mSummaryOffset = 0;
        lv_obj_set_y(mSummaryLabel, 0);
        mReadPage = 0;
        showSummary(false);
        updatePager();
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
    // The pager is composed from this, so the time is kept on its own before anything adds
    // to it; the summary block above ran before this line and re-renders here.
    std::snprintf(mWhenBase, sizeof mWhenBase, "%s", mWhenBuf);
    lv_label_set_text(mWhenLabel, mWhenBuf);
    updatePager();

    // The title, in TWO faces - and the break is SEMANTIC, not where the pixels ran out.
    //
    // fitFirstLine cuts at the longest prefix that fits, which produced "KI-Bullshit im
    // Beruf - und was man als Betriebsrat dagegen t..." on the list and "...vor dem
    // Algorithm" here. splitTitle finds the author's own boundary (a spaced dash, a colon, a
    // sentence end) and the two halves become headline and subtitle. Width fitting is kept as
    // a fallback for the case where the semantic head is itself too wide for the hero line.
    {
        char hero[96];
        const fahrplan::TitleParts parts = fahrplan::splitTitle(d.title);

        // THE WHOLE TITLE, when the two-face layout cannot hold it.
        //
        // A hero line plus three body lines is about 96 characters. The committed programme
        // has titles up to 132, and this screen's whole claim is that it shows one talk in
        // full - so a title longer than the band takes the band: no hero line, the body face,
        // and every line the circle can give it. The geometry is kLong* below, and the
        // arithmetic there is why 132 fits without the marquee.
        mLongTitle = std::strlen(d.title) > 96;
        if (mLongTitle) {
            lv_anim_delete(mTitleRest, nullptr);
            lv_label_set_text(mTitleLabel, "");
            lv_obj_set_pos(mTitleBox, kLongX, kLongY);
            lv_obj_set_size(mTitleBox, kLongW, kLongH);
            lv_obj_set_pos(mTitleRest, 0, 0);
            lv_obj_set_width(mTitleRest, kLongW);
            lv_obj_set_style_text_font(mTitleRest, &hack_italic_14, 0);
            // -2 leading: hack_italic_14 lays out on a 16 px line, so eight lines at the
            // font's own spacing need 128 px and the band has 118. -2 makes it 14 px a line
            // (112 px) and keeps a visible gap between them; -4, tried earlier at 16 px type,
            // closed the gap until lines looked stacked.
            lv_obj_set_style_text_line_space(mTitleRest, -2, 0);
            lv_label_set_text(mTitleRest, d.title);
            // The hint and the (now empty) track label move below the band: at y=194 the
            // eighth line would sit on top of them, and "UP speakers" is the only thing on
            // this screen that names the L1 view.
            lv_obj_set_y(mTrackLabel, kLongHintY);
            // The band the room line used to occupy is the title's now, so the facts move to
            // the two rows that are still free: the duration joins the time line, and the room
            // joins the track word at the bottom. Until this, a title over 96 characters
            // silently dropped "45 min" - the reviewer caught frames 1 and 5 disagreeing.
            std::snprintf(mWhenBuf, sizeof mWhenBuf, "%s · %u min", mWhenBase,
                          static_cast<unsigned>(d.durMin));
            lv_label_set_text(mWhenLabel, mWhenBuf);
            // The room, not the track, in the bottom row: the room says where to go, and on
            // this path it is the fact with no other home. The colour goes dim so the row does
            // not claim to be a track.
            std::snprintf(mRoomBuf, sizeof mRoomBuf, "%s", d.room);
            lv_label_set_text(mTrackLabel, mRoomBuf);
            lv_obj_set_style_text_color(mTrackLabel, Draw::rgb(Palette::kTextDim), 0);
            lv_obj_add_flag(mRoomLabel, LV_OBJ_FLAG_HIDDEN);
        } else {
        // Back to the two-face geometry: the screen object is reused for the next talk, and a
        // title that took the whole band must not leave it where it was.
        lv_obj_clear_flag(mRoomLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_y(mTrackLabel, kTrackY);
        lv_obj_set_pos(mTitleBox, (240 - lineWidthAt(148, 16)) / 2, 116);
        lv_obj_set_size(mTitleBox, lineWidthAt(148, 16), kTitleViewH);
        lv_obj_set_pos(mTitleRest, 0, 0);
        lv_obj_set_width(mTitleRest, lineWidthAt(148, 16));
        lv_obj_set_pos(mRoomLabel, (240 - lineWidthAt(178, 14)) / 2, 178);
        lv_obj_set_width(mRoomLabel, lineWidthAt(178, 14));
        std::size_t used = 0;
        bool semantic = false;
        if (parts.tail[0] != '\0') {
            used = fitFirstLine(mFit, parts.head, kTextW, hero, sizeof hero);
            semantic = (hero[used] == '\0');      // the whole headline fitted
        }
        if (semantic) {
            lv_label_set_text(mTitleLabel, hero);
            lv_label_set_text(mTitleRest, parts.tail);
        } else {
            used = fitFirstLine(mFit, d.title, kTextW, hero, sizeof hero);
            lv_label_set_text(mTitleLabel, hero);
            lv_label_set_text(mTitleRest, d.title[used] != '\0' ? d.title + used : "");
        }
        // Same face either way now, and the marquee decides from the text it was given -
        // calling it only on the semantic path left every fallback title clipped and still.
        startTitleScroll();
        }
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
    // Truncated HERE, not by the label's long mode. The watch showed "t, Culture and Beau"
    // for "Art, Culture and Beauty": clipped on both sides with the glyphs overlapping,
    // because the centred label overflowed its box and LVGL clipped rather than ellipsized.
    // A character budget plus an explicit ellipsis is deterministic and testable.
    {
        // First word only: "Ethics,", "Security", "Hardware". A trailing comma is dropped so
        // the line does not end on punctuation it has no second half for.
        char word[fahrplan::kTrackNameMax + 1];
        std::snprintf(word, sizeof word, "%s", d.track);
        for (char* p = word; *p != '\0'; ++p) {
            if (*p == ' ') {
                *p = '\0';
                break;
            }
        }
        const std::size_t wl = std::strlen(word);
        if (wl > 0 && (word[wl - 1] == ',' || word[wl - 1] == '&')) {
            word[wl - 1] = '\0';
        }
        lv_label_set_text(mTrackLabel, word);
    }

    showSaved();
    updateChrome();
}

bool DetailScreen::saved() const
{
    return (mModel.detail().flags & fahrplan::Message::ITEM_SAVED) != 0;
}

void DetailScreen::showSaved()
{
    // The state comes from the MODEL - the last thing the service said - and never from the
    // button press. A save that failed to reach the service, or that the service refused,
    // therefore shows as it is rather than as the user hoped.
    const bool on = saved();

    lv_obj_remove_flag(mSavedBox, LV_OBJ_FLAG_HIDDEN);
    std::snprintf(mSavedBuf, sizeof mSavedBuf, "%s", on ? "SAVED" : "NOT SAVED");
    lv_label_set_text(mSavedLabel, mSavedBuf);

    // Teal for "on" and the receding surface for "off" - the same two fills Home's NOW
    // pill and room badge use, because a pill that is always the same colour stops saying
    // anything. Black type on the light fill, white on the dark one, which is Home's rule
    // too: it is the one pairing that stays legible on this panel both ways round
    // (7.3:1 and 6.0:1). The dim grey used for secondary text would be 2.8:1 on the dark
    // fill, and on a state pill the WORD is the state - it is not the place to be quiet.
    lv_obj_set_style_bg_color(mSavedBox, Draw::rgb(on ? Palette::kNow : Palette::kSurface),
                             LV_PART_MAIN);
    lv_obj_set_style_text_color(mSavedLabel, Draw::rgb(on ? Palette::kDark : Palette::kText),
                                LV_PART_MAIN);
}

void DetailScreen::startTitleScroll()
{
    if (mTitleRest == nullptr || mTitleBox == nullptr) {
        return;
    }
    lv_anim_delete(mTitleRest, nullptr);
    lv_obj_set_y(mTitleRest, 0);
    // Back to the body face and normal leading first: a previous title may have changed both.
    lv_obj_set_style_text_font(mTitleRest, &hack_regular_16, 0);
    lv_obj_set_style_text_line_space(mTitleRest, 0, 0);
    lv_obj_update_layout(mTitleRest);

    // SELF height: inside a fixed-size parent, get_height() reports the parent's height, which
    // made a five-line title measure as fitting.
    lv_coord_t textH = lv_obj_get_self_height(mTitleRest);
    if (textH > kTitleViewH) {
        // Step the face down before moving anything. 14 px is ~8.3 px per character, so the
        // same window holds four lines instead of three - which is every title in the feed,
        // and still text reads better than text that slides. The user asked for a marquee
        // "FALLS nötig"; with the smaller face it usually is not.
        lv_obj_set_style_text_font(mTitleRest, &hack_italic_14, 0);
        lv_obj_update_layout(mTitleRest);
        textH = lv_obj_get_self_height(mTitleRest);
    }
    if (textH > kTitleViewH) {
        const lv_coord_t over = textH - kTitleViewH;
        if (over < kMinScrollTravel) {
            // A few pixels over is not worth sliding: the title rocked one line down and up,
            // forever, which the user read as the screen being broken. Tighten the leading
            // by up to 4 px instead and leave it still.
            lv_obj_set_style_text_line_space(mTitleRest, static_cast<lv_coord_t>(-(over / 4 + 1)), 0);
            lv_obj_update_layout(mTitleRest);
            textH = lv_obj_get_self_height(mTitleRest);
        }
    }
    if (textH <= kTitleViewH) {
        return;                      // it fits now; nothing moves
    }

    // 40 px per second, a 0.9 s rest at each end, repeating while the screen is open.
    const lv_coord_t travel = textH - kTitleViewH;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, mTitleRest);
    lv_anim_set_exec_cb(&a, animTitleY);
    lv_anim_set_values(&a, 0, -travel);
    lv_anim_set_duration(&a, static_cast<uint32_t>(travel) * 25u);
    lv_anim_set_playback_duration(&a, static_cast<uint32_t>(travel) * 25u);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_repeat_delay(&a, 900);
    lv_anim_set_playback_delay(&a, 900);
    lv_anim_start(&a);
}
