/**
 ******************************************************************************
 * @file    ListScreen.cpp
 * @brief   The upcoming talks, on the SDK's WheelMenu.
 ******************************************************************************
 */

#include "gui/screens/ListScreen.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/Color.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/TextFit.hpp"
#include "gui/screens/ScreenManager.hpp"

#include "RelativeTime.hpp"

#define LOG_MODULE_PRX      "ListScreen"
#define LOG_MODULE_LEVEL    LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

namespace Draw  = SDK::LVGL::Draw;
namespace Color = SDK::GUI::Color;
namespace Btn   = SDK::GUI::Button;

using fahrplan::Message::ListPage;

namespace {

// Split a title over two lines at a word boundary, WITHIN the circle.
//
// The wheel draws its labels through Draw::label, which sets LV_LABEL_LONG_CLIP - not
// WRAP. So a long title does not wrap; it clips at both edges, and because the label is
// 240 px wide inside a 216 px circle the overflow lands outside the glass entirely. The
// app cannot change that mode (the SDK owns the widget), but an explicit '\n' is honoured
// even under CLIP, so the break is made here instead.
//
// The budget is the GLASS, not the label: kTitleBudget px keeps every line inside the
// circle at the row's height. Hack is monospace at ~9.6 px/char for 16 px type.
constexpr int32_t kTitleBudget = 210;
// 10, and the number moved because the row's SELECTED face did. Hack is monospace: the
// 16 px faces (regular and bold alike) advance 9.625 px, the 14 px italic 8.44. A title has
// to fit on the row it is DRAWN on, and every row is drawn in at least one of those faces -
// 21 characters at 9.625 px is 202 px, inside the 210 px glass; 22 would be 212 and clip.
//
// The alternative was two wraps, one per face, but the text would then RE-WRAP as the row
// slides into the centre: the same talk, suddenly broken in different places. At 21 x 3 the
// whole programme still fits except the four 70-plus-character titles, which end in the
// same place they did before - and the row that matters most is the one under the cursor,
// which is the face this budget is measured against.
constexpr int32_t kCharPx = 10;

// The track header, drawn above the wheel. At y=36 the glass spans x=52..188, so a 140 px
// box centred at x=120 leaves a real margin; Hack Italic 14 advances ~8.4 px/char, so the
// budget is 16 characters. Measured, the wheel never draws the row above its lens, so this
// band is free - see mTrackLabel.
constexpr lv_coord_t kTrackX     = 45;
constexpr lv_coord_t kTrackY     = 36;
// 148, not 140: "All tracks 11:00" is 16 characters and at 140 the header cut the filter
// to "11...". 148 rather than 150: the start time's last glyph reached x=194 on row
// y=40 where the O216 circle ends at x=192.5 - roundcheck flagged 2 rows of ink 0.4 px
// outside, on the shipped docs/screens/list.png as well. Shifted 2 px left the time's
// ink ends at 192.
constexpr lv_coord_t kTrackW     = 148;
constexpr int        kTrackChars = 16;

// THE STACKED HEADER - the saved set ON with a track chosen. The one-line band is
// 148 px, which is 18 characters at the 14 px italic face's MEASURED 8 px advance
// (runs on the frames: "SAVED All" inks 45..115 for 9 characters; the earlier "9 px a
// character" in this file was wrong, which is why the fitter fits 18 characters into
// the empty header and 12 beside the clock). Beside the row's clock the band is only
// 98 px = 12 characters, and "SAVED <track>" is longer than that for EVERY baked track
// name - the shortest, "SAVED Science", is 13 characters = 104 px - and 148 px even
// without a clock for anything past "SAVED Entertainment" (19 characters = 152 px).
// Truncating is what the wearer cannot read past: the render read "SAVED Art..." (and
// "SAVED Ethics, S..." in the empty case), hiding the track they had chosen.
//
// So that state uses a SECOND line above the wheel instead of cutting the filter:
//
//   y=36  the marker + day at the left ("SAVED", "SAVED D2"), the row's start time at
//         the right - the same band and the same 44 px clock as the one-line header
//   y=54  the track name IN FULL, centred, kNameChars characters per line
//   y=72  the name's second line when it needs one (the longest baked name is 28
//         characters: "Ethics, Society and Politics")
//
// 18 px is Hack Italic 14's own line_height, so the lines pitch at the font's height:
// ink runs 39..49, 57..67, 75..85 (descenders to 88). The wheel lens starts at y=101,
// which leaves 12 blank rows below the last descender. kNameW is 180 px (x 30..210) so
// a 19-character line (152 px) is never clipped by its own box, and the O216 chord at
// the TOP of line 2 (y=57) spans x 32.3..207.7 - 10 px of margin each side for the
// 152 px ink. kNameBudget is that 152 px, the fitter's last resort for a single word
// longer than a line (the wrapped lines are all <= 19 characters by construction).
// Every word in the baked programme is <= 13 characters, so two lines hold any track
// name the wire carries (kTrackNameChars = 32).
constexpr lv_coord_t kNameX       = 30;
constexpr lv_coord_t kNameY       = 54;
constexpr lv_coord_t kNameW       = 180;
constexpr int        kNameChars   = 19;
constexpr int32_t    kNameBudget  = kNameChars * 8;
/// Characters per line at the two row faces, measured against the glass rather than the
/// label (see kTitleBudget): 21 for the bold 16 the cursor row wears, 24 for the italic 14
/// the rows around it wear. Two numbers, because the two faces are different sizes and a
/// budget that fits one clips the other.
constexpr std::size_t kCenterChars = kTitleBudget / kCharPx;   // 21
constexpr std::size_t kItemChars   = 24;

// Wrap a WHEEL ROW's title. The rule - and the "..." that marks a cut - lives in
// fahrplan::wrapRowTitle (Messages.hpp), beside the row budget it serves, so the host test
// can prove the marker on the same numbers the screen uses.
std::size_t wrapTitle(char* dst, std::size_t cap, const char* src,
                      std::size_t perLine, int maxLines)
{
    return fahrplan::wrapRowTitle(dst, cap, src, perLine, maxLines);
}

// Wrap a track name over at most TWO centred lines for the stacked header (kNameX).
// Greedy at the last space inside the character budget; the remainder is the second
// line. Counting characters is exact for this face because Hack is monospace and the
// screen measures it (the fitter reports 8 px per character at 14 px italic, which is
// how the frames ink: see kTrackW). Returns the number of lines (0 for an empty name,
// 1 or 2) and writes the lines into line[0] / line[1].
//
// A single word longer than the budget cannot be split without a hyphen the feed did
// not give, so it stays whole on line 1 and the caller's fitter is the last resort.
int wrapTrackName(const char* src, char line[2][64], int chars)
{
    line[0][0] = '\0';
    line[1][0] = '\0';
    if (src == nullptr || src[0] == '\0' || chars <= 0) {
        return 0;
    }
    const std::size_t len = std::strlen(src);
    if (len <= static_cast<std::size_t>(chars)) {
        std::snprintf(line[0], 64, "%s", src);
        return 1;
    }
    // The last space at or before the budget: src[b] == ' ' breaks after b characters.
    // (b <= chars < len, so the index is always inside the string.)
    std::size_t brk = 0;
    for (std::size_t b = static_cast<std::size_t>(chars); b > 0; --b) {
        if (src[b] == ' ') {
            brk = b;
            break;
        }
    }
    if (brk == 0) {
        std::snprintf(line[0], 64, "%s", src);
        return 1;
    }
    const char* rest = src + brk + 1;
    while (*rest == ' ') {
        ++rest;
    }
    std::snprintf(line[0], 64, "%.*s", static_cast<int>(brk), src);
    std::snprintf(line[1], 64, "%s", rest);
    return 2;
}

// The wheel's slot is 240 px wide with a 220 px lens, inside a 216 px circle, so
// roughly 205 px of text actually survives. The menu's default selected face is
// SemiBold 30, which fits about 14 characters - far too short for a talk title, and
// LVGL clips the overflow at BOTH ends, so "Nothing scheduled" rendered as
// "othing schedule". Every item is therefore drawn in Medium 18 and measured against
// this budget, with the teal lens - not the type size - showing which is selected.
constexpr int32_t kItemBudget = 205;

// Hold-to-save ring: the SDK's full-edge TimerRing band, exactly as the UNA workout
// apps draw a countdown / hold-to-confirm prompt. SDK::LVGL::TimerRing owns the
// geometry (radius 112, stroke 9, 138 -> 402 TouchGFX degrees, dark grey track); ListScreen
// only hosts it, so the constants are not repeated here. The ring is created on the ROOT
// BEFORE the wheel host and the button arcs, so the wheel's labels draw OVER it (the ring
// never hides a glyph) and the button arcs remain on top of it, as in the TrackRun
// hold-confirm screen.

}  // namespace

