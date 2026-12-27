/**
 ******************************************************************************
 * @file    FilterScreen.hpp
 * @brief   The track picker: one row per track, plus "All tracks".
 *
 * A wheel, for the same reason the talk list is one: WheelMenu already knows the round
 * panel's geometry, draws the bezel indicator and animates a slide, and hand-rolling
 * that would mean re-deriving its layout on the screen where the user is choosing.
 *
 * Row 0 cycles the DAY filter; row 1 is "All tracks"; rows 2..N are the schedule's
 * tracks in the order the service sent them. The ACTIVE filter is marked in its text.
 * That matters: the wheel's own
 * highlight shows the CURSOR - which row the user is standing on - which is a
 * different thing from what the schedule is currently filtered by, and with only one
 * highlight the two would be indistinguishable.
 *
 * The names come from the service (see Service::pushTracks): the GUI process holds no
 * schedule data of its own, so it cannot look a track up for itself.
 ******************************************************************************
 */

#ifndef FILTER_SCREEN_HPP
#define FILTER_SCREEN_HPP

#include <cstdint>
#include <memory>

#include "gui/screens/Screen.hpp"
#include "gui/model/ModelListener.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"
#include "SDK/GUI/LVGL/WheelMenu.hpp"

class FilterScreen : public Screen
{
public:
    explicit FilterScreen(Model& model);
    ~FilterScreen() override;

    FilterScreen(const FilterScreen&)            = delete;
    FilterScreen& operator=(const FilterScreen&) = delete;

    void onShow() override;
    void onKey(uint8_t code) override;
    /// Hold DOWN (L2) for the next day without leaving the picker. The header is the
    /// feedback: it names the day in force, so the press has an answer on the next status.
    void onLongPress(uint8_t code) override;

    void onTracks() override;
    void onSnapshot(const fahrplan::Message::Snapshot& snap) override;
    // The header's day comes from the STATUS, not the snapshot: without this the header
    // kept saying "FILTER All tracks" after a day was picked, because the only rebuild
    // came from the snapshot, which was drawn from the same stale status.
    void onStatus(const fahrplan::Message::Status& st) override;

protected:
    void build() override;

private:
    /// Re-render the wheel, and rebuild it when the row count changes - WheelMenu's count
    /// is fixed at construction, so a longer or shorter table needs a new widget.
    void rebuild();
    void ensureMenu();

    /// Rows = day picker, "All tracks", one row per track, then "Show"/Settings.
    uint16_t rowCount() const;
    /// The filter a row stands for: rows 0-1 are not tracks; row i>=2 is track i-2.
    uint8_t filterForRow(uint16_t row) const;
    uint16_t rowForFilter(uint8_t filter) const;

    /// The faces the wheel draws with (file scope would be a static-init order risk).
    static const SDK::LVGL::WheelMenu::Fonts& fonts();

    /// Day row + "All tracks" + every track + Show/Settings + slack for the loading row.
    static constexpr uint16_t kMaxRows = static_cast<uint16_t>(fahrplan::kMaxTracks) + 6;

    SDK::LVGL::WheelMenu::Item mItems[kMaxRows] {};
    /// True between the first and the second SELECT on the clear row. Any other key, and
    /// leaving the screen, disarms it: a destructive act must not survive the user
    /// walking away from it.
    bool mClearArmed = false;
    /// The wheel keeps the tip POINTER in its item table and reads it again on refresh,
    /// so the text has to outlive the fill loop - see the same note in ListScreen.
    char mTexts[kMaxRows][fahrplan::kTrackNameMax + 16] {};      ///< selected: may be 2 lines
    char mTextsAlt[kMaxRows][fahrplan::kTrackNameMax + 16] {};   ///< unselected: one fitted line

    std::unique_ptr<SDK::LVGL::WheelMenu> mMenu;
    lv_obj_t* mWheelHost = nullptr;  ///< created before the hint, so the wheel cannot
                                     ///< be painted over it (LVGL draws in creation order)
    lv_obj_t* mTitle = nullptr;
    lv_obj_t* mHint  = nullptr;
    SDK::LVGL::Buttons* mButtons = nullptr;

    uint16_t mMenuCount  = 0;      ///< row count the live wheel was built for
    uint8_t  mShownFilter = 0;     ///< track filter the texts were last written for
    uint8_t  mShownDay    = fahrplan::Message::kAllDays;   ///< day filter the texts reflect
    bool     mShownSaved  = false; ///< list mode the texts were last written for
    bool     mShownHidePast = true; ///< Hide past state the toggle was last drawn for
    /// The clear row's armed state and the saved count it printed. Both are drawn, so both
    /// have to be part of the early-out - the first version left them out and the row never
    /// repainted between the two asks.
    bool     mShownArmed  = false;
    uint16_t mShownSavedCount = 0;
    /// Whether the texts have ever been filled. A separate flag, NOT a magic value in
    /// mShownFilter: kAllTracks is 255, so an unset marker of 0xFF compares equal to
    /// "no filter" and the fill would be skipped - which is precisely the bug this
    /// guards against.
    bool     mTextsFilled = false;
};

#endif // FILTER_SCREEN_HPP
