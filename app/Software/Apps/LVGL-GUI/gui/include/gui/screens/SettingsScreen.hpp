/**
 ******************************************************************************
 * @file    SettingsScreen.hpp
 * @brief   The app's own preferences, on one screen, reached with L1 from Home.
 *
 * Two rows: the boot-screen mascots, and ABOUT, which opens the credits screen
 * (L2). Deliberately built as a screen rather than as hidden chords, because a
 * preference nobody can find is a preference that does not exist - and the row
 * this file was written to be ready for is exactly the one that arrived.
 *
 * Only the mascots row talks to the service: it shows a value the service owns.
 * ABOUT has no value, so it carries the button that opens it instead.
 *
 * The value shown is read from the service's last snapshot, never from local state:
 * the service owns the preference and persists it, so what the pill says is what
 * will be there after the app is closed. The round trip is one message wide, and the
 * pill updates when the service says so rather than when the button is pressed -
 * which also means a failed write is visible instead of assumed.
 ******************************************************************************/

#ifndef SETTINGS_SCREEN_HPP
#define SETTINGS_SCREEN_HPP

#include <cstdint>

#include "gui/screens/Screen.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

class SettingsScreen : public Screen
{
public:
    explicit SettingsScreen(Model& model);
    ~SettingsScreen() override;

    SettingsScreen(const SettingsScreen&)            = delete;
    SettingsScreen& operator=(const SettingsScreen&) = delete;

    void onShow() override;
    void onKey(uint8_t code) override;

    void onSnapshot(const fahrplan::Message::Snapshot& snap) override;

protected:
    void build() override;

private:
    void redraw();

    lv_obj_t* mTitle     = nullptr;
    lv_obj_t* mDivider   = nullptr;
    lv_obj_t* mRowLabel  = nullptr;
    lv_obj_t* mValueBox  = nullptr;
    lv_obj_t* mValueText = nullptr;
    lv_obj_t* mHintL1    = nullptr;  ///< "L1 filter", in the amber the L1 arc is drawn
    lv_obj_t* mAboutLabel = nullptr; ///< "ABOUT": the screen the L2 act opens
    lv_obj_t* mAboutHint  = nullptr; ///< "L2 open", in the amber the L2 arc is drawn
    // Two labels: each button's name in that button's arc colour. See kHintR1X.
    lv_obj_t* mHintR1    = nullptr;

    SDK::LVGL::Buttons* mButtons = nullptr;
};

#endif // SETTINGS_SCREEN_HPP