ListScreen::ListScreen(Model& model)
    : Screen(model)
{
}

ListScreen::~ListScreen()
{
    mMenu.reset();  // stops a running slide before the root takes its objects
    delete mButtons;
    mButtons = nullptr;
}

void ListScreen::build()
{
    Draw::applyScreen(mRoot);

    // The hold ring is created FIRST, before the wheel host and the button arcs, so the
    // wheel's labels draw on top of it: the ring never covers the title it is timing, and
    // the button arcs stay visible over the band. The wheel's opaque selection lens would
    // hide the part of the ring inside the lens band, so clearWheelLensFill() makes that
    // lens transparent after each wheel build (see ensureMenu).
    //
    // TimerRing has no visibility setter for its dark track (construction creates it
    // visible), so the widget is hosted in a transparent container that is hidden at
    // rest and shown for the length of a hold. The container is 240 x 240 at (0, 0), so
    // the arc's full box (outer radius 116.5 -> 234 px, at 3..237) is inside it.
    mHoldRingHost = Draw::container(mRoot, 0, 0, 240, 240);
    mHoldRing = std::make_unique<SDK::LVGL::TimerRing>(mHoldRingHost);
    mHoldRing->setColor(Palette::kNow);
    mHoldRing->setProgress(0);
    Draw::setHidden(mHoldRingHost, true);

    // The wheel is built into a host of its own, created HERE and before the arcs, so
    // that a wheel built later - which a page of a different length needs - cannot put
    // its objects on top of them. See mWheelHost.
    // +14 px: with one row on screen the wheel's lens (87..153) leaves the block sitting above
    // the optical centre of the space between the header and the footer. Measured on the frame
    // the reviewer called "vertically adrift": the free band is 60..200, centre 130, and the
    // row's own box centre was 120.
    mWheelHost = Draw::container(mRoot, 0, 14, 240, 240);

    // Placeholder until the first page arrives, so the wheel is never built from a
    // zero-length item array (which would leave nothing on screen and no way to tell
    // loading from broken).
    mItems[0] = { SDK::LVGL::WheelMenu::Item::Style::Simple, "Loading..." };
    mItemCount = 1;
    ensureMenu();

    // L1/L2 are the wheel's own scroll. Their arcs are not decorative and not always on:
    // updateScrollArcs() lights the one that can move and leaves the other dark, so the
    // list says "nothing above this" where the user would press to find out. R1 amber =
    // act (open the selected talk, the only route to the detail screen), R2 white = back
    // to the now screen. The "jump to what is on now" that used to live on R1 is now the
    // L1R2 chord.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);
    updateScrollArcs();

    // Inset hard: at y=208 the circle only leaves about x=62..178.
    mStatusLabel = Draw::label(mRoot, &hack_regular_16, "", 62, 208, 116,
                               LV_TEXT_ALIGN_CENTER, Palette::kAlert);

    // The active filter, stated above the wheel. Green is the app's "in force" colour -
    // the picker marks its active row with it - and the teal lens stays what it always
    // was, the CURSOR. One highlight cannot mean both, so they are separate channels.
    mTrackLabel = Draw::label(mRoot, &hack_italic_14, "", kTrackX, kTrackY, kTrackW,
                              LV_TEXT_ALIGN_CENTER, Palette::kHighlight);

    // The cursor's time, in its OWN label at the right of the same band, drawn in the
    // same face. Two labels and not one string: a single fitted string gave the filter
    // and the clock one budget between them, and the fitter takes characters from the
    // END - so a long track name or a " - saved" mark deleted the time. Here the time is
    // measured first and the filter is fitted into whatever is left, which is the only
    // arrangement where the clock survives both.
    mTimeLabel = Draw::label(mRoot, &hack_italic_14, "", kTrackX, kTrackY, kTrackW,
                             LV_TEXT_ALIGN_RIGHT, Palette::kHighlight);

    // The track name IN FULL for the stacked header (see kNameX): the same face and the
    // same highlight colour, on the line below the marker band. Created hidden and shown
    // only for the saved+track state whose label does not fit line 1 - see showHeader().
    mNameLabel = Draw::label(mRoot, &hack_italic_14, "", kNameX, kNameY, kNameW,
                             LV_TEXT_ALIGN_CENTER, Palette::kHighlight);
    Draw::setHidden(mNameLabel, true);

    // The header measures at the face it draws with, so a "fits" answer is the real one.
    mFit.init(mRoot, &hack_italic_14);
}

const SDK::LVGL::WheelMenu::Fonts& ListScreen::fonts()
{
    // THE CURSOR IS THE TYPE. The row under the lens is drawn BOLD 16 and every other row
    // in italic 14 - heavier type and larger type, two levers, and the only two that were
    // left: see ensureMenu() for why the lens fill is not one of them.
    //
    // This replaces an inversion that shipped: the CENTRE row wore the smaller italic face
    // while the rows around it wore 16 px regular, so the row that looked selected was the
    // one that was not (measured: 652 px of ink selected against 921 unselected). A cursor
    // that makes the row it points at read LAST is worse than no cursor at all.
    //
    // The third font is the Tip line - the time under a talk title. It is 14, not 18: at 18
    // the time was the same size as the title it hangs beneath, so the two read as competing
    // lines rather than a heading and its detail. A hint should be smaller than the thing it
    // qualifies - which the selected row's bold 16 satisfies, and the unselected rows do not
    // (their title is 14 too), so the hint recedes on the row where it must.
    static const SDK::LVGL::WheelMenu::Fonts kFonts = {
        &hack_bold_16, &hack_italic_14, &hack_italic_14
    };
    return kFonts;
}

