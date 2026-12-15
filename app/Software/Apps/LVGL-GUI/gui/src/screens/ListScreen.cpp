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
// 150, not 140: "All tracks  11:00" is 17 characters and the header cut it to "11...".
// At y 36..50 the circle still spans x 44..196, so 45..195 is inside the rim.
constexpr lv_coord_t kTrackW     = 150;
constexpr int        kTrackChars = 16;

void wrapTitle(char* dst, std::size_t cap, const char* src)
{
    if (src == nullptr) { if (cap) dst[0] = '\0'; return; }

    // Greedy word wrap to the GLASS, not to the label.
    //
    // Two earlier attempts were wrong in instructive ways. The first let the label clip,
    // which it does (Draw::label sets LV_LABEL_LONG_CLIP, and the label is 240 px inside a
    // 216 px circle, so the overflow lands off-panel). The second split greedily at the
    // first line, which put 12 characters on line 1 and a 28-character remainder on line
    // 2 - still overflowing. Balancing the two lines fixed that case but not long words:
    // "Post-Quantum Cryptography" is 25 characters, 240 px, wider than the glass whatever
    // the split.
    //
    // So: fill each line up to the budget and break at a space - but only TWO lines.
    // Three was tried and the render showed why it fails: the row is 66 px, the wheel
    // draws the time as a tip line UNDER the title, and 3 x 19 + 19 = 76 px, so the
    // title and the timestamp overlapped. Two lines plus the tip is 57 px and fits.
    // A title needing more is clipped on line 2 - the same outcome as before, but with
    // one line of readable text gained.
    constexpr std::size_t kPerLine  = kTitleBudget / kCharPx;   // 26 characters
    // THREE lines: the row no longer carries the timestamp (it moved to the header), so the
    // 66 px slot is free for the title. 3 x 17 = 51 px, comfortably inside it.
    constexpr int         kMaxLines = 3;

    std::size_t out = 0, pos = 0;
    const std::size_t len = std::strlen(src);

    for (int line = 0; line < kMaxLines && pos < len; ++line) {
        std::size_t remaining = len - pos;
        std::size_t take = (remaining <= kPerLine) ? remaining : kPerLine;

        // Back up to a space if we are not taking the whole remainder.
        if (take < remaining) {
            std::size_t sp = take;
            while (sp > 0 && src[pos + sp] != ' ') {
                --sp;
            }
            if (sp > 0) {
                take = sp;                      // break at the space
            }
            // sp == 0 means one word longer than a line: take it whole rather than
            // emitting an empty line, and let the widget clip that single word.
        }

        // Emit the line.
        for (std::size_t k = 0; k < take && out + 2 < cap; ++k) {
            dst[out++] = src[pos + k];
        }
        pos += take;
        while (pos < len && src[pos] == ' ') {
            ++pos;                              // swallow the break space
        }
        if (pos < len && line + 1 < kMaxLines && out + 1 < cap) {
            dst[out++] = '\n';
        }
    }
    if (out < cap) {
        dst[out] = '\0';
    }
}

// The wheel's slot is 240 px wide with a 220 px lens, inside a 216 px circle, so
// roughly 205 px of text actually survives. The menu's default selected face is
// SemiBold 30, which fits about 14 characters - far too short for a talk title, and
// LVGL clips the overflow at BOTH ends, so "Nothing scheduled" rendered as
// "othing schedule". Every item is therefore drawn in Medium 18 and measured against
// this budget, with the teal lens - not the type size - showing which is selected.
constexpr int32_t kItemBudget = 205;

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

    // The wheel is built into a host of its own, created HERE and before the arcs, so
    // that a wheel built later - which a page of a different length needs - cannot put
    // its objects on top of them. See mWheelHost.
    mWheelHost = Draw::container(mRoot, 0, 0, 240, 240);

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
    // NO LEFT RAIL. It counts rows WITHIN the three-row page, so it jumps back to the bottom
    // at every page flip while the programme has barely moved - the user called this "what
    // makes the paging most confusing". The wheel's centre slot already says which row is
    // selected, so the rail carried no information the app does not show twice.
    // `setCount(1)` alone only hides the HANDLE; the rail is an arc between two angles, so it
    // is collapsed to zero length here (railMin == railMax) and stops being drawn.
    mMenu->indicator().setCount(1);
    mMenu->indicator().setConfig({0.0f, 280.0f, 280.0f});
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
    if (mHavePage && (snap.roomFilter != mModel.listPage().roomFilter ||
                      snap.trackFilter != mModel.listPage().trackFilter)) {
        mHavePage  = false;
        mWantIndex = 0;
        mModel.requestList(0);
        return;
    }
    rebuild();
}

