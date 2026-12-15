/**
 ******************************************************************************
 * @file    SpeakersScreen.hpp
 * @brief   Who is speaking: the credit for one talk, as a submenu of the talk.
 *
 * Why a submenu and not a line on the detail: the owner asked for it that way, and the
 * measurements agree with him. 137 of the 141 talks in the repo's own 38C3 fixture name
 * TWO OR MORE speakers, and a display name runs 10-30 characters ("Constanze Kurz",
 * "Raquel Renno Nunes") in a body face that is monospace at ~9.6 px per character - so a
 * joined list is two or three lines, which the detail screen has no band left for: its
 * title alone can reach three lines. A submenu costs one press and gives the names a
 * screen of their own.
 *
 * It draws what the DETAIL message already carried (Message::Detail::speakers), so
 * opening it asks the service for nothing: the names travelled with the talk.
 ******************************************************************************
 */

#ifndef SPEAKERS_SCREEN_HPP
#define SPEAKERS_SCREEN_HPP

#include <cstdint>

#include "gui/screens/Screen.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

class SpeakersScreen : public Screen
{
public:
    explicit SpeakersScreen(Model& model);
    ~SpeakersScreen() override;

    SpeakersScreen(const SpeakersScreen&)            = delete;
    SpeakersScreen& operator=(const SpeakersScreen&) = delete;

    void onShow() override;
    void onKey(uint8_t code) override;

    void onDetail(const fahrplan::Message::Detail& d) override;

protected:
    void build() override;

private:
    void redraw();

    lv_obj_t* mHeading = nullptr;  ///< "SPEAKERS"
    lv_obj_t* mTalk = nullptr;     ///< the talk, so the credit says which talk it belongs to
    lv_obj_t* mNames = nullptr;    ///< the names, wrapped
    lv_obj_t* mHint = nullptr;     ///< the one button that does something here
    SDK::LVGL::Buttons* mButtons = nullptr;
};

#endif // SPEAKERS_SCREEN_HPP