void ListScreen::updateScrollArcs()
{
    if (mButtons == nullptr) {
        return;
    }

    // "More rows that way" is about the ABSOLUTE list, not the page: the wheel holds a
    // window, so at the top of a page there may still be rows above it.
    const uint16_t sel = (mMenu != nullptr) ? mMenu->selected() : 0;
    const bool atTop = (mFirst == 0 && sel == 0);
    const bool atEnd = (mTotal == 0) ||
                       (static_cast<uint32_t>(mFirst) + sel + 1 >= mTotal);

    mButtons->setL1(atTop ? SDK::LVGL::Buttons::NONE : SDK::LVGL::Buttons::WHITE);
    mButtons->setL2(atEnd ? SDK::LVGL::Buttons::NONE : SDK::LVGL::Buttons::WHITE);
}

void ListScreen::ensureMenu()
{
    // WheelMenu's item count is fixed at construction: it has no count setter, slide()
    // returns early while the count is 1, and render() clears the slots past either end.
    // The count therefore cannot be corrected after the fact - a page of a different
    // length needs a NEW widget.
    //
    // That was the whole defect: the screen built the wheel once, around the single
    // "Loading..." placeholder, and every page afterwards was drawn into a widget that
    // still believed it held one item, so it could never slide.
    //
    // Rebuilding rather than constructing with the page size and leaving the unused
    // slots empty: the wheel must not be able to slide onto a slot with no talk in it,
    // and the bezel indicator derives its handle length from the count it is given.
    if (mMenu != nullptr && mMenuCount == mItemCount) {
        return;
    }

    mMenu.reset();  // stops a running slide, and unhooks the delete callback
    // The destructor deliberately leaves the widget's objects to the parent, so the host
    // is emptied by hand - otherwise the next wheel would draw over the last one.
    lv_obj_clean(mWheelHost);

    mMenuCount = mItemCount;
    mMenu = std::make_unique<SDK::LVGL::WheelMenu>(mWheelHost, mItems, mItemCount, fonts());

    // The selection lens, in the 40C3 teal rather than the SDK's default TEAL_DARK.
    // The deterministic checker caught this one and it is a real defect, not taste:
    // TEAL_DARK renders as #005555, which is 2.43:1 against the black background -
    // below the 3:1 floor - so the selected row barely separated from the panel. 40C3
    // teal (#00AAAA) is 7.33:1, and the white title on it is 8.64:1.
    // NO BAND, and this time the reasoning is about the ROW, not about teal.
    //
    // The cursor used to be carried by the fill alone, and the centre row was drawn in the
    // smaller italic face - so the row that looked selected was the one that was not. The
    // fix makes the CENTRE ROW the prominent one in its TYPE (bold 16 against italic 14,
    // see fonts()), which works on any fill. A band on top of that still has to keep two
    // strings legible, the bold title AND the grey time under it, and there is no fill on
    // this panel that does: white on 40C3 teal is 4.8:1 for the title but 2.6:1 for the
    // 0xC0C0C0 hint line; the greys dark enough for the hint (0x404040) are the ones the
    // WATCH renders light, with pale type on them - the user's "grau auf weiss", which the
    // simulator cannot reproduce. So the lens stays the background: the fill says nothing,
    // and the type says it.
    mMenu->setBackground(Palette::kDark);
    // Not circular: the ends must be visible, because that is where the page flip is.
    mMenu->setCircular(false);
    // NO LEFT RAIL. It counts rows WITHIN the two-row page, so it jumps back to the bottom
    // at every page flip while the programme has barely moved - the user called this "what
    // makes the paging most confusing". The wheel's centre slot already says which row is
    // selected, so the rail carried no information the app does not show twice.
    // `setCount(1)` alone only hides the HANDLE; the rail is an arc between two angles, so it
    // is collapsed to zero length here (railMin == railMax) and stops being drawn.
    mMenu->indicator().setCount(1);
    mMenu->indicator().setConfig({0.0f, 280.0f, 280.0f});
    clearWheelLensFill();
}

void ListScreen::onShow()
{
    // Coming back from a talk: the screen is new (the old one was deleted), so the page has
    // to be fetched again anyway - ask for the one that contains the row we left on.
    const int32_t restore = mModel.takeListIndex();
    if (restore >= 0) {
        mWantIndex = static_cast<int16_t>(restore % kMaxItems);
        mModel.requestList(static_cast<uint16_t>((restore / kMaxItems) * kMaxItems));
    } else if (!mHavePage) {
        mWantIndex = 0;
        mModel.requestList(0);
    }
    rebuild();
}

void ListScreen::onHide()
{
    // Leaving the list clears any hold indicator that was on the glass, so a cached
    // screen cannot come back with a stale arc (the screen is usually destroyed, but
    // this keeps the state honest either way).
    showHoldRing(false);
}

void ListScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::L1:
            // Page FIRST, move only otherwise. Asking for the page and then also calling
            // prev() skipped a row at every boundary: the wheel advanced onto the new page
            // while the request was still in flight, so the landing index was off by one -
            // measured in the simulator log as `first=3 sel=1` right after a flip.
            if (mFirst > 0 && mMenu->selected() == 0) {
                mWantIndex = static_cast<int16_t>(kMaxItems - 1);
                requestAround(static_cast<uint16_t>(mFirst - 1));
            } else {
                mMenu->prev();
            }
            showHeader();
            updateScrollArcs();
            break;

        case Btn::L2:
            // Same order as L1: the page request REPLACES the move, it does not join it.
            if (mItemCount == kMaxItems && mMenu->selected() == mItemCount - 1
                && mFirst + mItemCount < mTotal) {
                mWantIndex = 0;
                requestAround(mFirst + mItemCount);
            } else {
                mMenu->next();
            }
            showHeader();      // the header carries the selected row's time
            updateScrollArcs();
            break;

        case Btn::R1:
            // R1 is "act" on every screen, and on a list the act is to open the row you
            // are on. This is the ONLY way to reach the detail screen that is testable in
            // the simulator, which is why it is here rather than on the chord: an input
            // you cannot exercise is an input you cannot claim works.
            //
            // The index passed on is the FILTERED one (mFirst + the wheel's position),
            // because that is the numbering the service pages over and answers with.
            // The empty state says "1 saved, none here - D4 - SELECT clears", so SELECT has
            // to do exactly that, and it has to be tested BEFORE the open-a-row branch: the
            // empty state is itself one row (mItemCount is 1), so the open branch would
            // otherwise take it and land on "Talk not found".
            if (mTotal == 0 &&
                mModel.listMode() == fahrplan::Message::kListModeSaved &&
                (mModel.activeDay() != fahrplan::Message::kAllDays ||
                 mModel.trackFilter() != fahrplan::Message::kAllTracks)) {
                mModel.setDay(fahrplan::Message::kAllDays);
                mModel.setTrack(fahrplan::Message::kAllTracks);
                mModel.requestList(0);
                break;
            }
            // Saved mode with no filter in force and still nothing to show. Two cases, and
            // the state says which: saved talks that are gone from the programme (SELECT
            // opens the filter, where the clear row can forget them), or nothing saved at
            // all (SELECT shows the programme, so a talk can be opened and saved). Both are
            // offered here rather than printed as a hint the screen does not honour.
            if (mTotal == 0 && mModel.listMode() == fahrplan::Message::kListModeSaved) {
                if (mModel.savedCount() > 0) {
                    ScreenManager::instance().goTo(ScreenId::Filter);
                } else {
                    mModel.setListMode(fahrplan::Message::kListModeAll);
                    mModel.requestList(0);
                }
                break;
            }
            // All talks are past and the filter screen holds the Hide past switch.
            if (mPlaceholder && mPastTotal > 0 &&
                mModel.listMode() == fahrplan::Message::kListModeAll) {
                ScreenManager::instance().goTo(ScreenId::Filter);
                break;
            }
            // Every other empty state is one placeholder row with no talk behind it, and the
            // wheel cannot tell: mItemCount is 1 for it. Without this the user's SELECT on
            // "Nothing saved yet" opened a detail that said "Talk not found" (measured in the
            // simulator: saved mode, nothing saved, filter cleared). "End of list" is the
            // same row - it names talks that are not on this page - so it is refused too.
            if (mPlaceholder) {
                break;
            }
            if (mMenu && mItemCount > 0) {
                const uint16_t absolute = static_cast<uint16_t>(mFirst + mMenu->selected());
                mModel.setSelected(absolute);
                // Remembered in the MODEL, not here: this screen is deleted the moment the
                // detail opens, so a member would be gone by the time we come back.
                mModel.rememberListIndex(absolute);
                ScreenManager::instance().goTo(ScreenId::Detail);
            }
            break;

        case Btn::R2:
            ScreenManager::instance().goTo(ScreenId::Home);
            break;

        case Btn::L1R2:
            // The chord carries "jump to what is on now" - the one thing a user wants
            // mid-conference and is otherwise several scrolls away. It lives here rather
            // than on R1 because R1 is the common action and this is the power one: the
            // Home screen already answers "what is on now", so nothing is lost if a
            // user never finds the chord. The SDK provides it for exactly this.
            if (mModel.haveSnapshot() && mModel.snapshot().current >= 0) {
                const uint8_t rf = mModel.snapshot().roomFilter;
                if (rf == fahrplan::Message::kAllRooms) {
                    const uint16_t cur = static_cast<uint16_t>(mModel.snapshot().current);
                    if (mHavePage && cur >= mFirst && cur < mFirst + mItemCount) {
                        // Already on this page: land on it here rather than asking the
                        // service for a page we are holding.
                        mMenu->select(static_cast<uint16_t>(cur - mFirst));
                    } else {
                        // Pages are page-aligned, so the index inside the page this talk
                        // will arrive on is its offset within the page size.
                        mWantIndex = static_cast<int16_t>(cur % kMaxItems);
                        requestAround(cur);
                    }
                }
            }
            break;

        default:
            // Clicks only: the press/release codes would double-fire every press.
            break;
    }
}

void ListScreen::onSnapshot(const fahrplan::Message::Snapshot& snap)
{
    // Talk count changes with EITHER filter, so a page fetched before a filter change is
    // no longer the page we think we have. Drop it and ask again.
    //
    // Both axes have to be tested. This guard originally watched the room filter alone,
    // and the track filter moves the count in exactly the same way - so picking a track
    // left the wheel showing the previous track's talks, and the selected row's tip (see
    // onListPage) kept naming the track the user had just moved away from. It compiled
    // and the suite passed either way, which is why it took a render to see.
    // The service recomputes these alongside the page; mirror them before any early return
    // so the empty-state wording and a changed Hide past always see the current values.
    mPastTotal = snap.pastListCount;
    if (mHavePage && (snap.roomFilter != mModel.listPage().roomFilter ||
                      snap.trackFilter != mModel.listPage().trackFilter ||
                      (snap.hidePast != 0) != (mPageHidePast != 0))) {
        mHavePage  = false;
        mWantIndex = 0;
        mModel.requestList(0);
        return;
    }
    // Hide past is a clock-dependent filter: a page fetched while a talk was still on
    // must be re-fetched once the service reports that talk has ended. The page carries
    // each item's start and duration, so no extra clock state is needed here.
    if (snap.hidePast != 0 && mHavePage && !mPlaceholder) {
        const fahrplan::Message::ListPage& page = mModel.listPage();
        bool anyEnded = false;
        for (uint8_t i = 0; i < page.count && i < fahrplan::Message::kListPageItems; ++i) {
            const uint64_t end = static_cast<uint64_t>(page.items[i].startEpoch) +
                                 static_cast<uint64_t>(page.items[i].durMin) * 60u;
            if (end <= static_cast<uint64_t>(snap.generatedEpoch)) {
                anyEnded = true;
                break;
            }
        }
        if (anyEnded) {
            mWantIndex = (mMenu != nullptr) ? static_cast<int16_t>(mMenu->selected()) : 0;
            mHavePage = false;
            mModel.requestList(page.first);
            return;
        }
    }
    rebuild();
}

