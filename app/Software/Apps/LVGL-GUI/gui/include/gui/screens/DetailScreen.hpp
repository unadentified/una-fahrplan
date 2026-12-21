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
    /// Nothing on this screen. Holding DOWN used to move the day filter on, but DOWN is now
    /// the talk's text and a held press would leave for another day's list mid-sentence.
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
    /// The one line under the band, naming what the arcs cannot. SHORT on purpose: at y=194
    /// the circle is 125 px wide, and the old "UP speakers DOWN summary" was 202 px of type -
    /// the worst overhang on the screen, invisible in the simulator because no bezel is drawn.
    /// It now says "DOWN text" / "UP DOWN page", which fit.
    lv_obj_t* mHintLabel = nullptr;

    /// Arcs and hint from the current state. A lit arc promises an act: with the speakers
    /// screen gone, L1 on the title page does nothing, so its arc is dark there.
    void updateChrome();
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
    /// The abstract, one label per line slot: the band is inside a circle, so the six
    /// lines on a page have six different pixel widths. Lines are wrapped once in onDetail
    /// and shown six at a time; each label is centred in its own chord-derived slot.
    static constexpr int kReadSlots = 6;
    lv_obj_t* mReadLines[kReadSlots] {};
    /// Transparent probe in hack_regular_16, used only while wrapping the abstract.
    gui::TextFit mProseFit;
    bool mHasSummary        = false;   ///< the feed had text for this talk
    /// The title took the whole band (over 96 characters), so the room holds the bottom row
    /// and the hint steps aside.
    bool mLongTitle         = false;
    bool mSummaryShown      = false;   ///< the band is showing it
    uint16_t mReadPage      = 0;       ///< page counter for the pager, 0-based
    unsigned mReadLineCount = 0;       ///< wrapped lines in mRead
    unsigned mReadPages     = 1;       ///< pages for the pager: n/N
    fahrplan::AbstractStore mAbstracts;
    /// The wrapped abstract (or a sentence saying the programme has none), lines joined
    /// with '\n'. One buffer, because LVGL keeps the pointer it is handed.
    char mRead[4096] {};
    /// Writes the pager into the time line, or restores the plain time on the title page.
    void updatePager();
    /// Fill the six line labels with the lines belonging to mReadPage.
    void renderSummaryPage();

    /// Put the abstract in the band and hide the title (it shares the space), or the
    /// reverse. Decode happens in onDetail, not here.
    /// `keepPage` keeps the page/offset the wearer is on: the reply to a save re-sends the
    /// Detail message for the talk already on screen, and the wearer must stay where they
    /// were reading - only the pill changes. Ignored when turning the summary off.
    void showSummary(bool on, bool keepPage = false);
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

    char mWhenBuf[40] {};   ///< time, and the pager while reading
    char mWhenBase[24] {};  ///< the time alone: "Day 3, 13:25"
    char mWhenTitle[40] {}; ///< the title page's full header (time, plus duration for a long title)
    char mRoomBuf[48] {};
};

#endif // DETAIL_SCREEN_HPP
