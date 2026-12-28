/**
 ******************************************************************************
 * @file    HomeScreen.hpp
 * @brief   The app's answer: what is on now, and what is next.
 *
 * Laid out in the app family's visual language rather than as bare text: a filled
 * teal "NOW" pill anchors the eye, the room is a badge beside it, and the talk's
 * progress is a filled bar rather than a percentage buried in a sentence. On a
 * 64-colour panel a solid block is read at a glance, where a line of text has to be
 * read word by word.
 *
 * Everything here comes from the service's last snapshot: the screen reads no clock
 * and knows nothing about the schedule file.
 ******************************************************************************
 */

#ifndef HOME_SCREEN_HPP
#define HOME_SCREEN_HPP

#include <cstdint>

#include "gui/screens/Screen.hpp"
#include "gui/model/ModelListener.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

class HomeScreen : public Screen
{
public:
    explicit HomeScreen(Model& model);
    ~HomeScreen() override;

    HomeScreen(const HomeScreen&)            = delete;
    HomeScreen& operator=(const HomeScreen&) = delete;

    void onShow() override;
    void onHide() override;
    void onKey(uint8_t code) override;
    void onLongPress(uint8_t code) override;  ///< a held DOWN does what DOWN does in this state

    void onSnapshot(const fahrplan::Message::Snapshot& snap) override;
    void onStatus(const fahrplan::Message::Status& st) override;

protected:
    void build() override;

private:
    void redraw();

    // State pill: teal for NOW, dark for NEXT UP / NO SCHEDULE. It is the first thing
    // the eye lands on, and it states which question this screen is answering.
    lv_obj_t* mPillBox   = nullptr;
    lv_obj_t* mPillLabel = nullptr;

    // Room badge, beside the pill. Filled, so a room reads as a place rather than as
    // more prose.
    lv_obj_t* mRoomBox   = nullptr;
    lv_obj_t* mRoomLabel = nullptr;

    lv_obj_t* mTitleLabel = nullptr;

    // Progress bar: a dark track with a teal fill whose width is the talk's percentage.
    lv_obj_t* mBarTrack = nullptr;
    lv_obj_t* mBarFill  = nullptr;

    lv_obj_t* mTimeLabel   = nullptr;
    lv_obj_t* mNextLabel   = nullptr;
    lv_obj_t* mStatusLabel = nullptr;

    /// The button legend. Without it the owner's report stands: "on the main screen after
    /// opening the app, nobody knows what L1, L2 will do" - the arcs are colour-coded, and a
    /// colour is not a word.
    lv_obj_t* mHintActs = nullptr;   ///< "UP filter"
    lv_obj_t* mHintDay  = nullptr;   ///< "DOWN day" before the congress, "DOWN next" once it has started; hidden when DOWN is a no-op

    SDK::LVGL::Buttons* mButtons = nullptr;

    // Zero-initialised, not just sized: build() calls redraw() before any snapshot or status
    // has arrived, and redraw() hands these to lv_label_set_text. A char array that was never
    // written has no NUL, so lv_strlen runs off the end of the object - AddressSanitizer
    // caught exactly that as a heap-buffer-overflow read on the first screen switch.
    char mPillBuf[24]   = {};
    char mRoomBuf[32]   = {};
    char mTitleBuf[80]  = {};
    char mTimeBuf[32]   = {};
    char mNextBuf[72]   = {};
    char mStatusBuf[64] = {};

    uint8_t mShownDay = 0xFE;       ///< caches the day state last drawn so a status that only moves the day filter still repaints
    uint8_t mShownDayCount = 0xFE;  ///< 0xFE not 0xFF because kAllDays is 255 and an unset marker of 255 would equal the commonest real value and skip the first redraw
    bool    mDownIsDay = true;      ///< DOWN's hint: true while the snapshot says the congress has not started
    bool    mDownActive = true;     ///< false when DOWN would be a no-op: hide the hint and darken the L2 arc
};

#endif // HOME_SCREEN_HPP
