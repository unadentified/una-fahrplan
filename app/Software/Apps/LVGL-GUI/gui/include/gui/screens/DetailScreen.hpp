/**
 ******************************************************************************
 * @file    DetailScreen.hpp
 * @brief   One talk, in full: the title no list row can hold.
 *
 * The list row has about 205 px of text budget at 30 px type, which fits roughly
 * fourteen characters - enough to RECOGNISE a talk, never enough to read one. So the
 * row truncates by design (ListScreen's kItemBudget) and this screen is where a title
 * is actually read.
 *
 * It does NOT read the page the list holds, because the page cannot carry what it
 * needs: five 40-char titles overflow the 216-byte message pool (312 > 216), which is
 * why kItemTitleChars is only 22. Instead it asks the service for ONE talk, which fits
 * comfortably, and gets the full title and the room's NAME - neither of which the list
 * page has room for.
 ******************************************************************************
 */

#ifndef DETAIL_SCREEN_HPP
#define DETAIL_SCREEN_HPP

#include <cstddef>
#include <cstdint>

#include "gui/screens/Screen.hpp"
#include "gui/model/ModelListener.hpp"
#include "gui/TextFit.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

#include "Messages.hpp"
#include "AbstractStore.hpp"

class DetailScreen : public Screen
{
public:
    explicit DetailScreen(Model& model);
    ~DetailScreen() override;

    DetailScreen(const DetailScreen&)            = delete;
    DetailScreen& operator=(const DetailScreen&) = delete;

    void onShow() override;
    void onHide() override;
    void onKey(uint8_t code) override;
    /// Hold DOWN (L2) to move the day filter on. Leaves for the list, because the talk on
    /// screen belongs to the day it starts on and would not change: the list is where the
    /// new day is visible, and its header states it.
    void onLongPress(uint8_t code) override;

    void onDetail(const fahrplan::Message::Detail& d) override;

protected:
    void build() override;

private:
    /// "13:36" from minutes since local midnight; empty when the bridge sent none.
    static void formatWhen(char* out, std::size_t n, uint16_t whenMin);

    /// Whether the talk on screen is in the user's day, read from the service's last
    /// answer rather than from the button press.
    bool saved() const;

    /// Draw the save state: the pill's word and its colour, in the app's state language
    /// (a filled pill is a state that is ON, a dark one a state that is not).
    void showSaved();
    /// Slide the subtitle up and back if it is taller than its window; otherwise hold it still.
    void startTitleScroll();

    /// The save state, as a pill above the time.
    ///
    /// The top band is the one place on this screen that is free: measured, the circle
    /// still spans x=72..168 at y=30, and the time label starts at y=54. So the state goes
    /// where the app already puts a state - a filled pill, exactly as Home carries NOW /
    /// NEXT / DONE - rather than as a marker bolted onto a line of prose.
    lv_obj_t* mSavedBox   = nullptr;
    lv_obj_t* mSavedLabel = nullptr;

    lv_obj_t* mWhenLabel  = nullptr;  ///< the time, small, at the top
    lv_obj_t* mTitleLabel = nullptr;  ///< the whole title, wrapped
    lv_obj_t* mRoomLabel  = nullptr;  ///< duration and room
    lv_obj_t* mTrackLabel = nullptr;  ///< the talk's track, in the app's track colour
    /// Names the act the arcs cannot: L1 opens the speakers. Shown for a few seconds when the
    /// talk opens, then hidden.
    ///
    /// This screen has no free band - the title reaches y=178, the room row sits there, the
    /// track word at 194 and the circle closes by ~220 - so a permanent hint would cost the
    /// track word or a title line. Saving is already signalled by the SAVED pill, so only the
    /// invisible act is named, and only while the user is arriving rather than reading.
    lv_obj_t*   mHintLabel = nullptr;
    lv_timer_t* mHintTimer = nullptr;
    static void hintTimerCb(lv_timer_t* t);
    /// Puts the track word back where the hint was standing, and hides the hint.
    void showTrackAgain();
    /// The tail of a title too long for the hero face, set in the body face below it.
    ///
    /// The title band holds about 39 characters at jersey10_24. One hero line (~13) plus
    /// three body lines (~19 each) holds 70, which is more than kTitleMax (64) - so every
    /// title the bridge can send is shown WHOLE, and the ellipsis stops firing for real
    /// data. Mixing the faces by hand because LV_USE_SPAN is 0 in this build.
    lv_obj_t* mTitleRest = nullptr;
    /// The window the subtitle slides inside when it is taller than the gap above the room
    /// row. Also the clipping edge - the label itself is allowed to be taller.
    lv_obj_t* mTitleBox  = nullptr;
    gui::TextFit mFit;                ///< the hero face's own metrics
    SDK::LVGL::Buttons* mButtons = nullptr;

    /// The talk's abstract, in the same band the long title uses, scrolled with UP/DOWN.
    ///
    /// This is the only prose the app carries, and it is the only reason AbstractData.c
    /// exists: the message pool has no room for it (216 bytes, all spent), so the text is
    /// baked compressed beside the programme and inflated on demand - here, once per talk,
    /// never on a scroll tick.
    ///
    /// The band, not a fourth screen: a watch already answers "what else" with DOWN
    /// (Home) and with the wheel (filter). DOWN here was the day filter and is now the
    /// abstract; the day filter is still on the filter screen's DAY row, which is where a
    /// day is chosen for a LIST, and a talk's own day is stated on the line above.
    lv_obj_t* mSummaryBox   = nullptr;
    lv_obj_t* mSummaryLabel = nullptr;
    bool mHasSummary        = false;   ///< the feed had text for this talk
    bool mSummaryShown      = false;   ///< the band is showing it
    lv_coord_t mSummaryOffset = 0;     ///< px scrolled into the text
    fahrplan::AbstractStore mAbstracts;

    /// Put the abstract in the band and hide the title (it shares the space), or the
    /// reverse. Decode happens in onDetail, not here.
    void showSummary(bool on);
    /// Scroll by one page, clamped to the text's own length.
    void scrollSummary(int direction);

    /// The filtered index this screen asked about, so an answer to a different question
    /// (the user backed out and opened another row) can be ignored.
    uint16_t mRequested = 0;

    /// WHICH talk this screen is showing, by its index in the schedule - the numbering
    /// the LIST uses, kept for the reply matching below. kNotInSequence until the first
    /// answer arrives, which is also how "I do not know it yet" is spelled. A save does not
    /// name the talk by this (a revision moves it); it is the key that matches an answer
    /// (here, and the DetailId carrying the save's identity) to the talk on screen.
    uint16_t mTalkIdx = fahrplan::Message::kNotInSequence;

    /// The pill, and the two words it can hold. Both are members: LVGL re-reads the text
    /// it is given on the next redraw, so a buffer that died with the function that made
    /// it would render as whatever the stack held next.
    char mSavedBuf[24] {};

    char mWhenBuf[20] {};
    char mRoomBuf[48] {};
};

#endif // DETAIL_SCREEN_HPP
