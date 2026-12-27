/**
 ******************************************************************************
 * @file    FilterScreen.cpp
 * @brief   The track picker: one row per track, plus "All tracks".
 ******************************************************************************/

#include "gui/screens/FilterScreen.hpp"

#include <cstdio>
#include <cstring>   // std::strlen, in fitName

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw  = SDK::LVGL::Draw;
namespace Btn   = SDK::GUI::Button;

// A type alias, not a namespace alias: WheelMenu is a class.
using Wheel = SDK::LVGL::WheelMenu;

namespace {

// Inside the 216 px circle. The wheel occupies the middle band; the title sits above it
// and the button hint below, both narrower than the glass at their height.
constexpr int32_t kTitleX = 20, kTitleY = 38, kTitleW = 200;
constexpr int32_t kHintX = 30, kHintY = 194, kHintW = 180, kHintH = 18;

/// Row indices in the wheel.
constexpr uint16_t kSavedRow      = 0;   ///< the all/saved mode switch
constexpr uint16_t kHidePastRow   = 1;   ///< hide ended talks
constexpr uint16_t kDayRow        = 2;
constexpr uint16_t kAllRow        = 3;
constexpr uint16_t kFirstTrackRow = 4;   ///< switch, hide past, day, "All tracks", then the tracks

const char* kAllText     = "All tracks";

/// Fit a track name to ONE line inside the glass, ellipsising the tail.
///
/// One line, not a wrap. The wheel's label is 240 px wide and Draw::label sets
/// LV_LABEL_LONG_CLIP, so an over-long name is otherwise cut at BOTH ends - "Ethics,
/// Society & Politics" rendered as "thics, Society & Politi", which reads as a bug.
///
/// A wrap was tried first and is wrong HERE: an unselected row centres its text in the
/// 66 px slot, so a second line lands on the hint below the wheel - the render showed
/// "Politics" sitting across "L1/L2 scroll R1 pick". ListScreen can wrap because its hint
/// lives inside the row itself; the picker's has nowhere else to go, so the name is cut
/// cleanly instead. (The row below the lens centres its text at about y=186, where the
/// circle leaves only ~171 px - 17 characters at 16 px Hack's 9.6 px advance - so 20 was
/// still wide enough to reach both bezels.)
/// Selected: two lines at the natural pause. Unselected: one fitted line, so the
/// neighbouring rows keep their place in the 66 px slot. No per-row marker: the
/// header above says what is in force, and a row that carried it too would be a
/// second place to keep in step.
/// Split a two-word-ish track name over two lines at its natural pause: after the first
/// comma if there is one, otherwise at the space nearest the middle. The wheel's SELECTED
/// slot is 66 px tall, so two lines fit there; the rows around it keep a single fitted line
/// via Item::itemText, which is what that field is for.
void splitName(char* dst, std::size_t cap, const char* src)
{
    dst[0] = '\0';
    if (src == nullptr || cap == 0) {
        return;
    }
    const std::size_t len = std::strlen(src);
    if (len < 20) {                       // fits a single line already
        std::snprintf(dst, cap, "%s", src);
        return;
    }
    std::size_t brk = 0;
    for (std::size_t i = 0; i < len; ++i) {
        if (src[i] == ',') {              // "Ethics," / "Society and Politics"
            brk = i + 1;
            break;
        }
    }
    if (brk == 0) {
        std::size_t best = 0, bestDist = len;
        for (std::size_t i = 1; i + 1 < len; ++i) {
            if (src[i] != ' ') {
                continue;
            }
            const std::size_t d = (i > len / 2) ? (i - len / 2) : (len / 2 - i);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        brk = best;
    }
    if (brk == 0 || brk >= len - 1) {
        std::snprintf(dst, cap, "%s", src);
        return;
    }
    std::snprintf(dst, cap, "%.*s\n%s", static_cast<int>(brk), src, src + brk + 1);
}

void fitName(char* dst, std::size_t cap, const char* src, int chars = 17)
{
    dst[0] = '\0';
    if (src == nullptr || cap == 0) {
        return;
    }
    const std::size_t len = std::strlen(src);
    if (len <= static_cast<std::size_t>(chars) || chars < 5) {
        std::snprintf(dst, cap, "%s", src);
        return;
    }
    // Keep the ellipsis ASCII: the fonts carry 0x20..0x7E only, so a real "…" is a
    // missing glyph on the panel.
    std::size_t keep = static_cast<std::size_t>(chars) - 3;
    while (keep > 0 && src[keep] == ' ') {   // do not leave a space before the dots
        --keep;
    }
    std::snprintf(dst, cap, "%.*s...", static_cast<int>(keep), src);
}
const char* kLoadingText = "Loading tracks";

}  // namespace

const Wheel::Fonts& FilterScreen::fonts()
{
    static const Wheel::Fonts f {
        &jersey10_24,      // selected: the heading face, so the choice reads as a heading
        &hack_regular_16,  // the surrounding rows
        &hack_italic_14,   // hint lines
    };
    return f;
}

FilterScreen::FilterScreen(Model& model)
    : Screen(model)
{
}

FilterScreen::~FilterScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

uint16_t FilterScreen::rowCount() const
{
    // "All tracks" always exists, even before the table arrives - a picker with no rows
    // at all would be a blank screen the user cannot back out of by scrolling.
    // 1 Saved only + 1 Hide past + 1 day + 1 "All tracks" + trackCount + 1 clear + 1 About
    // = trackCount + 6. The same rows in both modes: the filters narrow the saved list too,
    // so hiding them in saved mode took away the categories the user expects to see.
    const int rows = 1 + 1 + 1 + mModel.trackCount() + 3;
    return static_cast<uint16_t>(rows > static_cast<int>(kMaxRows) ? kMaxRows : rows);
}

uint8_t FilterScreen::filterForRow(uint16_t row) const
{
    if (row <= kAllRow) {
        return fahrplan::Message::kAllTracks;
    }
    return static_cast<uint8_t>(row - kFirstTrackRow);
}

uint16_t FilterScreen::rowForFilter(uint8_t filter) const
{
    if (filter == fahrplan::Message::kAllTracks) {
        return kAllRow;
    }
    return static_cast<uint16_t>(filter) + kFirstTrackRow;
}

void FilterScreen::ensureMenu()
{
    const uint16_t rows = rowCount();
    if (mMenu && mMenuCount == rows) {
        return;  // same length: the existing widget can be refreshed in place
    }

    // A different row count needs a NEW wheel: WheelMenu's count is fixed at
    // construction, and handing a longer table to the widget that is already there
    // would read past the end of its item array.
    //
    // The old wheel's objects are children of the host and deliberately OUTLIVE the C++
    // object (~WheelMenu says so), so without this clean the new wheel is drawn on top of
    // the old one and both stay visible - measured: flipping the switch left "Settings"
    // overlapping the previous wheel's "Day: all". Until the switch existed the count never
    // changed while the screen was alive, so this never showed.
    lv_obj_clean(mWheelHost);
    mMenu.reset();
    mMenuCount = rows;
    mMenu.reset(new Wheel(mWheelHost, mItems, rows, fonts()));

    // The SDK's own lens is Color::TEAL_DARK, which renders #005555 - 2.43:1 on black, i.e.
    // under the 3:1 floor, so the cursor row barely separates from the panel. The list had
    // this fixed and the picker never did, which is why the two wheels drew different
    // colours. 40C3 teal is 7.33:1.
    // No band, for the same reason as the list: the wheel's title colour is fixed, the
    // fill is the only lever, and on the panel the fill goes light while the title does not.
    mMenu->setBackground(Palette::kDark);
    mMenu->setCircular(false);
}

void FilterScreen::rebuild()
{
    if (mWheelHost == nullptr) {
        return;
    }

    const uint8_t active = mModel.trackFilter();
    const uint16_t rows  = rowCount();

    const bool shownSaved = mModel.listMode() == fahrplan::Message::kListModeSaved;
    const bool shownHidePast = mModel.hidePast();
    const uint8_t dayShown = mModel.activeDay();
    if (mMenu && mTextsFilled && rows == mMenuCount && active == mShownFilter
        && shownSaved == mShownSaved && shownHidePast == mShownHidePast
        && dayShown == mShownDay
        && mClearArmed == mShownArmed && mModel.savedCount() == mShownSavedCount) {
        return;  // nothing the wheel draws has changed
    }
    mShownFilter = active;
    mShownDay    = dayShown;
    mShownSaved  = shownSaved;
    mShownHidePast = shownHidePast;
    mShownArmed  = mClearArmed;
    mShownSavedCount = mModel.savedCount();
    mTextsFilled = true;

    // Reset every slot, then fill the ones that exist. The wheel may keep pointers into
    // these, and a stale pointer to a row that no longer exists would be read on refresh.
    for (uint16_t r = 0; r < kMaxRows; ++r) {
        mItems[r] = Wheel::Item {};
        mItems[r].style = Wheel::Item::Style::Simple;
        mTexts[r][0] = '\0';
    }

    // The header states what is IN FORCE. Set here rather than in build(): the filter
    // changes while the screen is alive, and this is the one fact the lens cannot carry -
    // the lens is the CURSOR. It also cannot scroll away, which the old per-row " *" could:
    // once the cursor moved off the active row, nothing on screen said what was set.
    {
        char head[48];
        char trackPart[24];
        if (!mModel.haveTracks() || active == fahrplan::Message::kAllTracks) {
            std::snprintf(trackPart, sizeof trackPart, "All tracks");
        } else {
            fitName(trackPart, sizeof trackPart, mModel.trackName(active), 12);
        }
        const uint8_t day = mModel.activeDay();
        // "FILTER" in front, in the dim colour. Without it this line read as the first
        // row of the wheel: it names the filter in force, so it does not move as you
        // scroll, and the user reported exactly that - "Ethics, Society, … always
        // stays".
        //
        // "SAVED" when the saved set is the source. The filters narrow it too, so the
        // caption names them either way: "SAVED Ethics D2" says both what is being walked
        // and what is being left out, which is what the empty state needs to be legible.
        const char* prefix = shownSaved ? "SAVED" : "FILTER";
        if (day == fahrplan::Message::kAllDays) {
            std::snprintf(head, sizeof head, "%s %s", prefix, trackPart);
        } else {
            std::snprintf(head, sizeof head, "%s %s D%u", prefix, trackPart,
                          static_cast<unsigned>(day));
        }
        lv_label_set_text(mTitle, head);
    }

    // The mode switch, drawn whether or not the track table has arrived: it does not
    // depend on the table, and a blank first row on a cold open would read as a bug.
    mItems[kSavedRow].style = Wheel::Item::Style::Toggle;
    mItems[kSavedRow].toggleState =
        (mModel.listMode() == fahrplan::Message::kListModeSaved);
    mItems[kSavedRow].text = "Saved only";

    // Hide past, on by default and saved by the service. Kept beside the mode switch so
    // the two list-changing choices sit at the top of the wheel.
    mItems[kHidePastRow].style = Wheel::Item::Style::Toggle;
    mItems[kHidePastRow].toggleState = mModel.hidePast();
    mItems[kHidePastRow].text = "Hide past";

    // The filter proper, in both modes: the day and the track narrow the saved list too.
    if (!mModel.haveTracks()) {
        std::snprintf(mTexts[kDayRow], sizeof mTexts[kDayRow], "%s", kLoadingText);
        mItems[kDayRow].text = mTexts[kDayRow];
    } else {
        const uint8_t day = mModel.activeDay();
        if (day == fahrplan::Message::kAllDays) {
            std::snprintf(mTexts[kDayRow], sizeof mTexts[kDayRow], "Day: all");
        } else {
            std::snprintf(mTexts[kDayRow], sizeof mTexts[kDayRow], "Day %u",
                          static_cast<unsigned>(day));
        }
        mItems[kDayRow].text = mTexts[kDayRow];

        std::snprintf(mTexts[kAllRow], sizeof mTexts[kAllRow], "%s", kAllText);
        mItems[kAllRow].text = mTexts[kAllRow];

        const int n = mModel.trackCount();
        for (int i = 0; i < n; ++i) {
            const uint16_t row = static_cast<uint16_t>(kFirstTrackRow + i);
            if (row >= kMaxRows) {
                break;
            }
            // 14, not 17: measured on the render, a 17-character row spans x 36..200
            // while the circle at that height spans 33.7..206.3 - a 2 px margin, which
            // is not a margin. The selected row still shows the whole name, so nothing
            // is lost where it matters.
            splitName(mTexts[row], sizeof mTexts[row], mModel.trackName(i));
            fitName(mTextsAlt[row], sizeof mTextsAlt[row], mModel.trackName(i), 14);
            mItems[row].text = mTexts[row];
            mItems[row].itemText = mTextsAlt[row];
        }
    }

    // About is the last row in both modes, and it does not wait for the table.
    // The clear row sits under the tracks and above About: it acts on the saved set the
    // switch at the top selects, and it is the only destructive act in the app, so it says
    // how much it would forget and asks twice.
    const uint16_t clearRow = static_cast<uint16_t>(kFirstTrackRow + mModel.trackCount());
    if (clearRow < kMaxRows) {
        const uint16_t saved = mModel.savedCount();
        if (mClearArmed) {
            std::snprintf(mTexts[clearRow], sizeof mTexts[clearRow], "Clear all? again");
            // "again" said the press was repeated and nothing about what it costs. The
            // second SELECT forgets them for good, and the row now says so - in the same
            // hint line the time uses on the list.
            std::snprintf(mTextsAlt[clearRow], sizeof mTextsAlt[clearRow],
                          "SELECT - no undo");
            mItems[clearRow].style = Wheel::Item::Style::Tip;
            mItems[clearRow].tip   = mTextsAlt[clearRow];
        } else if (saved == 0) {
            std::snprintf(mTexts[clearRow], sizeof mTexts[clearRow], "Clear saved");
        } else {
            std::snprintf(mTexts[clearRow], sizeof mTexts[clearRow], "Clear saved (%u)",
                          static_cast<unsigned>(saved));
        }
        mItems[clearRow].text = mTexts[clearRow];
    }

    const uint16_t last = static_cast<uint16_t>(rows - 1);
    if (last < kMaxRows) {
        std::snprintf(mTexts[last], sizeof mTexts[last], "About");
        mItems[last].text = mTexts[last];
    }

    ensureMenu();
    if (mMenu) {
        mMenu->refresh();
    }
}

void FilterScreen::build()
{
    Draw::applyScreen(mRoot);

    // The header states what is IN FORCE - the one fact a picker must not make the user
    // infer from the highlight, because the lens is the CURSOR and moves as they scroll.
    // It replaces the old static "TRACKS" title, which said nothing the arcs do not.
    mTitle = Draw::label(mRoot, &hack_italic_14, "FILTER", kTitleX, kTitleY, kTitleW,
                         LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // The wheel goes into a host created BEFORE the hint: LVGL draws a parent's children
    // in creation order, so a wheel built later would be painted over the hint. The host
    // is transparent, has no padding and sits at (0, 0), so the wheel's absolute
    // geometry is unchanged - the same arrangement ListScreen uses.
    mWheelHost = lv_obj_create(mRoot);
    lv_obj_remove_style_all(mWheelHost);
    lv_obj_set_size(mWheelHost, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(mWheelHost, LV_OBJ_FLAG_SCROLLABLE);

    // Sized to the GLASS, not to the label box. The script reports the previous hint,
    // "L1/L2 scroll  R1 pick" (21 chars, ~176 px), as ink at x=37..202 - and at y=196..206
    // the circle only spans x=48..192, so both ends were under the bezel. Hack Italic 14
    // advances ~8.4 px/char, so 14 characters (~118 px, x=61..179) leaves a real margin.
    // R2 is "back" on every screen in this app, so the two actions worth naming are the
    // scroll and the pick. They do NOT fit on one line: the glass leaves ~144 px at
    // y=196..206, "UP/DOWN scroll" alone is 110 of it, and the render of the pair read
    // "UP/DOWN scroll SELECT pi" with the last word cut by the bezel. So SELECT gets the
    // line, because it is the one act a user cannot discover by pressing - scrolling the
    // wheel is what the wheel's own handle and the cursor teach on the first press.
    mHint = Draw::label(mRoot, &hack_italic_14, "SELECT pick",
                        kHintX, kHintY, kHintW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    // Both scroll arcs stay DARK, exactly as on the list. The wheel draws its own white
    // scroll handle down the left edge, and a lit arc underneath merges into one white
    // smear - the render showed it running from y48 to y119 - while saying nothing the
    // handle does not. The hint on this screen already names L1/L2.
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);

    lv_obj_set_height(mTitle, 26);
    lv_obj_set_height(mHint, kHintH);

    ensureMenu();
    rebuild();
}

void FilterScreen::onShow()
{
    // NOTE: the clear row's armed state is NOT reset here. onShow runs again on pushes the
    // user did not cause, and resetting here wiped the confirmation between the two
    // SELECTs - measured: the row never repainted and the second press re-armed instead of
    // clearing. It is disarmed by any other key instead, which is the only way the user
    // can actually leave the row.
    // Ask on every show. The service answers with the whole table in a handful of small
    // messages, so this is cheap - and it means a picker opened before the start-up push
    // landed, or after a reload changed the programme, still fills in.
    mModel.requestTracks();
    rebuild();

    // Park the cursor on the saved switch, both in filter mode and in saved mode.
    //
    // The wheel's window is two rows: the row under the lens and the one below it.
    // Anything ABOVE the cursor is not drawn at all, and this screen keeps its scroll
    // arcs dark on purpose (a lit arc merges with the wheel's own white handle into one
    // smear - see build()). Opening on the day row therefore hid row 0, "Saved only",
    // with nothing on screen saying it existed - the same "nobody ever found it"
    // argument the manual makes against a hidden block. Row 0 is the top of the wheel,
    // so parking here hides nothing above the fold and keeps the day row visible
    // immediately below; the row the user can act on is still one press away.
    if (mMenu && mMenu->count() > kSavedRow) {
        // Except when About sent us back: About is only reachable from this wheel's last
        // row, so parking on row 0 would leave the user twelve presses from where he was.
        // The screen is not re-entered from anywhere else that wants row 0 more.
        const bool fromAbout = ScreenManager::instance().previous() == ScreenId::About;
        const uint16_t parked = fromAbout ? static_cast<uint16_t>(mMenu->count() - 1)
                                         : kSavedRow;
        mMenu->select(parked);
    }
}

void FilterScreen::onKey(uint8_t code)
{
    // Moving the cursor or leaving disarms the clear row: the user moved on, and a
    // destructive act must not be left half-asked. Named keys only - the framework also
    // delivers a RELEASE event, and "any key but SELECT" disarmed on that, so the
    // confirmation never survived the press that made it.
    if (mClearArmed && (code == Btn::L1 || code == Btn::L2 || code == Btn::R2)) {
        mClearArmed = false;
        rebuild();
    }

    switch (code) {
        case Btn::L1:
            if (mMenu) mMenu->prev();
            break;

        case Btn::L2:
            if (mMenu) mMenu->next();
            break;

        case Btn::R1:
            // Ask the service to filter. The wheel does NOT move or mark itself here: the
            // active marker comes from the snapshot, so a filter the service refused would
            // not be drawn as though it had taken.
            if (mMenu) {
                const uint16_t row = mMenu->selected();
                if (row == kSavedRow) {
                    mModel.setListMode(mModel.listMode() == fahrplan::Message::kListModeSaved
                                           ? fahrplan::Message::kListModeAll
                                           : fahrplan::Message::kListModeSaved);
                    rebuild();   // the switch and the caption repaint; the screen stays
                } else if (row == kHidePastRow) {
                    mModel.setHidePast(!mModel.hidePast());
                    rebuild();   // the snapshot answer repaints the toggle
                } else if (row == kDayRow) {
                    mModel.setDay(fahrplan::Message::kNextDay);
                } else if (row == static_cast<uint16_t>(kFirstTrackRow + mModel.trackCount())) {
                    // The clear row. First SELECT arms it and the row says so; the second
                    // does the act. Nothing to clear means nothing happens, and the row
                    // carries no count to say otherwise.
                    if (mModel.savedCount() == 0) {
                        break;
                    }
                    if (!mClearArmed) {
                        mClearArmed = true;
                        rebuild();
                    } else {
                        mClearArmed = false;
                        mModel.clearSaved();
                        rebuild();
                    }
                } else if (row + 1 == rowCount()) {
                    // About, directly. It used to go through a Settings screen whose only
                    // rows were a mascots switch and this link; the switch is gone and the
                    // screen with it, so one press is the whole trip.
                    ScreenManager::instance().goTo(ScreenId::About);
                } else {
                    mModel.setTrack(filterForRow(row));
                    ScreenManager::instance().goTo(ScreenId::List);
                }
            }
            break;

        case Btn::R2: {
            // BACK returns where the user came from - Home (L1) - instead of the talk list,
            // which is only where the filter used to be opened from. About is excluded: it is
            // reached FROM this screen, so coming back to it would bounce between the two.
            ScreenId back = ScreenManager::instance().previous();
            if (back == ScreenId::Filter || back == ScreenId::List || back == ScreenId::About) {
                back = ScreenId::Home;
            }
            ScreenManager::instance().goTo(back);
            break;
        }

        default:
            // Clicks only: the press/release codes would double-fire every press.
            break;
    }
}

void FilterScreen::onTracks()
{
    rebuild();
}

void FilterScreen::onLongPress(uint8_t code)
{
    if (code == SDK::GUI::Button::L2) {
        mModel.setDay(fahrplan::Message::kNextDay);
    }
}

void FilterScreen::onStatus(const fahrplan::Message::Status&)
{
    rebuild();
}

void FilterScreen::onSnapshot(const fahrplan::Message::Snapshot&)
{
    // The active filter lives in the snapshot, and it may have changed underneath us (a
    // reload, or the user arriving from another screen) - so the " *" marker is
    // refreshed from here rather than tracked locally.
    rebuild();
}