void ListScreen::onListPage(const ListPage& page)
{
    mFirst = page.first;
    mTotal = page.total;
    mSavedTotal = page.savedTotal;
    mPageHidePast = mModel.hidePast() ? 1 : 0;

    const uint16_t nRaw = page.count;
    if (nRaw == 0 && page.total > 0 && page.first > 0) {
        // A save toggle in SAVED mode removed the last row of this page. Step back to
        // the page that still has talks instead of drawing an empty-state placeholder.
        mWantIndex = 0;
        requestAround(static_cast<uint16_t>(page.total - 1));
        return;
    }
    uint16_t n = page.count;
    if (n > kMaxItems) {
        n = kMaxItems;  // the message cannot carry more, but do not trust it blindly
    }

    // The active filter, resolved once. The selected row's tip names it (kTipChars): this
    // is the ONLY place on this screen a filter can be shown, because the wheel's rows are
    // 66 px with no gap and three of them fill the circle (kWheelY 87, kItemH 66), so a
    // separate indicator would have to cover a row. The tip is already the secondary line
    // on the row the user is looking at, which makes it the honest home for it.
    // The filter THIS page was built with, taken from the page rather than from the
    // snapshot. The two travel as separate messages and the page can be filled before the
    // snapshot that describes the same change has been handled - which is exactly what
    // happened: the tip stayed bare while the page was already correctly filtered. A page
    // is the authority on what it contains, so ask it.
    const uint8_t trackFilter = page.trackFilter;
    const bool    filtered    = (trackFilter != fahrplan::Message::kAllTracks);
    const char*   trackName   = filtered ? mModel.trackName(trackFilter) : nullptr;
    // Which set this page walks, taken from the PAGE and not from the request: the two
    // travel as separate messages, and a page is the authority on what it contains.
    const bool    savedMode   = (page.mode == fahrplan::Message::kListModeSaved);

    for (uint16_t i = 0; i < n; ++i) {
        const ListPage::Item& it = page.items[i];
        mRowSaved[i] = (it.flags & fahrplan::Message::ITEM_SAVED) != 0;

        // The bridge resolved the feed's local wall-clock time and sent it as text
        // ("11:30"), because formatting a local time needs the tz database the watch
        // does not have. That is the time a visitor reads off the printed programme, so
        // it is what the list shows.
        char* when = mWhens[i];
        const uint32_t now = mModel.haveSnapshot() ? mModel.snapshot().generatedEpoch : 0;
        if (it.whenMin != fahrplan::Message::kWhenNone) {
            std::snprintf(when, sizeof mWhens[i], "%02u:%02u",
                          static_cast<unsigned>(it.whenMin / 60),
                          static_cast<unsigned>(it.whenMin % 60));
        } else if (now != 0 && it.startEpoch >= now) {
            // No display time: an older bridge, or a talk whose time it could not
            // resolve. The relative time needs no timezone database and the service has
            // already told us when it computed this, so it still reads correctly.
            const uint32_t mins = (it.startEpoch - now + 59) / 60;
            if (mins == 0) {
                std::snprintf(when, sizeof mWhens[i], "now");
            } else {
                fahrplan::formatAhead(when, sizeof mWhens[i], mins);
            }
        } else {
            std::snprintf(when, sizeof mWhens[i], "on now");
        }

        // In the whole programme, a saved talk says so on its own row. This is the answer
        // to "which of these have I already picked?" while reading the programme, and the
        // tip is the only channel a row has that is not already carrying its title - the
        // wheel's other styles (an icon, a toggle) are for a different kind of widget.
        //
        // Not shown in "my day": every row there is saved, so a mark on each one would be
        // noise, and the header already names the view.
        //
        // The mark goes into the TIP and never into mWhens: mWhens is what the header
        // prints, and appending " - saved" there made the fitter spend the header's budget
        // on the mark and ellipsise the clock instead. ("All tracks 11:00" became
        // "All tracks 11:..." the moment the row under the cursor was saved.)
        const bool savedMark = !savedMode && (it.flags & fahrplan::Message::ITEM_SAVED) != 0;
        if (savedMark) {
            std::snprintf(mTips[i], sizeof mTips[i], "%s - saved", when);
        } else {
            std::snprintf(mTips[i], sizeof mTips[i], "%s", when);
        }

        // The title, twice: three lines for the cursor row (bold 16: 21 characters to the
        // glass) and two for the rows around it (italic 14: 24 characters), because those
        // two lines are what leave the row's own time line room to exist.
        //
        // A three-line title has no room for the tip beneath it, so the tip is dropped
        // (see below) - and with it went the " - saved" mark: a saved talk with a 3-line
        // title read as unsaved on the list. wrapCursorRowTitle carries the mark as a
        // suffix on the last title line in that case, inside the same glass budget.
        const std::size_t centerLines = fahrplan::wrapCursorRowTitle(
            mTexts[i], sizeof mTexts[i], it.title, kCenterChars, savedMark);
        wrapTitle(mAltTexts[i], sizeof mAltTexts[i], it.title, kItemChars, 2);
        mItems[i].style      = SDK::LVGL::WheelMenu::Item::Style::Tip;
        mItems[i].text       = mTexts[i];
        // ONE ROW AT A TIME (the wearer's call): the wheel still lays out its strip at a
        // fixed 66 px pitch, but every row that is not under the lens renders nothing, so
        // the screen shows the cursor row and empty space. The arcs carry "where am I".
        mItems[i].itemText   = "";
        // A CURSOR row that needs the third line gives up its timestamp instead of
        // colliding with it: three 17 px lines plus an 18 px tip is 69 px in a 66 px slot.
        // The time is not lost with it - the header carries the time of the row under the
        // cursor, which is this row by definition.
        //
        // The rows AROUND it never reach that state: they are wrapped to two lines above,
        // so every row the user is not pointing at keeps its own start time. That was the
        // hole in the first version of this: 159 of the 204 titles need a third line at
        // the bold face, so most rows on screen lost their time, not just the cursor's.
        mItems[i].tip        = (centerLines <= 2) ? mTips[i] : nullptr;
        // The rows AROUND the cursor draw no row text (itemText = "" above), so they get no
        // tip either. `tip` is the CURSOR row's hint; WheelMenu draws `itemTip` for a row
        // that is NOT selected, and falls back to `tip` when itemTip is nullptr. Setting
        // itemTip = mTips[i] put a lone "11:35" at the bottom of every unselected slot with
        // no title above it, which read as a rendering fault. Empty (not nullptr) keeps it
        // off: the widget treats an empty hint as Simple and draws nothing for that slot.
        mItems[i].itemTip    = "";
        // The hint line is the only row text whose colour the app chooses. White on black
        // is 21:1, and the selected row now says "I am the cursor" in ITS TYPE (bold 16)
        // rather than in a band, so the hint keeps the same colour on both and the panel
        // has one less thing to get wrong.
        mItems[i].tipColor        = Palette::kText;
        mItems[i].centerTipColor  = Palette::kText;
        // THE CURSOR: bold 16 on the row under the lens, italic 14 everywhere else - weight
        // AND size, and the row the user is about to open is the heaviest, largest thing in
        // the window. This was &hack_italic_14, i.e. the selected row was drawn SMALLER than
        // its neighbours; see fonts() and kCharPx.
        mItems[i].centerFont = &hack_bold_16;
        // No filter in the tip: mTrackLabel above the wheel states it once, for every row
        // and for the whole time the filter is on. Carrying it here as well was the first
        // attempt, and it read as a duplicate the moment the header existed.
    }

    mPlaceholder = (n == 0);
    if (n == 0) {
        mRowSaved[0] = false;
        mItems[0].style   = SDK::LVGL::WheelMenu::Item::Style::Simple;
        mItems[0].tip     = nullptr;
        mItems[0].itemTip = nullptr;
        // No talk, no time: the header must not keep printing the last page's clock.
        mWhens[0][0] = '\0';
        if (savedMode) {
            // An empty day is not a sync fault and not an empty programme: the schedule
            // loaded and the user has not picked anything yet. So it says WHICH of those
            // it is, and the hint says how to change it - the one moment the app can teach
            // the save without a manual is the moment there is nothing to save yet.
            //
            // Style::Tip, not Simple, and that is a real distinction rather than a detail:
            // Simple draws the text ALONE, so a hint set below it is never rendered and the
            // view explains nothing. Tip is the style that draws a second line, and it is
            // the same one the rows use for their time, so the hint lands where a row's
            // time does with no new geometry.
            mItems[0].style      = SDK::LVGL::WheelMenu::Item::Style::Tip;
            // The filters narrow the saved set too, so an empty saved list may be the
            // filter's doing rather than an empty curation. Name the filter, or the user
            // goes looking for a sync fault - the same mistake the programme list made
            // before "None in <track>" existed.
            const uint8_t day = mModel.activeDay();
            const bool narrowed = (trackName != nullptr) ||
                                  day != fahrplan::Message::kAllDays;
            // HOW MANY MARKS EXIST, not how many the current programme can find. The page
            // carries the second number, and it is 0 when every saved talk has been dropped
            // from a revised programme - which is exactly the case that used to fall
            // through to "Nothing saved yet".
            const uint16_t savedAll = mModel.haveSnapshot()
                                          ? mModel.savedCount()
                                          : mSavedTotal;
            if (savedAll > 0 && mPastTotal > 0) {
                // Saved marks exist but every one matching this view has already ended
                // and Hide past is on. "gone" would be false: the talks are still in the
                // programme. Tell the truth and route SELECT to the filter, where Hide
                // past can be switched off (or the active day/track cleared).
                std::snprintf(mTexts[0], sizeof mTexts[0], "%u saved, none ahead",
                              static_cast<unsigned>(savedAll));
                if (narrowed) {
                    if (day != fahrplan::Message::kAllDays && trackName != nullptr) {
                        std::snprintf(mTips[0], sizeof mTips[0], "SELECT clears D%u+track",
                                      static_cast<unsigned>(day));
                    } else if (day != fahrplan::Message::kAllDays) {
                        std::snprintf(mTips[0], sizeof mTips[0], "SELECT clears D%u",
                                      static_cast<unsigned>(day));
                    } else {
                        std::snprintf(mTips[0], sizeof mTips[0], "SELECT clears track");
                    }
                } else {
                    std::snprintf(mTips[0], sizeof mTips[0], "SELECT opens filter");
                }
            } else if (narrowed && savedAll > 0) {
                // "None saved here" alone read as "you have saved nothing" - the user
                // answered "but i have saved talks". So the count comes first and the
                // filter second, and the tip says how to get out: SELECT clears it.
                std::snprintf(mTexts[0], sizeof mTexts[0], "%u saved, none here",
                              static_cast<unsigned>(savedAll));
                // "SELECT clears" alone was read as "clears the saved talk" - and it sits
                // directly above the only destructive act in the app, so the reading is
                // not paranoia. Say what is actually cleared, which is the filter.
                if (day != fahrplan::Message::kAllDays && trackName != nullptr) {
                    std::snprintf(mTips[0], sizeof mTips[0], "SELECT clears D%u+track",
                                  static_cast<unsigned>(day));
                } else if (day != fahrplan::Message::kAllDays) {
                    std::snprintf(mTips[0], sizeof mTips[0], "SELECT clears D%u",
                                  static_cast<unsigned>(day));
                } else {
                    std::snprintf(mTips[0], sizeof mTips[0], "SELECT clears track");
                }
            } else if (savedAll > 0) {
                // Saved talks exist and no filter is in force, yet the page is empty: every
                // one of them is missing from the programme that is loaded (a revision can
                // drop a talk; the mark outlives it by design). The old code fell through
                // to "Nothing saved yet", which is false and names no way out - and the
                // only place the gone ones can be cleared is the filter, four screens away.
                std::snprintf(mTexts[0], sizeof mTexts[0], "%u saved, gone",
                              static_cast<unsigned>(savedAll));
                // SELECT opens that screen, so the sentence names the button that does it.
                std::snprintf(mTips[0], sizeof mTips[0], "SELECT opens filter");
            } else {
                std::snprintf(mTexts[0], sizeof mTexts[0], "Nothing saved yet");
                // The old line here was "R1 saves a talk": a hardware name this app never
                // uses (the case says UP/DOWN/SELECT/BACK) and a button that does nothing
                // on this screen. Saving happens on the talk screen, which SELECT opens -
                // so that is what SELECT now does here, and what the tip names.
                std::snprintf(mTips[0], sizeof mTips[0], "SELECT shows programme");
            }
            mItems[0].text       = mTexts[0];
            mItems[0].centerFont = &hack_bold_16;
            mItems[0].tip        = mTips[0];
        } else if (mTotal == 0 && mPastTotal > 0 &&
                   trackName == nullptr &&
                   mModel.activeDay() == fahrplan::Message::kAllDays) {
            // Every talk in the programme has ended and Hide past is on (the default).
            // "Nothing yet" would read as a sync fault; name the state and let SELECT
            // reach the filter where the preference can be switched off.
            std::snprintf(mTexts[0], sizeof mTexts[0], "All talks past");
            std::snprintf(mTips[0], sizeof mTips[0], "SELECT opens filter");
            mItems[0].style      = SDK::LVGL::WheelMenu::Item::Style::Tip;
            mItems[0].text       = mTexts[0];
            mItems[0].centerFont = &hack_bold_16;
            mItems[0].tip        = mTips[0];
        } else if (mTotal == 0 &&
                   (trackName != nullptr || mModel.activeDay() != fahrplan::Message::kAllDays)) {
            // A filter that matches nothing is NOT "no data". The schedule loaded and the
            // filter excluded all of it, so "Nothing yet" would send the user looking
            // for a sync fault instead of changing the filter. Name EVERY axis in force:
            // keying this on the track alone left a day-only empty list reading "Nothing
            // yet", which says the programme failed to load rather than "this day has no
            // talks". In the body face, because the 40 px heading face overruns 240 px at
            // this length.
            const uint8_t day = mModel.activeDay();
            if (trackName != nullptr && day != fahrplan::Message::kAllDays) {
                // 21 characters at bold 16: "None in " (8) + track (10) + " D4" (3).
                std::snprintf(mTexts[0], sizeof mTexts[0], "None in %.*s D%u", 10, trackName,
                              static_cast<unsigned>(day));
            } else if (trackName != nullptr) {
                std::snprintf(mTexts[0], sizeof mTexts[0], "None in %.*s", 14, trackName);
            } else {
                std::snprintf(mTexts[0], sizeof mTexts[0], "None on D%u",
                              static_cast<unsigned>(day));
            }
            mItems[0].text       = mTexts[0];
            mItems[0].centerFont = &hack_bold_16;
        } else {
            mItems[0].text = (mTotal == 0) ? "Nothing yet" : "End of list";
        }
        n = 1;
    }

    mItemCount = n;
    mHavePage  = true;
    ensureMenu();

    // A page is a new set of items, so the index the wheel was left on means nothing
    // here: land on the item the caller asked for - the first of the page, or the talk
    // that is on now after an R1 jump. (A snapshot arriving mid-page goes through
    // rebuild() instead, which deliberately keeps the user's position.)
    if (mWantIndex >= static_cast<int16_t>(mItemCount)) {
        mWantIndex = 0;
    }
    mMenu->select(static_cast<uint16_t>(mWantIndex));
    mWantIndex = 0;

    showHeader();
    // The page brought the total with it, so this is the first moment the arcs can say
    // whether there is a list below: at build time mTotal was still 0, which read as "the
    // list ends here" and left both scroll arcs dark on the first page.
    updateScrollArcs();
}

