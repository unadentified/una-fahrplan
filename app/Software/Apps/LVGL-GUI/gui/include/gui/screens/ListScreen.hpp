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
#include "gui/TextFit.hpp"


#include "SDK/GUI/LVGL/Buttons.hpp"
#include "SDK/GUI/LVGL/TimerRing.hpp"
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

    // Hold SELECT for 3 s on a talk row to toggle it saved. Only a talk row opts in:
    // loading, empty states and placeholders return 0 and never draw the ring.
    uint32_t timedHoldMs(uint8_t clickCode) override;
    void onTimedHoldStart(uint8_t clickCode, uint32_t durationMs) override;
    void onTimedHoldProgress(uint8_t clickCode, uint32_t heldMs, uint32_t durationMs) override;
    void onTimedHoldFire(uint8_t clickCode) override;
    void onTimedHoldCancel(uint8_t clickCode) override;
    void onTimedHoldRelease(uint8_t clickCode) override;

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
    /// The one named constant for the hold-to-save gesture: 3 seconds of held SELECT.
    static constexpr uint32_t kHoldSaveMs = 3000;
    /// Show or hide the hold ring (the SDK's full-edge TimerRing band) and reset its
    /// progress. A hidden host container is what hides the ring, because TimerRing's
    /// track has no visibility setter of its own.
    void showHoldRing(bool show);
    /// The wheel's selection lens is an opaque disc drawn over the ring. Make that
    /// disc transparent so the ring shows through the selection band while the
    /// wheel's labels (drawn after the lens) still sit on top of it. Called after
    /// every wheel (re)build, because each WheelMenu creates a fresh lens.
    void clearWheelLensFill();
    /// Build the wheel for the current item count, and rebuild it when that count
    /// changes: WheelMenu's count is fixed at construction, so a page of a different
    /// length cannot be handed to the widget that is already there.
    void ensureMenu();
    /// The faces the wheel draws with (file scope would be a static-init order risk).
    static const SDK::LVGL::WheelMenu::Fonts& fonts();

    /// State the view at the top of the panel: which set the list is walking, and the
    /// track filter in force when it is walking the whole programme. Called from both
    /// paths a page can arrive by, because either can change without the page changing.
    void showHeader();

    // One WheelMenu slot per item on the page. Two extra slots hold the "loading"
    // and "nothing here" entries, which are pages of one item rather than special
    // cases in the drawing code.
    static constexpr uint16_t kMaxItems = fahrplan::Message::kListPageItems;

    SDK::LVGL::WheelMenu::Item mItems[kMaxItems] {};
    /// The title as the CURSOR row draws it: three lines, the heavy face.
    char mTexts[kMaxItems][fahrplan::Message::kItemTitleChars + 8] {};
    /// The same title as the rows AROUND the cursor draw it: two lines of the smaller
    /// italic face, which leaves the 66 px slot room for the time underneath. Two views of
    /// one title, because a row that drops its time to fit a third line is a row the user
    /// has to open to find out when it starts.
    char mAltTexts[kMaxItems][fahrplan::Message::kItemTitleChars + 8] {};
    // The time, owned HERE and not by a local in the fill loop: the wheel keeps the tip
    // POINTER in its item table and reads it again on the next refresh, which happens
    // after the loop has returned. A stack buffer there was a dangling pointer, and the
    // hint rendered as whatever the freed bytes happened to hold - the same garbage every
    // run, which is exactly what made it look like it worked.
    /// THE CLOCK, and nothing else. The saved mark used to be appended here, and the
    /// header prints this buffer - so saving the row under the cursor turned
    /// "All tracks 11:00" into "All tracks 11:..." at the moment of the save.
    char mWhens[kMaxItems][24] {};
    /// What a ROW draws under its title: the time, plus " - saved" where that applies.
    /// Separated from mWhens so the mark can be dropped without taking the clock with it.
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

    // (The "where was I" index lives in the Model - this screen is destroyed on switch.)
    SDK::LVGL::Buttons* mButtons = nullptr;
    /// The UP and DOWN arcs say whether the list moves in that direction: lit while there
    /// are rows that way, dark once the list ends there. On a screen with no scrollbar
    /// room, the control that scrolls is the honest place to put the indicator - and it is
    /// where the finger is, not a decoration beside it.
    void updateScrollArcs();
    lv_obj_t* mStatusLabel = nullptr;  ///< load errors, bottom of the circle
    /// The active track filter, named at the TOP of the panel when one is set.
    ///
    /// That band is free, and it took a render to establish: the wheel draws its lens and
    /// the row BELOW it, and never the row above - measured, the interior y=12..86 carries
    /// only the two button arcs. So the one place a filter can be stated without covering
    /// a row is above the lens, which the brief for this screen had wrongly ruled out.
    lv_obj_t* mTrackLabel = nullptr;
    /// The cursor's start time, in its OWN column at the right of the header band. The
    /// time never ellipsises: when the band is too narrow the FILTER gives up characters,
    /// because a truncated track name still names the track and a truncated clock does not
    /// tell the time.
    lv_obj_t* mTimeLabel = nullptr;
    /// The track name IN FULL, on its own line(s) under the marker band, shown ONLY when
    /// the saved set is on and a track is chosen and "SAVED <track>" cannot fit the
    /// one-line header (see kNameX in ListScreen.cpp). The band above the wheel is 148 px
    /// and beside the clock 98 px, so the saved+track state would otherwise ellipsise the
    /// track the wearer chose; here the marker+day and the clock take line 1 at y=36 and
    /// the name wraps over y=54 and y=72 instead. Hidden in every other state.
    lv_obj_t* mNameLabel = nullptr;
    /// Measures with the font itself rather than counting characters: on this display a
    /// count is simply wrong (see TextFit.hpp), and the track names are long.
    gui::TextFit mFit;

    /// The hold-to-save ring: the SDK's full-edge TimerRing band (the UNA workout apps'
    /// countdown ring), hosted in a container created on the root BEFORE mWheelHost so the
    /// wheel labels and button arcs stay on top of it (the ring never covers a glyph).
    /// Hidden at rest; the container is hidden because TimerRing has no hide of its own.
    lv_obj_t* mHoldRingHost = nullptr;
    std::unique_ptr<SDK::LVGL::TimerRing> mHoldRing;
    /// What the hold that is filling/complete targets: the filtered row index at press
    /// time and the state to write (!saved at press). Captured once so a page that
    /// redraws mid-hold cannot retarget the action.
    uint16_t mHoldRow = 0;
    bool     mHoldOn = false;
    /// Per-row saved flag, copied from the page beside the text. Needed at press time
    /// because a WheelMenu item carries no saved bit of its own.
    bool mRowSaved[kMaxItems] {};

    char mStatusBuf[64] {};
    uint16_t mItemCount   = 0;  ///< items shown from the current page
    uint16_t mFirst       = 0;  ///< filtered index of the page's first item
    uint16_t mTotal       = 0;  ///< how many talks the room filter matches in total
    uint16_t mSavedTotal  = 0;  ///< saved talks in the whole schedule, filters ignored
    uint16_t mPastTotal   = 0;  ///< active-set talks hidden by Hide past
    uint8_t  mPageHidePast = 1; ///< Hide past state the held page was built with
    bool     mHavePage    = false;
    /// True when the page carried no talks and the single row on show is the empty-state
    /// message. It is a row in the wheel, not a talk: SELECT must not open it.
    bool     mPlaceholder = false;
};

#endif // LIST_SCREEN_HPP
