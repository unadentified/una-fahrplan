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

/// Row 0 is always "All tracks".
constexpr uint16_t kAllRow = 0;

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
    // at all would be a blank screen the wearer cannot back out of by scrolling.
    // +2: the "Show: all / saved" toggle and Settings. The toggle earns its row because
    // the saved set is a curation of the wearer's own, and a curation nobody can switch on
    // from the screen that decides what the list shows is a feature only its author knows.
    const int rows = 1 + mModel.trackCount() + 1 + mModel.dayCount() + 2;
    return static_cast<uint16_t>(rows > static_cast<int>(kMaxRows) ? kMaxRows : rows);
}

uint16_t FilterScreen::dayBase() const
{
    // Where the day rows start: right after "All tracks" and the track rows. Computed, not
    // fixed, because the track table can be short or absent before the first push.
    return static_cast<uint16_t>(1 + mModel.trackCount());
}

uint8_t FilterScreen::dayForRow(uint16_t row) const
{
    const uint16_t base = dayBase();
    if (row <= base) {
        return fahrplan::Message::kAllDays;     // the "All days" row
    }
    return static_cast<uint8_t>(row - base);
}

uint8_t FilterScreen::filterForRow(uint16_t row) const
{
    if (row <= kAllRow) {
        return fahrplan::Message::kAllTracks;
    }
    return static_cast<uint8_t>(row - 1);
}

uint16_t FilterScreen::rowForFilter(uint8_t filter) const
{
    if (filter == fahrplan::Message::kAllTracks) {
        return kAllRow;
    }
    return static_cast<uint16_t>(filter) + 1;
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
    if (mMenu && mTextsFilled && rows == mMenuCount && active == mShownFilter
        && shownSaved == mShownSaved) {
        return;  // nothing the wheel draws has changed
    }
    mShownFilter = active;
    mShownSaved  = shownSaved;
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
        // "FILTER" in front, in the dim colour. Without it this line read as the first row
        // of the wheel: it names the filter in force, so it does not move as you scroll,
        // and the wearer reported exactly that - "Ethics, Society, … always stays".
        if (day == fahrplan::Message::kAllDays) {
            std::snprintf(head, sizeof head, "FILTER %s", trackPart);
        } else {
            std::snprintf(head, sizeof head, "FILTER %s D%u", trackPart,
                          static_cast<unsigned>(day));
        }
        lv_label_set_text(mTitle, head);
    }

    if (!mModel.haveTracks()) {
        std::snprintf(mTexts[0], sizeof mTexts[0], "%s", kLoadingText);
        mItems[0].text = mTexts[0];
    } else {
        std::snprintf(mTexts[kAllRow], sizeof mTexts[kAllRow], "%s", kAllText);
        mItems[kAllRow].text = mTexts[kAllRow];

        const int n = mModel.trackCount();
        for (int i = 0; i < n; ++i) {
            const uint16_t row = static_cast<uint16_t>(i) + 1;
            if (row >= kMaxRows) {
                break;
            }
            // No per-row marker: the header above says what is in force, and a row that
            // carried it too would be a second place to keep in step.
            // Selected: two lines at the natural pause. Unselected: one fitted line, so the
            // neighbouring rows keep their place in the 66 px slot.
            splitName(mTexts[row], sizeof mTexts[row], mModel.trackName(i));
            // 14, not 17: measured on the render, a 17-character row spans x 36..200 while the
            // circle at that height spans 33.7..206.3 - a 2 px margin, which is not a margin.
            // The selected row still shows the whole name, so nothing is lost where it matters.
            fitName(mTextsAlt[row], sizeof mTextsAlt[row], mModel.trackName(i), 14);
            mItems[row].text = mTexts[row];
            mItems[row].itemText = mTextsAlt[row];
            }

            // The day axis, in the SAME wheel. Two axes in one list is not ideal, but the
            // alternative - a second screen or a chord - costs a button the wearer has to
            // learn, and the header states what is in force either way.
            const uint16_t base = dayBase();
            if (base < kMaxRows) {
            std::snprintf(mTexts[base], sizeof mTexts[base], "All days");
            mItems[base].text = mTexts[base];

            const uint8_t days = mModel.dayCount();
            for (uint8_t d = 0; d < days; ++d) {
                const uint16_t row = static_cast<uint16_t>(base + 1 + d);
                if (row >= kMaxRows) {
                    break;
                }
                std::snprintf(mTexts[row], sizeof mTexts[row], "Day %u",
                              static_cast<unsigned>(d + 1));
                mItems[row].text = mTexts[row];
                }
                }

                // Settings lives here now: L1 no longer opens it, and a preference screen nobody
                // can find is the same as not having one.
                const uint16_t last = static_cast<uint16_t>(rowCount() - 1);
                if (last < kMaxRows) {
                std::snprintf(mTexts[last], sizeof mTexts[last], "Settings");
                mItems[last].text = mTexts[last];
                }

                // The saved set, named plainly. "Show: saved" is the sentence the wearer
                // asked for - not "my day", which said nothing about what it did.
                const uint16_t showRow = static_cast<uint16_t>(rowCount() - 2);
                if (showRow < kMaxRows) {
                std::snprintf(mTexts[showRow], sizeof mTexts[showRow], "Show: %s",
                              mModel.listMode() == fahrplan::Message::kListModeSaved
                                  ? "saved" : "all talks");
                mItems[showRow].text = mTexts[showRow];
                }
            }

    ensureMenu();
    if (mMenu) {
        mMenu->refresh();
    }
}

