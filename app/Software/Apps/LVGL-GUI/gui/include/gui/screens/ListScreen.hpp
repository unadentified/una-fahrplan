/**
 ******************************************************************************
 * @file    ListScreen.hpp
 * @brief   The upcoming talks, one page at a time.
 *
 * Built on the SDK's WheelMenu rather than hand-rolled scrolling: that widget
 * already knows the round panel's geometry, draws the teal lens and the bezel
 * scroll indicator, and animates a slide. Hand-rolling it would mean re-deriving
 * its layout and getting it subtly wrong on the one screen where the user is
 * moving.
 ******************************************************************************
 */

#ifndef LIST_SCREEN_HPP
#define LIST_SCREEN_HPP

#include <cstdint>
#include <memory>

#include "gui/screens/Screen.hpp"
#include "gui/model/ModelListener.hpp"


#include "SDK/GUI/LVGL/Buttons.hpp"
#include "SDK/GUI/LVGL/WheelMenu.hpp"

class ListScreen : public Screen
{
public:
    explicit ListScreen(Model& model);
    ~ListScreen() override;

    ListScreen(const ListScreen&)            = delete;
    ListScreen& operator=(const ListScreen&) = delete;

    void onShow() override;
    void onHide() override;
    void onKey(uint8_t code) override;

    void onSnapshot(const fahrplan::Message::Snapshot& snap) override;
    void onListPage(const fahrplan::Message::ListPage& page) override;
    void onStatus(const fahrplan::Message::Status& st) override;

protected:
    void build() override;

private:
    /// Re-render the wheel from the page we hold, and remember the page's first index.
    void rebuild();
    /// Ask the service for the page containing this filtered index.
    void requestAround(uint16_t filteredIndex);
    /// Build the wheel for the current item count, and rebuild it when that count
    /// changes: WheelMenu's count is fixed at construction, so a page of a different
    /// length cannot be handed to the widget that is already there.
    void ensureMenu();
    /// The faces the wheel draws with (file scope would be a static-init order risk).
    static const SDK::LVGL::WheelMenu::Fonts& fonts();

    // One WheelMenu slot per item on the page. Two extra slots hold the "loading"
    // and "nothing here" entries, which are pages of one item rather than special
    // cases in the drawing code.
    static constexpr uint16_t kMaxItems = fahrplan::Message::kListPageItems;

    SDK::LVGL::WheelMenu::Item mItems[kMaxItems] {};
    char mTexts[kMaxItems][fahrplan::Message::kItemTitleChars + 8] {};
    // The time hints, owned HERE and not by a local in the fill loop: the wheel keeps
    // the tip POINTER in its item table and reads it again on the next refresh, which
    // happens after the loop has returned. A stack buffer there was a dangling pointer,
    // and the hint rendered as whatever the freed bytes happened to hold - the same
    // garbage every run, which is exactly what made it look like it worked.
    char mWhens[kMaxItems][16] {};
    // The tip the SELECTED row draws. Separate from mWhens because the wheel reads
    // `itemTip` for an unselected row and `tip` for the selected one - so two strings are
    // needed to say different things, and only the selected row names the active filter.
    char mTips[kMaxItems][32] {};
    std::unique_ptr<SDK::LVGL::WheelMenu> mMenu;
    // The wheel is built into a host created in build(), BEFORE the button arcs and
    // the status line. LVGL draws a parent's children in creation order, so a wheel
    // built later - which is what a changed page length needs - would otherwise be
    // drawn over both of them. The host is transparent, has no padding and sits at
    // (0, 0), so the wheel's absolute geometry is unchanged.
    lv_obj_t* mWheelHost = nullptr;
    uint16_t  mMenuCount = 0;  ///< item count the live menu was constructed with
    int16_t   mWantIndex = 0;  ///< item to land on when the next page arrives
    SDK::LVGL::Buttons* mButtons = nullptr;
    lv_obj_t* mStatusLabel = nullptr;  ///< load errors, bottom of the circle

    char mStatusBuf[64] {};
    uint16_t mItemCount   = 0;  ///< items shown from the current page
    uint16_t mFirst       = 0;  ///< filtered index of the page's first item
    uint16_t mTotal       = 0;  ///< how many talks the room filter matches in total
    bool     mHavePage    = false;
};

#endif // LIST_SCREEN_HPP