void ListScreen::onStatus(const fahrplan::Message::Status& st)
{
    if (st.text[0] == '\0') {
        return;
    }
    std::snprintf(mStatusBuf, sizeof mStatusBuf, "%.*s",
                  static_cast<int>(sizeof mStatusBuf - 1), st.text);
    lv_label_set_text(mStatusLabel, mStatusBuf);
}

void ListScreen::showHeader()
{
    if (mTrackLabel == nullptr) {
        return;
    }

    // "My day" first, because in that view the filters are not in force - the saved talks
    // are the user's own selection, whatever room or track the programme is filtered to.
    // Saving narrows WHICH talks; the filter still narrows which part of the programme, so
    // the header names both: "SAVED · Ethics, Soc D2". "MY DAY" alone claimed the filters
    // were off, which is exactly what the user did not want them to be.
    const bool savedMode = mModel.listMode() == fahrplan::Message::kListModeSaved;
    const uint8_t day = mModel.activeDay();

    // Order matches the picker's caption: [SAVED] <track> [Dn]. The day is a SUFFIX on
    // both screens, so "SAVED Ethics D2" says the same thing in either place instead of
    // the list moving the mode inside the day.
    char dayPart[12];
    dayPart[0] = '\0';
    if (day != fahrplan::Message::kAllDays) {
        std::snprintf(dayPart, sizeof dayPart, " D%u",
                      static_cast<unsigned>(day));
    }

    // Once a day narrows the list, "All" says the same as "All tracks" in half the width -
    // and with the saved set on it is always abbreviated, because "SAVED " already takes
    // six of the twelve characters the band holds beside the start time (measured, 8 px a
    // character: the header read "SAVED All..." whenever a row carried a time).
    const bool allTracks = (mModel.trackFilter() == fahrplan::Message::kAllTracks);
    const char* nameShort = allTracks
                                ? ((dayPart[0] != '\0' || savedMode) ? "All" : "All tracks")
                                : mModel.trackName(mModel.trackFilter());

    // TWO COLUMNS IN ONE BAND - the one-line header every state uses except the stacked
    // saved+track one below: the filter on the left, the cursor's start time on the
    // right. The time is measured first and the filter is fitted into what is left, so a
    // long track name - or the saved mark, which used to be appended to the clock - makes
    // the FILTER ellipsise and never the clock. That was the defect renders found: the
    // header lost the one fact it exists to carry, at exactly the moment the user saved
    // the talk they were looking at.
    char filt[kTrackW + 24];
    if (savedMode) {
        // With no track filter the day rides alone: "SAVED All" (72 px) with no filter in
        // force, "SAVED D2" (64 px) when a day is set - both fit the 98 px band beside the
        // clock with room to spare, and they read the same as the picker's caption for
        // that state. With a track filter the label is "SAVED <track> [Dn]", and if it
        // fits it is drawn here; if it does not, showHeader stacks it (see kNameX).
        if (allTracks && dayPart[0] != '\0') {
            std::snprintf(filt, sizeof filt, "SAVED D%u", static_cast<unsigned>(day));
        } else if (allTracks) {
            std::snprintf(filt, sizeof filt, "SAVED All");
        } else {
            std::snprintf(filt, sizeof filt, "SAVED %s%s", nameShort, dayPart);
        }
    } else {
        // "All tracks" rather than an empty line. The header's job is to say what the list
        // is filtered to, and "everything" is a state too - an empty band reads as "this
        // screen has no such concept". It also matches the picker, whose committed value
        // reads the same when nothing is chosen.
        std::snprintf(filt, sizeof filt, "%s%s", nameShort, dayPart);
    }

    // From mWhens, and from nowhere else: that buffer holds the clock alone now. The tip
    // carries the saved mark and is not read here, which is what keeps the two apart.
    const char* time = nullptr;
    if (mMenu != nullptr && mMenu->selected() < mItemCount && mWhens[mMenu->selected()][0]) {
        time = mWhens[mMenu->selected()];
    }

    // The clock column's width: measured first, floored at 44 px ("now"/"on now" keep the
    // column steady between rows) and capped so the filter keeps at least 36 px.
    int32_t tw = 0;
    if (time != nullptr) {
        tw = mFit.widthOf(time);
        if (tw < 44) {
            tw = 44;
        }
        if (tw > kTrackW - 36) {
            tw = kTrackW - 36;
        }
    }
    constexpr int32_t kGap = 6;
    const int32_t budget = (time != nullptr) ? (kTrackW - tw - kGap) : kTrackW;

    // THE STACKED HEADER: the saved set is on, a track is chosen, and "SAVED <track>"
    // (with its day suffix) does not fit the one-line band - 98 px beside the clock or
    // 148 px alone (see kNameX). That is the NORMAL saved+track state, not an edge: the
    // shortest baked name makes "SAVED Science" 104 px against 98 px. The chosen filter
    // is never cut to fit here: line 1 keeps the marker and the clock, and the track
    // name takes the line below, wrapped whole over one or two lines.
    if (savedMode && !allTracks && mFit.widthOf(filt) > budget) {
        char marker[16];
        if (dayPart[0] != '\0') {
            std::snprintf(marker, sizeof marker, "SAVED D%u", static_cast<unsigned>(day));
        } else {
            std::snprintf(marker, sizeof marker, "SAVED");
        }

        // Line 1: marker left and clock right when a row is timed (the same two columns
        // as the one-line header); the marker alone centres when there is no clock.
        lv_obj_set_pos(mTrackLabel, kTrackX, kTrackY);
        lv_label_set_text(mTrackLabel, marker);
        if (time == nullptr) {
            lv_obj_add_flag(mTimeLabel, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_width(mTrackLabel, kTrackW);
            lv_obj_set_style_text_align(mTrackLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        } else {
            lv_obj_set_width(mTrackLabel, budget);
            lv_obj_set_style_text_align(mTrackLabel, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
            lv_obj_set_pos(mTimeLabel, kTrackX + kTrackW - tw, kTrackY);
            lv_obj_set_width(mTimeLabel, tw);
            lv_label_set_text(mTimeLabel, time);
            lv_obj_clear_flag(mTimeLabel, LV_OBJ_FLAG_HIDDEN);
        }

        // Lines 2+: the track name in full, wrapped at a word boundary. The fitter runs
        // per line only as a last resort for a single word longer than a line; it never
        // shortens a name that fits (the wrap guarantees <= kNameChars per line).
        char lines[2][64];
        const int nLines = wrapTrackName(nameShort, lines, kNameChars);
        char shown[2][64];
        shown[0][0] = '\0';
        shown[1][0] = '\0';
        for (int i = 0; i < nLines; ++i) {
            mFit.fit(shown[i], sizeof shown[i], lines[i], kNameBudget);
        }
        char joined[sizeof shown[0] + sizeof shown[1] + 2];
        if (nLines == 2) {
            std::snprintf(joined, sizeof joined, "%s\n%s", shown[0], shown[1]);
        } else {
            std::snprintf(joined, sizeof joined, "%s", shown[0]);
        }
        lv_label_set_text(mNameLabel, joined);
        lv_obj_clear_flag(mNameLabel, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    // ONE LINE - every other state: "SAVED All", "SAVED D1", all-talks, or a saved+track
    // whose label does fit ("SAVED Hardware" in the empty list). The stacked name must
    // go, or a second line would linger under the header.
    lv_obj_add_flag(mNameLabel, LV_OBJ_FLAG_HIDDEN);

    if (time == nullptr) {
        // Nothing to time: the filter has the whole band.
        lv_obj_add_flag(mTimeLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(mTrackLabel, kTrackX, kTrackY);
        lv_obj_set_width(mTrackLabel, kTrackW);
        // Centre explicitly: a timed header that came before left this label LEFT-aligned.
        lv_obj_set_style_text_align(mTrackLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        char fitted[kTrackW + 24];
        mFit.fit(fitted, sizeof fitted, filt, kTrackW);
        lv_label_set_text(mTrackLabel, fitted);
        return;
    }

    char fitted[kTrackW + 24];
    mFit.fit(fitted, sizeof fitted, filt, budget);

    lv_obj_set_pos(mTrackLabel, kTrackX, kTrackY);
    lv_obj_set_width(mTrackLabel, budget);
    lv_obj_set_style_text_align(mTrackLabel, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_label_set_text(mTrackLabel, fitted);

    lv_obj_set_pos(mTimeLabel, kTrackX + kTrackW - tw, kTrackY);
    lv_obj_set_width(mTimeLabel, tw);
    lv_label_set_text(mTimeLabel, time);
    lv_obj_clear_flag(mTimeLabel, LV_OBJ_FLAG_HIDDEN);
}

void ListScreen::rebuild()
{
    // The wheel keeps a pointer to mItems and re-renders its slots from it, so a
    // changed table needs refresh() rather than a rebuild - unless the page length
    // changed, which is the one thing the widget cannot be told after construction.
    if (mMenu) {
        ensureMenu();
        mMenu->refresh();
    }
    showHeader();   // the view can change without the page changing
    updateScrollArcs();
}

void ListScreen::requestAround(uint16_t filteredIndex)
{
    // Page-aligned so that pages do not overlap and the first index of each is a
    // multiple of the page size.
    const uint16_t first = static_cast<uint16_t>((filteredIndex / kMaxItems) * kMaxItems);
    mModel.requestList(first);
}

void ListScreen::clearWheelLensFill()
{
    // WheelMenu draws an opaque disc as the selection lens (it is the widget's
    // background colour, which this screen sets to kDark). Because the lens sits
    // above the hold ring on the root, the disc hid everything except the sliver of
    // ring above the wheel band - the "ring" read as an upper arc, not a circle.
    // The lens band is the direct child of mWheelHost sized 220 x 66 at (16, 87);
    // its first child is the lens disc. Make that fill transparent: the screen
    // behind it is black anyway, so nothing changes when no ring is shown, and the
    // wheel's labels are drawn in the next sibling, still on top of the ring.
    for (uint32_t i = 0; i < lv_obj_get_child_count(mWheelHost); ++i) {
        lv_obj_t* child = lv_obj_get_child(mWheelHost, static_cast<int32_t>(i));
        if (child == nullptr) {
            continue;
        }
        if (lv_obj_get_width(child) == 220 && lv_obj_get_height(child) == 66) {
            lv_obj_t* disc = lv_obj_get_child(child, 0);
            if (disc != nullptr) {
                lv_obj_set_style_bg_opa(disc, LV_OPA_TRANSP, LV_PART_MAIN);
            }
            return;
        }
    }
}

void ListScreen::showHoldRing(bool show)
{
    if (mHoldRingHost != nullptr) {
        Draw::setHidden(mHoldRingHost, !show);
    }
    if (mHoldRing) {
        mHoldRing->setProgress(0);
    }
}

uint32_t ListScreen::timedHoldMs(uint8_t clickCode)
{
    if (clickCode != Btn::R1) {
        return 0;
    }
    // A talk row, and only a talk row. mHavePage separates the initial "Loading..."
    // widget (mPlaceholder is still false before the first page lands) from a real page;
    // mPlaceholder excludes empty states and "End of list", which are rows in the wheel
    // with no talk behind them and must never draw the ring.
    if (!mHavePage || mPlaceholder || mMenu == nullptr || mItemCount == 0) {
        return 0;
    }
    return kHoldSaveMs;
}

void ListScreen::onTimedHoldStart(uint8_t clickCode, uint32_t durationMs)
{
    if (clickCode != Btn::R1 || mMenu == nullptr) {
        return;
    }
    const uint16_t sel = mMenu->selected();
    if (mPlaceholder || sel >= mItemCount || sel >= kMaxItems) {
        return;
    }
    // Capture BOTH the row and the desired state now. The service answers a save by
    // pushing a fresh page, and a page that arrives mid-hold must not retarget the act.
    mHoldRow = static_cast<uint16_t>(mFirst + sel);
    mHoldOn  = !mRowSaved[sel];
    showHoldRing(true);
    LOG_INFO("hold-save start row %u on %d (%u ms)\n",
             static_cast<unsigned>(mHoldRow), mHoldOn ? 1 : 0,
             static_cast<unsigned>(durationMs));
}

void ListScreen::onTimedHoldProgress(uint8_t clickCode, uint32_t heldMs, uint32_t durationMs)
{
    if (clickCode != Btn::R1 || !mHoldRing) {
        return;
    }
    // TimedHold owns the timing rule and reports the sweep as degrees of a full turn;
    // TimerRing's band covers 264 of those degrees (138 -> 402), so scale the sweep into
    // the band's per-mille (0..1000). TimerRing rounds degrees itself and hides the
    // progress arc at zero, so half the hold fills half the 264 degree span.
    const uint32_t deg = fahrplan::TimedHold::progressDegreesAt(heldMs, durationMs);
    const uint32_t permille = (deg * 1000u) / 360u;
    mHoldRing->setProgress(permille);
}

void ListScreen::onTimedHoldFire(uint8_t clickCode)
{
    if (clickCode != Btn::R1) {
        return;
    }
    LOG_INFO("hold-save fire row %u on %d\n",
             static_cast<unsigned>(mHoldRow), mHoldOn ? 1 : 0);
    mModel.setSavedAt(mHoldRow, mHoldOn);
}

void ListScreen::onTimedHoldCancel(uint8_t clickCode)
{
    if (clickCode != Btn::R1) {
        return;
    }
    LOG_INFO("hold-save cancel row %u\n", static_cast<unsigned>(mHoldRow));
    showHoldRing(false);
}

void ListScreen::onTimedHoldRelease(uint8_t clickCode)
{
    if (clickCode != Btn::R1) {
        return;
    }
    LOG_INFO("hold-save release row %u\n", static_cast<unsigned>(mHoldRow));
    showHoldRing(false);
}
