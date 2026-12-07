/**
 ******************************************************************************
 * @file    BootScreen.hpp
 * @brief   The app's first screen: the 40C3 Citizens, or straight to the content.
 *
 * The owner's decision on the style guide's mascots: "could be used on the init of
 * the app, could also be turned off". Both halves are here, and the second half is
 * the harder one - "off" must mean the mascots are NEVER drawn, not "drawn and then
 * replaced a frame later".
 *
 * So this screen starts BLACK and holds its artwork hidden until the service has
 * said which way the preference is set. That answer arrives in the first snapshot,
 * normally within a frame or two of the GUI process starting; the mascots are
 * revealed only once it has, and are shown for a fixed time before the now screen.
 *
 * A service that never answers must not leave a black watch: after a short wait the
 * screen goes to Home regardless, and the setting is simply not applied.
 ******************************************************************************/

#ifndef BOOT_SCREEN_HPP
#define BOOT_SCREEN_HPP

#include <cstdint>

#include "gui/screens/Screen.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

class BootScreen : public Screen
{
public:
    explicit BootScreen(Model& model);
    ~BootScreen() override;

    BootScreen(const BootScreen&)            = delete;
    BootScreen& operator=(const BootScreen&) = delete;

    void onShow() override;
    void onHide() override;
    void onKey(uint8_t code) override;

    void onSnapshot(const fahrplan::Message::Snapshot& snap) override;

protected:
    void build() override;

private:
    /// Runs every few frames: decides whether to reveal the mascots or to leave.
    static void tickCb(lv_timer_t* timer);
    void tick();

    /// Reveal the artwork, once, and start its timer.
    void revealSplash();
    void stopTimer();
    void goHome();

    lv_obj_t* mMascot   = nullptr;
    lv_obj_t* mWordmark = nullptr;
    lv_obj_t* mBadge    = nullptr;

    SDK::LVGL::Buttons* mButtons = nullptr;

    lv_timer_t* mTimer     = nullptr;
    uint32_t    mStartedAt = 0;  ///< when this screen appeared, for the service deadline
    uint32_t    mShownAt   = 0;  ///< when the mascots were revealed
    bool        mRevealed  = false;
};

#endif // BOOT_SCREEN_HPP