void ListScreen::onListPage(const ListPage& page)
{
    mFirst = page.first;
    mTotal = page.total;
    mSavedTotal = page.savedTotal;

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
        if (!savedMode && (it.flags & fahrplan::Message::ITEM_SAVED) != 0) {
            const std::size_t used = std::strlen(when);
            std::snprintf(when + used, sizeof mWhens[i] - used, " - saved");
        }

        // Title on the selected line, time as the hint underneath it. The hint is what
        // makes a list of bare titles decidable at a glance.
        //
        // NOT truncated here, and that is the fix for "we should see the whole title".
        // The wheel's label is 240 px wide and LVGL's default long mode is WRAP, while
        // the row is 66 px tall - so a full 40-character title wraps to two lines that
        // fit. The old single-line mFit.fit() cut it at about 21 characters, so the
        // truncation was ours, not the widget's: the row could always have held more.
        wrapTitle(mTexts[i], sizeof mTexts[i], it.title);
        mItems[i].style      = SDK::LVGL::WheelMenu::Item::Style::Tip;
        mItems[i].text       = mTexts[i];
        // A title that needs the third line gives up the timestamp instead of colliding
        // with it: three 17 px lines plus an 18 px tip is 69 px in a 66 px slot, and the
        // user's request was for the TITLE to be complete. Short titles keep their time.
        //
        // The header still carries the time for the row being looked at, so this is not the
        // only place it appears - but a list of bare titles cannot be scanned for "what is
        // next", and the tip is what makes it decidable at a glance.
        const bool needsThirdLine = std::count(mTexts[i], mTexts[i] + std::strlen(mTexts[i]),
                                               '\n') >= 2;
        mItems[i].tip        = needsThirdLine ? nullptr : mWhens[i];
        mItems[i].itemTip    = mItems[i].tip;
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
        mItems[0].style   = SDK::LVGL::WheelMenu::Item::Style::Simple;
        mItems[0].tip     = nullptr;
        mItems[0].itemTip = nullptr;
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
            if (narrowed && mSavedTotal > 0) {
                // "None saved here" alone read as "you have saved nothing" - the user
                // answered "but i have saved talks". So the count comes first and the
                // filter second, and the tip says how to get out: SELECT clears it.
                std::snprintf(mTexts[0], sizeof mTexts[0], "%u saved, none here",
                              static_cast<unsigned>(mSavedTotal));
                if (day == fahrplan::Message::kAllDays) {
                    std::snprintf(mWhens[0], sizeof mWhens[0], "%.8s - SELECT clears",
                                  trackName);
                } else if (trackName == nullptr) {
                    std::snprintf(mWhens[0], sizeof mWhens[0], "D%u - SELECT clears",
                                  static_cast<unsigned>(day));
                } else {
                    std::snprintf(mWhens[0], sizeof mWhens[0], "%.6s D%u - SELECT clears",
                                  trackName, static_cast<unsigned>(day));
                }
            } else {
                std::snprintf(mTexts[0], sizeof mTexts[0], "Nothing saved yet");
                // Names the button that ACTUALLY saves: SELECT here does nothing, because
                // the row is a message and not a talk. Saving lives on the detail screen,
                // where R1 is the toggle.
                std::snprintf(mWhens[0], sizeof mWhens[0], "R1 saves a talk");
            }
            mItems[0].text       = mTexts[0];
            mItems[0].centerFont = &hack_bold_16;
            mItems[0].tip        = mWhens[0];
        } else if (mTotal == 0 && trackName != nullptr) {
            // A filter that matches nothing is NOT "no data". The schedule loaded and the
            // filter excluded all of it, so "Nothing yet" would send the user looking
            // for a sync fault instead of changing the filter. Name the filter - in the
            // body face, because the 40 px heading face overruns 240 px at this length.
            std::snprintf(mTexts[0], sizeof mTexts[0], "None in %.*s", 14, trackName);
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

    // The day goes in front of both branches. "All" rather than "All tracks" because 150 px
    // of Hack Italic 14 does not fit "D3 All tracks 00:25" - the fitter gave up the time.
    char dayPart[12];
    dayPart[0] = '\0';
    if (day != fahrplan::Message::kAllDays) {
        std::snprintf(dayPart, sizeof dayPart, "D%u ",
                      static_cast<unsigned>(day));
    }

    // Once a day narrows the list, "All" says the same as "All tracks" in half the width.
    const char* nameShort = (mModel.trackFilter() == fahrplan::Message::kAllTracks)
                                ? (dayPart[0] != '\0' ? "All" : "All tracks")
                                : mModel.trackName(mModel.trackFilter());

    if (savedMode) {
        char sraw[kTrackW + 24];
        char shead[kTrackW + 24];
        std::snprintf(sraw, sizeof sraw, "%sSAVED %s", dayPart, nameShort);
        mFit.fit(shead, sizeof shead, sraw, kTrackW);
        lv_label_set_text(mTrackLabel, shead);
        return;
    }

    // The filter the SERVICE has confirmed, not what this page happened to hold. The two
    // can differ for a moment after a pick, and the header has to end up agreeing with
    // what the list is actually showing, whichever message lands last.
    // The TIME OF THE SELECTED TALK rides in the header. The row itself needs its three
    // lines for the title - the user asked for the whole title AND said the time is too
    // important to drop - and a 66 px slot with a pinned tip cannot hold both. The header
    // has the room, and it is already describing what the list is showing.
    char head[kTrackW + 24];
    char raw[kTrackW + 24];
    // From mWhens, not from the item's tip: the tip is gone (the row draws as Simple now),
    // and the strings are still what the service sent.
    const char* time = nullptr;
    if (mMenu != nullptr && mMenu->selected() < mItemCount) {
        time = mWhens[mMenu->selected()];
    }
    if (time != nullptr && time[0] != '\0') {
        char timed[kTrackW + 24];
        std::snprintf(raw, sizeof raw, "%s  %s", nameShort, time);
        std::snprintf(timed, sizeof timed, "%s%s", dayPart, raw);
        mFit.fit(head, sizeof head, timed, kTrackW);
        lv_label_set_text(mTrackLabel, head);
        return;
    }

    const uint8_t filter = mModel.trackFilter();
    if (filter == fahrplan::Message::kAllTracks) {
        // "All tracks" rather than an empty line. The header's job is to say what the list is
        // filtered to, and "everything" is a state too - an empty band reads as "this screen
        // has no such concept". It also matches the picker, whose committed value reads the
        // same when nothing is chosen.
        char buf[kTrackW + 24];
        std::snprintf(buf, sizeof buf, "%s%s", dayPart, nameShort);
        lv_label_set_text(mTrackLabel, buf);
        return;
    }

    // Fitted to the box by the font itself, so a long track name ellipsises rather than
    // being clipped mid-glyph - a count of characters is not a width on this display.
    char buf[kTrackW];
    std::snprintf(buf, sizeof buf, "%s%s", dayPart, mModel.trackName(filter));
    mFit.fit(buf, sizeof buf, buf, kTrackW);
    lv_label_set_text(mTrackLabel, buf);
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