void FilterScreen::build()
{
    Draw::applyScreen(mRoot);

    // The header states what is IN FORCE - the one fact a picker must not make the wearer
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
    // scroll and the pick.
    mHint = Draw::label(mRoot, &hack_italic_14, "L1/L2 scroll",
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
    // Ask on every show. The service answers with the whole table in a handful of small
    // messages, so this is cheap - and it means a picker opened before the start-up push
    // landed, or after a reload changed the programme, still fills in.
    mModel.requestTracks();
    rebuild();

    // Park the cursor on the active filter rather than on row 0: the wearer came here to
    // see or change the current choice, and starting at the top would hide it.
    if (mMenu && mModel.haveTracks()) {
        const uint16_t row = rowForFilter(mModel.trackFilter());
        if (row < mMenu->count()) {
            mMenu->select(row);
        }
    }
}

void FilterScreen::onKey(uint8_t code)
{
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
                if (row + 1 == rowCount()) {
                    ScreenManager::instance().goTo(ScreenId::Settings);
                } else if (row + 2 == rowCount()) {
                    // The curation toggle. It does NOT leave the screen: the wearer is
                    // setting up what the list shows, and may want a track and a day too.
                    mModel.setListMode(mModel.listMode() == fahrplan::Message::kListModeSaved
                                           ? fahrplan::Message::kListModeAll
                                           : fahrplan::Message::kListModeSaved);
                    // Leave for the list the moment it is flipped. Staying here left the
                    // wearer staring at a word that changed, and the obvious next move -
                    // back, then R1 - asks for the whole programme and undoes the toggle.
                    ScreenManager::instance().goTo(ScreenId::List);
                } else if (row >= dayBase() && row < dayBase() + 1 + mModel.dayCount()) {
                    // A day is the coarser axis: pick it and STAY, so the wearer can narrow
                    // by track in the same visit. Selecting a track still leaves for the
                    // list, which is the common case.
                    mModel.setDay(dayForRow(row));
                } else {
                    mModel.setTrack(filterForRow(row));
                    ScreenManager::instance().goTo(ScreenId::List);
                }
            }
            break;

        case Btn::R2: {
            // BACK returns where the wearer came from - Home (L1) or Settings - instead of
            // the talk list, which is only where the filter used to be opened from.
            ScreenId back = ScreenManager::instance().previous();
            if (back == ScreenId::Filter || back == ScreenId::List) {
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
    // reload, or the wearer arriving from another screen) - so the " *" marker is
    // refreshed from here rather than tracked locally.
    rebuild();
}
