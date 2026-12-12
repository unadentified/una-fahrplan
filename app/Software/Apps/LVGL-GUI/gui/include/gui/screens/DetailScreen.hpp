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

    void onDetail(const fahrplan::Message::Detail& d) override;

protected:
    void build() override;

private:
    /// "13:36" from minutes since local midnight; empty when the bridge sent none.
    static void formatWhen(char* out, std::size_t n, uint16_t whenMin);

    /// Whether the talk on screen is in the wearer's day, read from the service's last
    /// answer rather than from the button press.
    bool saved() const;

    /// Draw the save state: the pill's word and its colour, in the app's state language
    /// (a filled pill is a state that is ON, a dark one a state that is not).
    void showSaved();

    /// Scroll the title vertically when it is taller than its window, and leave it still
    /// when it fits. Called on every title change; a new title stops the previous run.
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
    /// The tail of a title too long for the hero face, set in the body face below it.
    ///
    /// The title band holds about 39 characters at jersey10_24. One hero line (~13) plus
    /// three body lines (~19 each) holds 70, which is more than kTitleMax (64) - so every
    /// title the bridge can send is shown WHOLE, and the ellipsis stops firing for real
    /// data. Mixing the faces by hand because LV_USE_SPAN is 0 in this build.
    lv_obj_t* mTitleRest  = nullptr;
    /// The window the title slides in. Only used when the text is taller than the window -
    /// a vertical marquee, started per title and never when the title already fits.
    lv_obj_t* mTitleBox   = nullptr;
    /// The text the current marquee was started for. The detail refreshes on every timer
    /// tick, and restarting the animation each time pinned it at its first frame - measured
    /// as two identical frames a second apart.
    char      mTitleAnimText[96] = {0};
    gui::TextFit mFit;                ///< the hero face's own metrics
    SDK::LVGL::Buttons* mButtons = nullptr;

    /// The filtered index this screen asked about, so an answer to a different question
    /// (the wearer backed out and opened another row) can be ignored.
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
