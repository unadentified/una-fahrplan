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

/// Appended to the row that is the ACTIVE filter, to tell it apart from the cursor.
const char* kActiveMark = " *";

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
    const int rows = 1 + mModel.trackCount();
    return static_cast<uint16_t>(rows > static_cast<int>(kMaxRows) ? kMaxRows : rows);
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
}

void FilterScreen::rebuild()
{
    if (mWheelHost == nullptr) {
        return;
    }

    const uint8_t active = mModel.trackFilter();
    const uint16_t rows  = rowCount();

    if (mMenu && mTextsFilled && rows == mMenuCount && active == mShownFilter) {
        return;  // nothing the wheel draws has changed
    }
    mShownFilter = active;
    mTextsFilled = true;

    // Reset every slot, then fill the ones that exist. The wheel may keep pointers into
    // these, and a stale pointer to a row that no longer exists would be read on refresh.
    for (uint16_t r = 0; r < kMaxRows; ++r) {
        mItems[r] = Wheel::Item {};
        mItems[r].style = Wheel::Item::Style::Simple;
        mTexts[r][0] = '\0';
    }

    if (!mModel.haveTracks()) {
        std::snprintf(mTexts[0], sizeof mTexts[0], "%s", kLoadingText);
        mItems[0].text = mTexts[0];
    } else {
        std::snprintf(mTexts[kAllRow], sizeof mTexts[kAllRow], "%s%s",
                      kAllText, (active == fahrplan::Message::kAllTracks) ? kActiveMark : "");
        mItems[kAllRow].text = mTexts[kAllRow];

        const int n = mModel.trackCount();
        for (int i = 0; i < n; ++i) {
            const uint16_t row = static_cast<uint16_t>(i) + 1;
            if (row >= kMaxRows) {
                break;
            }
            // The mark is appended to the fitted name, so the name gets two characters less
            // when it is the active row - otherwise " *" would push the line back out past
            // the glass and be clipped itself.
            const bool isActive = (active == static_cast<uint8_t>(i));
            char       name[64];
            fitName(name, sizeof name, mModel.trackName(i), isActive ? 15 : 17);
            std::snprintf(mTexts[row], sizeof mTexts[row], "%s%s",
                          name, isActive ? kActiveMark : "");
            mItems[row].text = mTexts[row];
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

    mTitle = Draw::label(mRoot, &jersey10_24, "TRACKS", kTitleX, kTitleY, kTitleW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);

    // The wheel goes into a host created BEFORE the hint: LVGL draws a parent's children
    // in creation order, so a wheel built later would be painted over the hint. The host
    // is transparent, has no padding and sits at (0, 0), so the wheel's absolute
    // geometry is unchanged - the same arrangement ListScreen uses.
    mWheelHost = lv_obj_create(mRoot);
    lv_obj_remove_style_all(mWheelHost);
    lv_obj_set_size(mWheelHost, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(mWheelHost, LV_OBJ_FLAG_SCROLLABLE);

    // Short enough to sit inside the glass. The label is 180 px wide, but at y=194 the
    // CIRCLE only leaves ~157 px, and Hack Italic 14 advances ~8.4 px/char - so the first
    // version, "L1/L2 scroll   R1 pick   R2 back" (32 chars, ~270 px), was clipped to
    // "...R2 b" at both ends in the render. R2 is "back" on every screen in this app, so
    // the two actions that need naming are the pick and the scroll.
    mHint = Draw::label(mRoot, &hack_italic_14, "L1/L2 scroll  R1 pick",
                        kHintX, kHintY, kHintW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::WHITE, SDK::LVGL::Buttons::WHITE,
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
                mModel.setTrack(filterForRow(mMenu->selected()));
                ScreenManager::instance().goTo(ScreenId::List);
            }
            break;

        case Btn::R2:
            ScreenManager::instance().goTo(ScreenId::List);
            break;

        default:
            // Clicks only: the press/release codes would double-fire every press.
            break;
    }
}

void FilterScreen::onTracks()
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
